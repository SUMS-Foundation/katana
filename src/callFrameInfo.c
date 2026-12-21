/*
  File: callFrameInfo.c
  Author: James Oakley
  Copyright (C): 2010-2011 Dartmouth College
  License: Katana is free software: you may redistribute it and/or
  modify it under the terms of the GNU General Public License as
  published by the Free Software Foundation, either version 2 of the
  License, or (at your option) any later version. Regardless of
  which version is chose, the following stipulation also applies:
    
  Any redistribution must include copyright notice attribution to
  Dartmouth College as well as the Warranty Disclaimer below, as well as
  this list of conditions in any related documentation and, if feasible,
  on the redistributed software; Any redistribution must include the
  acknowledgment, “This product includes software developed by Dartmouth
  College,” in any related documentation and, if feasible, in the
  redistributed software; and The names “Dartmouth” and “Dartmouth
  College” may not be used to endorse or promote products derived from
  this software.  

  WARRANTY DISCLAIMER

  PLEASE BE ADVISED THAT THERE IS NO WARRANTY PROVIDED WITH THIS
  SOFTWARE, TO THE EXTENT PERMITTED BY APPLICABLE LAW. EXCEPT WHEN
  OTHERWISE STATED IN WRITING, DARTMOUTH COLLEGE, ANY OTHER COPYRIGHT
  HOLDERS, AND/OR OTHER PARTIES PROVIDING OR DISTRIBUTING THE SOFTWARE,
  DO SO ON AN "AS IS" BASIS, WITHOUT WARRANTY OF ANY KIND, EITHER
  EXPRESSED OR IMPLIED, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
  WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
  PURPOSE. THE ENTIRE RISK AS TO THE QUALITY AND PERFORMANCE OF THE
  SOFTWARE FALLS UPON THE USER OF THE SOFTWARE. SHOULD THE SOFTWARE
  PROVE DEFECTIVE, YOU (AS THE USER OR REDISTRIBUTOR) ASSUME ALL COSTS
  OF ALL NECESSARY SERVICING, REPAIR OR CORRECTIONS.

  IN NO EVENT UNLESS REQUIRED BY APPLICABLE LAW OR AGREED TO IN WRITING
  WILL DARTMOUTH COLLEGE OR ANY OTHER COPYRIGHT HOLDER, OR ANY OTHER
  PARTY WHO MAY MODIFY AND/OR REDISTRIBUTE THE SOFTWARE AS PERMITTED
  ABOVE, BE LIABLE TO YOU FOR DAMAGES, INCLUDING ANY GENERAL, SPECIAL,
  INCIDENTAL OR CONSEQUENTIAL DAMAGES ARISING OUT OF THE USE OR
  INABILITY TO USE THE SOFTWARE (INCLUDING BUT NOT LIMITED TO LOSS OF
  DATA OR DATA BEING RENDERED INACCURATE OR LOSSES SUSTAINED BY YOU OR
  THIRD PARTIES OR A FAILURE OF THE PROGRAM TO OPERATE WITH ANY OTHER
  PROGRAMS), EVEN IF SUCH HOLDER OR OTHER PARTY HAS BEEN ADVISED OF THE
  POSSIBILITY OF SUCH DAMAGES.

  The complete text of the license may be found in the file COPYING
  which should have been distributed with this software. The GNU
  General Public License may be obtained at
  http://www.gnu.org/licenses/gpl.html

  Project: Katana
  Date: February, 2011
  Description: Data structures and methods dealing with call frame information
*/

#include "callFrameInfo.h"
#include "constants.h"
#include "leb.h"
#include "util/logging.h"
#include "elfutil.h"
#include "util/growingBuffer.h"
#include "eh_pe.h"
#include "arch.h"

//implemented in exceptTable.c to make this file a little smaller
void buildExceptTableRawData(CallFrameInfo* cfi,GrowingBuffer* buf,
                             addr_t** lsdaPointers);

