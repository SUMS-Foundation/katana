/*
  File: fderead.c
  Author: James Oakley
  Copyright (C): 2010 Dartmouth College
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
  Date: February 2010
  Description: Read the FDE's from the section formatted as a .debug_frame section.
               These FDEs contain instructions used for patching the structure  
*/

#include "dwarftypes.h"
#include "leb.h"
#include "fderead.h"
#include "register.h"
#include "dwarf_instr.h"
#include <dwarf.h>
#include <assert.h>
#include "util/logging.h"
#include "dwarfvm.h"
#include "elfutil.h"

//helper function for readDebugFrame,
//an fde comparison function that can be passed to qsort
int fdeCmp(const void* a,const void* b)
{
  const FDE* fdeA=a;
  const FDE* fdeB=b;
  return fdeA->lowpc-fdeB->lowpc;
}

//returns a Map between the numerical offset of an FDE (accessible via
//the DW_AT_MIPS_fde attribute of the relevant type) and the FDE
//structure.  if ehInsteadOfDebug is true, then read information from
//.eh_frame instead of .debug_frame.
//return NULL on error
Map* readDebugFrame(ElfInfo* elf,bool ehInsteadOfDebug)
{
  Dwarf_Fde *fdeData = NULL;
  Dwarf_Signed fdeElementCount = 0;
  Dwarf_Cie *cieData = NULL;
  Dwarf_Signed cieElementCount = 0;
  
  Dwarf_Error err=NULL;
  Dwarf_Debug dbg;
  addr_t* lsdaPointers=NULL;
  int numLSDAPointers=0;
  if(DW_DLV_OK!=dwarfElfInitForReading(elf->e,&dbg,&err))
  {
    dwarfErrorHandler(err,NULL);
  }

  Elf_Scn* scn=NULL;
  int res=(ehInsteadOfDebug?dwarf_get_fde_list_eh:dwarf_get_fde_list)
    (dbg,&cieData,&cieElementCount,&fdeData,&fdeElementCount,&err);
  if(DW_DLV_NO_ENTRY==res)
  {
    logprintf(ELL_INFO_V2,ELS_DWARF_FRAME,"%s has no %s section\n",elf->fname,
              ehInsteadOfDebug?".eh_frame":".debug_frame");
    elf->callFrameInfo.numCIEs=0;
    elf->callFrameInfo.numFDEs=0;
    dwarf_finish(dbg,&err);
    return NULL;
  }
  if(DW_DLV_OK!=res)
  {
    dwarfErrorHandler(err,NULL);
  }
  Map* result=integerMapCreate(100);//todo: remove arbitrary constant 100
  if(!ehInsteadOfDebug)
  {
    scn=getSectionByName(elf,".debug_frame");
  }
  else
  {
    elf->callFrameInfo.isEHFrame=true;
    scn=getSectionByName(elf,".eh_frame");
    Elf_Scn* hdrScn=getSectionByName(elf,".eh_frame_hdr");
    if(hdrScn)
    {
      GElf_Shdr shdr;
      getShdr(hdrScn,&shdr);
      elf->callFrameInfo.ehHdrAddress=shdr.sh_addr;

      //get the encoding value
      Elf_Data* hdrData=elf_getdata(hdrScn,NULL);
      elf->callFrameInfo.hdrTableEncoding=((byte*)hdrData->d_buf)[3];
    }
    else
    {
      logprintf(ELL_WARN, ELS_DWARF_FRAME,"ELF has no .eh_frame_hdr section\n");
      elf->callFrameInfo.ehHdrAddress=0;
      elf->callFrameInfo.hdrTableEncoding=0;
      
    }
  }
  GElf_Shdr shdr;
  getShdr(scn,&shdr);
  elf->callFrameInfo.ehAddress=shdr.sh_addr;
    

  //read the CIE
  Dwarf_Unsigned cieLength = 0;
  Dwarf_Ptr initInstr = 0;
  Dwarf_Unsigned initInstrLen = 0;

  elf->callFrameInfo.cies=zmalloc(sizeof(CIE)*cieElementCount);
  elf->callFrameInfo.numCIEs=cieElementCount;

  for(int i=0;i<cieElementCount;i++)
  {
    char* augmenter = "";
    elf->callFrameInfo.cies[i].idx=i;
    CIE* cie=&elf->callFrameInfo.cies[i];
    if(DW_DLV_OK!=dwarf_get_cie_info(cieData[i],
                                     &cieLength,
                                     &cie->version,
                                     &augmenter,
                                     &cie->codeAlign,
                                     &cie->dataAlign,
                                     &cie->returnAddrRuleNum,
                                     &initInstr,
                                     &initInstrLen, &err))
    {
      dwarfErrorHandler(err,NULL);
    }
    //get the augmentation data
    Dwarf_Small* augdata;
    Dwarf_Unsigned augdataLen;
    dwarf_get_cie_augmentation_data(cieData[i],
                                    &augdata,
                                    &augdataLen,
                                    &err);
    //computing the precise address of the augmentation data (for
    //doing pc-relative pointer encodings) is a bit of a pain.
    Dwarf_Off cieOff;
    dwarf_cie_section_offset(dbg,cieData[i],&cieOff,&err);
    addr_t cieAddress=elf->callFrameInfo.ehAddress+cieOff;
    //ok, now we have the address of the cie. We want the offset to
    //the augmentation todo: the below sizes are all for 32-bit DWARF
    //format, not 64-bit.  (32-bit DWARF format is still most
    //prevalent on 64-bit systems and is not directly correlated to
    //the ELF class)
    addr_t augdataAddress=cieAddress + 4 //the length fields
      + 4 //CIE_id
      + 1 //version byte
      + strlen(augmenter)+1
      + 1 //byte for code align, assuming less than 64
      + 1 //byte for data align, assuming less than 64
      + 1 //byte for returnAddrRegLen assuming the return address
          //register is less than 128
      + 1; //byte for the length of the augmentation data, assuming
           //less than 128
    assert(cie->codeAlign < 64);
    assert(cie->dataAlign < 64);
    assert(cie->returnAddrRuleNum < 64);

    
    parseAugmentationStringAndData(cie,augmenter,augdata,augdataLen,augdataAddress);
    
    //don't care about initial instructions, for patching,
    //but do if we're reading a debug frame for stack unwinding purposes
    //so that we can find activation frames
    elf->callFrameInfo.cies[i].initialInstructions=
      parseFDEInstructions(initInstr,initInstrLen,cie->fdePointerEncoding,
                           &elf->callFrameInfo.cies[i].numInitialInstructions);
    elf->callFrameInfo.cies[i].initialRules=dictCreate(100);//todo: get rid of
    //arbitrary constant 100
    evaluateInstructionsToRules(&elf->callFrameInfo.cies[i],
                                elf->callFrameInfo.cies[i].initialInstructions,
                                elf->callFrameInfo.cies[i].numInitialInstructions,
                                elf->callFrameInfo.cies[i].initialRules,0,-1,NULL);
  }
  
  elf->callFrameInfo.fdes=zmalloc(fdeElementCount*sizeof(FDE));
  elf->callFrameInfo.numFDEs=fdeElementCount;
  for (int i = 0; i < fdeElementCount; i++)
  {
    elf->callFrameInfo.fdes[i].idx=i;
    Dwarf_Fde dfde=fdeData[i];
    Dwarf_Ptr instrs;
    Dwarf_Unsigned ilen;
    if(DW_DLV_OK!=dwarf_get_fde_instr_bytes(dfde, &instrs, &ilen, &err))
    {
      dwarfErrorHandler(err,NULL);
    }

    Dwarf_Cie dcie;
    dwarf_get_cie_of_fde(dfde,&dcie,&err);
    Dwarf_Signed cieIndex;
    dwarf_get_cie_index(dcie,&cieIndex,&err);
    elf->callFrameInfo.fdes[i].cie=&elf->callFrameInfo.cies[cieIndex];
    logprintf(ELL_INFO_V2,ELS_DWARF_FRAME,"Reading instructions in FDE #%i\n",i);
    elf->callFrameInfo.fdes[i].instructions=parseFDEInstructions(instrs,ilen,elf->callFrameInfo.fdes[i].cie->fdePointerEncoding,&elf->callFrameInfo.fdes[i].numInstructions);
    Dwarf_Addr lowPC = 0;
    Dwarf_Unsigned addrRange = 0;
    Dwarf_Ptr fdeBytes = NULL;
    Dwarf_Unsigned fdeBytesLength = 0;
    Dwarf_Off cieOffset = 0;
    Dwarf_Signed cie_index = 0;
    Dwarf_Off fdeOffset = 0;
    dwarf_get_fde_range(dfde,
                        &lowPC, &addrRange,
                        &fdeBytes,
                        &fdeBytesLength,
                        &cieOffset, &cie_index,
                        &fdeOffset, &err);
    if(elf->isPO)
    {
      elf->callFrameInfo.fdes[i].lowpc=lowPC;
      elf->callFrameInfo.fdes[i].highpc=0;//has no meaning if the fde was read from a patch object
      elf->callFrameInfo.fdes[i].memSize=addrRange;
    }
    else
    {
      elf->callFrameInfo.fdes[i].lowpc=lowPC;
      elf->callFrameInfo.fdes[i].highpc=lowPC+addrRange;
      elf->callFrameInfo.fdes[i].memSize=0;//has no meaning if the fde wasn't read from a patch object
    }
    elf->callFrameInfo.fdes[i].offset=fdeOffset;

    Dwarf_Small* augdata;
    Dwarf_Unsigned augdataLen;
    dwarf_get_fde_augmentation_data(dfde,
                                    &augdata,
                                    &augdataLen,
                                    &err);

    if(elf->callFrameInfo.isEHFrame && augdataLen)
    {
      //libdwarf returns the augmentation data as a pointer into the
      //same section buffer as the FDE bytes
      byte* augStart=(byte*)augdata;
      byte* fdeStart=(byte*)fdeBytes;
      //the FDE's length does not count its own 4 bytes
      if(augStart<=fdeStart || augStart+augdataLen>fdeStart+4+fdeBytesLength)
      {
        death("FDE augmentation data at offset 0x%x lies outside the FDE\n",(uint)fdeOffset);
      }
      addr_t augDataOffset=fdeOffset+(augStart-fdeStart);
      //turn the offset into an address
      addr_t augDataAddr=elf->callFrameInfo.ehAddress+augDataOffset;
      parseFDEAugmentationData(elf->callFrameInfo.fdes+i,augDataAddr,
                               augdata,augdataLen,&lsdaPointers,&numLSDAPointers);
    }
    
    int* key=zmalloc(sizeof(int));
    *key=elf->callFrameInfo.fdes[i].offset;
    mapInsert(result,key,elf->callFrameInfo.fdes+i);
    dwarf_dealloc(dbg,dfde,DW_DLA_FDE);
  }

  if(ehInsteadOfDebug)
  {
    Elf_Scn* exceptTableSection=getSectionByName(elf,".gcc_except_table");
    if(exceptTableSection)
    {
      getShdr(exceptTableSection,&shdr);
      elf->callFrameInfo.exceptTableAddress=shdr.sh_addr;
      ExceptTable et=parseExceptFrame(exceptTableSection,lsdaPointers,numLSDAPointers);
      elf->callFrameInfo.exceptTable=zmalloc(sizeof(ExceptTable));
      memcpy(elf->callFrameInfo.exceptTable,&et,sizeof(et));
    }
  }

  //sort fdes by lowpc unless this is a patch object. This
  //makes determining backtraces easier
  qsort(elf->callFrameInfo.fdes,elf->callFrameInfo.numFDEs,sizeof(FDE),fdeCmp);
  
  dwarf_dealloc(dbg,cieData[0],DW_DLA_CIE);
  dwarf_dealloc(dbg,fdeData,DW_DLA_LIST);
  dwarf_dealloc(dbg,cieData,DW_DLA_LIST);
  dwarf_finish(dbg,&err);
  return result;
}