//reads the CIE's augmentationData and tries to set up
//the cie->augmentationInfo
//see the Linux Standards Base at
//http://refspecs.freestandards.org/LSB_4.0.0/LSB-Core-generic/LSB-Core-generic/ehframechpt.html
//for augmentation data information. Also in the x86_64 ABI
void parseAugmentationStringAndData(CIE* cie,char* augmentationString,byte* data,int len,addr_t augDataAddress)
{
  int cnt=strlen(augmentationString);
  int offset=0;
  for(int i=0;i<cnt;i++)
  {
    char c=augmentationString[i];
    switch(c)
    {
    case 'z':
      cie->augmentationFlags|=CAF_DATA_PRESENT;
      break;
    case 'S':
      cie->augmentationFlags|=CAF_SIGNAL_FRAME;
      break;
    case 'R':
      assert(offset<len);
      cie->augmentationFlags|=CAF_FDE_ENC;
      cie->fdePointerEncoding=data[offset];
      offset++;
      break;
    case 'P':
      {
        assert(offset<len);
        cie->personalityPointerEncoding=data[offset];
        offset++;
        usint numBytesRead;
        cie->personalityFunction=decodeEHPointer(data+offset,len-offset,augDataAddress+offset,
                                                 cie->personalityPointerEncoding,
                                                 &numBytesRead);
        offset+=numBytesRead;
        cie->augmentationFlags|=CAF_PERSONALITY;
      }
      break;
    case 'L':
      assert(offset<len);
      cie->augmentationFlags|=CAF_FDE_LSDA;
      cie->fdeLSDAPointerEncoding=data[offset];
      offset++;
    default:
      break;
    }
  }
}

void parseFDEAugmentationData(FDE* fde,addr_t augDataAddress,byte* augmentationData,int augmentationDataLen,addr_t** lsdaPointers,int* numLSDAPointers)
{
  //todo: are there any other types of augmentation we may encounter?
  if(fde->cie->augmentationFlags & CAF_FDE_LSDA)
  {
    if(augmentationDataLen <
       getPointerSizeFromEHPointerEncoding(fde->cie->fdeLSDAPointerEncoding))
    {
      death("Mismatch between CIE and FDE: FDE does not have expected LSDA pointer augmentation data\n");
    }
    addr_t lsdaPointer=
      decodeEHPointer(augmentationData,
                      augmentationDataLen,
                      augDataAddress,
                      fde->cie->fdeLSDAPointerEncoding,NULL);
    fde->hasLSDAPointer=true;
    //store the pointer so the LSDA can be found later
    //first make sure the pointer hasn't already been found
    for(int i=0;i<*numLSDAPointers;i++)
    {
      if(lsdaPointer==(*lsdaPointers)[i])
      {
        fde->lsdaIdx=i;
        return;
      }
    }
    //ok, we have to create a new one
    fde->lsdaIdx=(*numLSDAPointers)++;
    *lsdaPointers=realloc(*lsdaPointers,*numLSDAPointers*sizeof(addr_t));
    (*lsdaPointers)[*numLSDAPointers-1]=lsdaPointer;
    MALLOC_CHECK(*lsdaPointers);
  }
}

//adds the length of the augmentation data that follows, not known yet
//returns where it is
static int startAugmentationData(GrowingBuffer* buf)
{
  addUlebToGrowingBuffer(buf,0);
  return buf->len;
}

static void finishAugmentationData(GrowingBuffer* buf,int start)
{
  int length=buf->len-start;
  assert(length<128);//so that it takes the one byte there is for it
  buf->data[start-1]=length;
}

//CIEs and FDEs start with their length, which does not count itself, and
//are padded to a multiple of the address size
static void finishEntry(GrowingBuffer* buf,int start,int addressSize)
{
  byte nop=DW_CFA_nop;
  while((buf->len-start)%addressSize)
  {
    addToGrowingBuffer(buf,&nop,1);
  }
  uint length=buf->len-start-sizeof(length);
  memcpy(buf->data+start,&length,sizeof(length));
}

//todo: support 64-bit DWARF format. We always build the 32-bit one
void buildCIERawData(CIE* cie,GrowingBuffer* buf,CallFrameInfo* cfi)
{
  int start=buf->len;
  struct
  {
    uint length;
    uint CIE_id;
    byte version;
  } __attribute__((__packed__)) header={
    .CIE_id=cfi->isEHFrame?EH_CIE_ID:DEBUG_CIE_ID,.version=cie->version};
  addToGrowingBuffer(buf,&header,sizeof(header));

  //from the Linux Standard's Base
  //http://refspecs.freestandards.org/LSB_3.0.0/LSB-Core-generic/LSB-Core-generic/ehframechpt.html
  bool hasData=cie->augmentationFlags & CAF_DATA_PRESENT;
  bool hasPersonality=hasData && (cie->augmentationFlags & CAF_PERSONALITY);
  bool hasLSDAEncoding=hasData && (cie->augmentationFlags & CAF_FDE_LSDA);
  bool hasFDEEncoding=hasData && (cie->augmentationFlags & CAF_FDE_ENC);
  bool isSignalFrame=hasData && (cie->augmentationFlags & CAF_SIGNAL_FRAME);
  char augmentationString[8];
  int augmentationLen=
    snprintf(augmentationString,sizeof(augmentationString),"%s%s%s%s%s",
             hasData?"z":"",hasPersonality?"P":"",hasLSDAEncoding?"L":"",
             hasFDEEncoding?"R":"",isSignalFrame?"S":"");
  addToGrowingBuffer(buf,augmentationString,augmentationLen+1);

  if(cie->version >= 4)
  {
    assert(cie->addressSize<256);
    assert(cie->segmentSize<256);
    byte sizes[2]={cie->addressSize,cie->segmentSize};
    addToGrowingBuffer(buf,sizes,sizeof(sizes));
  }
  addUlebToGrowingBuffer(buf,cie->codeAlign);
  addSlebToGrowingBuffer(buf,cie->dataAlign);
  addUlebToGrowingBuffer(buf,cie->returnAddrRuleNum);

  if(hasData)
  {
    int dataStart=startAugmentationData(buf);
    if(hasPersonality)
    {
      addToGrowingBuffer(buf,&cie->personalityPointerEncoding,1);
      addEHPointerToGrowingBuffer(buf,cie->personalityFunction,
                                  cie->personalityPointerEncoding,cfi->ehAddress);
    }
    if(hasLSDAEncoding)
    {
      addToGrowingBuffer(buf,&cie->fdeLSDAPointerEncoding,1);
    }
    if(hasFDEEncoding)
    {
      addToGrowingBuffer(buf,&cie->fdePointerEncoding,1);
    }
    finishAugmentationData(buf,dataStart);
  }

  serializeFDEInstructions(buf,cie->initialInstructions,cie->numInitialInstructions,
                           cie->fdePointerEncoding);
  finishEntry(buf,start,cie->addressSize);
}

//todo: support 64-bit DWARF format. We always build the 32-bit one
void buildFDERawData(CallFrameInfo* cfi,FDE* fde,uint* cieOffsets,addr_t* lsdaPointers,GrowingBuffer* buf)
{
  CIE* cie=fde->cie;
  assert(cie);
  int start=buf->len;
  struct
  {
    uint length;
    int CIE_offset;
  } header={0};

  addr_t addressRange=fde->highpc-fde->lowpc;
  if(cfi->isEHFrame)
  {
    //according to LSB 3.0 the CIE_pointer is not actually an offset into
    //.eh_frame, but is the distance from itself to the CIE
    //http://refspecs.freestandards.org/LSB_3.0.0/LSB-Core-generic/LSB-Core-generic/ehframechpt.html
    header.CIE_offset=start+sizeof(header.length)-cieOffsets[cie->idx];
    addToGrowingBuffer(buf,&header,sizeof(header));
    if(!cfi->ehAddress)
    {
      logprintf(ELL_WARN,ELS_DWARF_FRAME,"While writing binary .eh_frame, it appears that ehAddress is not set. This means that all of the addresses within the FDE will be wrong. Relocations are not yet possible\n");
    }
    addEHPointerToGrowingBuffer(buf,fde->lowpc,cie->fdePointerEncoding,cfi->ehAddress);
    //it appears that in .eh_frame this is always 4 although the LSB
    //documentation is most unclear on this point
    addToGrowingBuffer(buf,&addressRange,4);
  }
  else
  {
    assert(cie->addressSize<=sizeof(addr_t));
    header.CIE_offset=cieOffsets[cie->idx];
    addToGrowingBuffer(buf,&header,sizeof(header));
    addr_t initialLocation=fde->lowpc;
    addToGrowingBuffer(buf,&initialLocation,cie->addressSize);
    addToGrowingBuffer(buf,&addressRange,cie->addressSize);
  }

  if(cie->augmentationFlags & CAF_DATA_PRESENT)
  {
    int dataStart=startAugmentationData(buf);
    bool takesLSDA=cie->augmentationFlags & CAF_FDE_LSDA;
    if(takesLSDA && fde->hasLSDAPointer)
    {
      if(!cfi->exceptTable || fde->lsdaIdx>=cfi->exceptTable->numLSDAs)
      {
        death("FDE %i refers to LSDA %zu, which does not exist\n",fde->idx,fde->lsdaIdx);
      }
      addEHPointerToGrowingBuffer(buf,lsdaPointers[fde->lsdaIdx],
                                  cie->fdeLSDAPointerEncoding,cfi->ehAddress);
    }
    else if(takesLSDA)
    {
      logprintf(ELL_ERR,ELS_DWARF_FRAME,"FDE doesn't have an LSDA pointer even though its CIE says it should\n");
    }
    else if(fde->hasLSDAPointer)
    {
      logprintf(ELL_WARN,ELS_DWARF_FRAME,"Ignoring LSDA pointer for FDE referencing a CIE without the appropriate augmentation\n");
    }
    finishAugmentationData(buf,dataStart);
  }

  serializeFDEInstructions(buf,fde->instructions,fde->numInstructions,cie->fdePointerEncoding);
  finishEntry(buf,start,cie->addressSize);
}

typedef struct
{
  int32 initialLocation;
  int32 fdeAddress;
} EhFrameHdrTableEntry;


static int compareEhFrameHdrTableEntries(const void* a_,const void* b_)
{
  const EhFrameHdrTableEntry* a=a_;
  const EhFrameHdrTableEntry* b=b_;
  return a->initialLocation<b->initialLocation?-1:a->initialLocation>b->initialLocation;
}

static SectionHeaderData makeSectionHeader(char* name,int flags,addr_t addr,
                                          int size,int alignment)
{
  //libelf computes sh_offset when it writes the section
  SectionHeaderData shdr={.sh_type=SHT_PROGBITS,.sh_flags=flags,.sh_addr=addr,
                          .sh_size=size,.sh_addralign=alignment};
  strcpy(shdr.name,name);
  return shdr;
}

//todo: while this has support for all *common* situations on x86
//and x86_64, there are situations on x86_64 where it is not
//necessarily guaranteed to work (although I do not expect them to
//be encountered in practice)
static void buildEhFrameHdr(CallFrameInfo* cfi,uint* fdeOffsets,GrowingBuffer* buf)
{
  if(0==cfi->ehHdrAddress)
  {
    logprintf(ELL_WARN,ELS_DWARF_BUILD,"The .eh_frame_hdr address appears to be 0. This is almost certainly wrong\n");
  }
  //fields taken from LSB at
  //http://refspecs.freestandards.org/LSB_4.0.0/LSB-Core-generic/LSB-Core-generic/ehframechpt.html
  struct
  {
    byte version;
    byte eh_frame_ptr_enc;
    byte fde_count_enc;
    byte table_enc;
  } encodings={EH_FRAME_HDR_VERSION,DW_EH_PE_sdata4 | DW_EH_PE_pcrel,
               DW_EH_PE_udata4,cfi->hdrTableEncoding};
  addToGrowingBuffer(buf,&encodings,sizeof(encodings));
  addEHPointerToGrowingBuffer(buf,cfi->ehAddress,encodings.eh_frame_ptr_enc,cfi->ehHdrAddress);
  addToGrowingBuffer(buf,&cfi->numFDEs,4);

  //the table is sorted by initial location, everything in it is
  //relative to the start of the section
  int tableSize=sizeof(EhFrameHdrTableEntry)*cfi->numFDEs;
  EhFrameHdrTableEntry* table=zmalloc(tableSize);
  for(int i=0;i<cfi->numFDEs;i++)
  {
    table[i].initialLocation=cfi->fdes[i].lowpc-cfi->ehHdrAddress;
    table[i].fdeAddress=cfi->ehAddress+fdeOffsets[i]-cfi->ehHdrAddress;
  }
  qsort(table,cfi->numFDEs,sizeof(EhFrameHdrTableEntry),compareEhFrameHdrTableEntries);
  addToGrowingBuffer(buf,table,tableSize);
  free(table);
}

//returns the binary representation of a DWARF call frame information
//section and of the sections that go with it. The memory for the data
//should be freed when the caller is finished with it
CallFrameSectionData buildCallFrameSectionData(CallFrameInfo* cfi)
{
  CallFrameSectionData result;
  ZERO(result);
  
  //.gcc_except_table comes first because the FDEs point into it
  addr_t* lsdaPointers=NULL;
  if(cfi->isEHFrame && cfi->exceptTable)
  {
    GrowingBuffer exceptTableBuf;
    ZERO(exceptTableBuf);
    buildExceptTableRawData(cfi,&exceptTableBuf,&lsdaPointers);
    result.gccExceptTableData=exceptTableBuf.data;
    result.gccExceptTableLen=exceptTableBuf.len;
    result.gccExceptTableShdr=makeSectionHeader(".gcc_except_table",SHF_ALLOC,
                                                cfi->exceptTableAddress,exceptTableBuf.len,4);
  }
  
  GrowingBuffer buf;
  ZERO(buf);
  uint* cieOffsets=zmalloc(cfi->numCIEs*sizeof(uint));
  uint* fdeOffsets=zmalloc(cfi->numFDEs*sizeof(uint));
  for(int i=0;i<cfi->numCIEs;i++)
  {
    cieOffsets[i]=buf.len;
    buildCIERawData(cfi->cies+i,&buf,cfi);
  }
  for(int i=0;i<cfi->numFDEs;i++)
  {
    fdeOffsets[i]=buf.len;
    buildFDERawData(cfi,cfi->fdes+i,cieOffsets,lsdaPointers,&buf);
  }
  free(cieOffsets);
  free(lsdaPointers);
  result.ehData=buf.data;
  result.ehDataLen=buf.len;
  result.ehShdr=makeSectionHeader(cfi->isEHFrame?".eh_frame":".debug_frame",
                                  cfi->isEHFrame?SHF_ALLOC:0,
                                  cfi->ehAddress,buf.len,sizeof(addr_t));
  
  if(cfi->isEHFrame)
  {
    GrowingBuffer hdrBuf;
    ZERO(hdrBuf);
    buildEhFrameHdr(cfi,fdeOffsets,&hdrBuf);
    result.ehHdrData=hdrBuf.data;
    result.ehHdrDataLen=hdrBuf.len;
    result.ehHShdr=makeSectionHeader(".eh_frame_hdr",SHF_ALLOC,cfi->ehHdrAddress,hdrBuf.len,4);
  }
  free(fdeOffsets);
  return result;
}
