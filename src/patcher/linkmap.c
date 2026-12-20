/*
  File: linkmap.c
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
  Date: March 2010
  Description: This file contains methods to facilitate finding functions that have been
               dynamically linked into the running target. It does this by examining the
               linkmaps of the target directly
  Attribution: this code is inspired by a linkmap method
               posted by the grugq to bugtraq in the post "More ELF buggery"
               http://seclists.org/bugtraq/2002/May/295
               The same technique was also known to Julien Vanegue,
               Author of Eresi. It is likely that this method may be part
               of Eresi's linkmap code although I have not dug into Eresi's
               linkmap code to find out the precise method used there.
 Important Note: the hash table in ELF files has entries of size Elf32_Word
                 regardless of the Elf class of the object
*/

#include <link.h>
#include "elfutil.h"
#include "target.h"
#include "util/logging.h"


//locate the address of the link map
//todo: this may be more architecture-specific than I'd like
addr_t locateLinkMap(ElfInfo* e)
{
  //the dynamic linker stores the address of its r_debug structure in
  //the DT_DEBUG entry of the in-memory .dynamic, and r_debug.r_map is
  //the head of the link map. This works with lazy binding, -z now and
  //programs built with -fno-plt (no DT_PLTGOT). GOT[1] only holds the
  //link map with lazy binding, so it is the fallback
  Elf_Data* data=getDataByERS(e,ERS_DYNAMIC);
  GElf_Shdr dynShdr;
  getShdrByERS(e,ERS_DYNAMIC,&dynShdr);
  int numEntries=data->d_size/sizeof(ElfXX_Dyn);
  addr_t gotAddr=0;
  for(int i=0;i<numEntries;i++)
  {
    GElf_Dyn dyn;
    if(!gelf_getdyn(data,i,&dyn))
    {
      death("gelf_getdyn failed\n");
    }
    if(dyn.d_tag==DT_PLTGOT)
    {
      gotAddr=dyn.d_un.d_ptr;
    }
    else if(dyn.d_tag==DT_DEBUG)
    {
      //the file holds 0 here, read the value the dynamic linker wrote
      ElfXX_Dyn memDyn;
      memcpyFromTarget((byte*)&memDyn,dynShdr.sh_addr+i*sizeof(ElfXX_Dyn),sizeof(memDyn));
      if(DT_DEBUG==memDyn.d_tag && memDyn.d_un.d_ptr)
      {
        struct r_debug rdebug;
        memcpyFromTarget((byte*)&rdebug,memDyn.d_un.d_ptr,sizeof(rdebug));
        if(rdebug.r_map)
        {
          return (addr_t)rdebug.r_map;
        }
      }
    }
  }
  if(!gotAddr)
  {
    death("cannot find the link map of the target: no DT_DEBUG value and no DT_PLTGOT\n");
  }
  //got[1] stores the address of the linkmap with lazy binding
  addr_t result;
  memcpyFromTarget((byte*)&result,gotAddr+sizeof(addr_t),sizeof(addr_t));
  return result;
}

//what a symbol lookup in one loaded object needs
typedef struct
{
  char* symName;
  addr_t symtab;
  addr_t strtab;
  addr_t versym;//0 if the object has no symbol versions
  ElfXX_Sym sym;//the symbol found
} SymbolLookup;

//1 if symIdx is a visible definition of the symbol looked up (the
//symbol is then in lookup->sym), 0 if it is another symbol or a
//hidden version, -1 if it is an undefined reference to it
static int checkSymbolCandidate(SymbolLookup* lookup,ElfXX_Word symIdx)
{
  logprintf(ELL_INFO_V4,ELS_LINKMAP,"symbol index is %i\n",symIdx);
  ElfXX_Sym sym;
  memcpyFromTarget((byte*)&sym,lookup->symtab+sizeof(ElfXX_Sym)*symIdx,sizeof(ElfXX_Sym));
  //strnmatchTarget compares the terminating null too, so names must
  //match exactly
  if(!strnmatchTarget(lookup->symName,lookup->strtab+sym.st_name))
  {
    return 0;
  }
  if(SHN_UNDEF==sym.st_shndx)
  {
    return -1;//this is an import symbol
  }
  if(lookup->versym)
  {
    uint16_t versym;
    memcpyFromTarget((byte*)&versym,lookup->versym+sizeof(uint16_t)*symIdx,sizeof(versym));
    if(versym & 0x8000)
    {
      return 0;//a hidden (non-default) version such as malloc@GLIBC_old
    }
  }
  lookup->sym=sym;
  return 1;
}

//look up through a DT_HASH (SysV) table. Returns the symbol index or
//STN_UNDEF. *readable is false if the table could not be read.
//Hash table entries are Elf32_Word in both ELF classes
static ElfXX_Word lookupSysvHash(SymbolLookup* lookup,addr_t hashtable,int symNameHash,bool* readable)
{
  uint32_t header[2];//nbucket, nchain
  *readable=memcpyFromTargetNoDeath((byte*)header,hashtable,sizeof(header));
  if(!*readable || 0==header[0])
  {
    *readable=false;
    return STN_UNDEF;
  }
  uint32_t numBuckets=header[0];
  uint32_t numChains=header[1];
  logprintf(ELL_INFO_V4,ELS_LINKMAP,"there are %i hashtable buckets and %i chains\n The hashtable lives at 0x%lx\n",numBuckets,numChains,(unsigned long)hashtable);
  addr_t buckets=hashtable+2*sizeof(uint32_t);
  addr_t chains=buckets+numBuckets*sizeof(uint32_t);
  uint32_t symIdx;
  memcpyFromTarget((byte*)&symIdx,buckets+sizeof(uint32_t)*((uint32_t)symNameHash % numBuckets),sizeof(symIdx));
  for(;symIdx!=STN_UNDEF && symIdx<numChains;
      memcpyFromTarget((byte*)&symIdx,chains+sizeof(uint32_t)*symIdx,sizeof(symIdx)))
  {
    int check=checkSymbolCandidate(lookup,symIdx);
    if(check)
    {
      return check>0?symIdx:STN_UNDEF;
    }
  }
  return STN_UNDEF;
}

//the hash function of DT_GNU_HASH tables
static uint32_t gnuHash(const char* name)
{
  uint32_t h=5381;
  for(const unsigned char* c=(const unsigned char*)name;*c;c++)
  {
    h=h*33+*c;
  }
  return h;
}

//look up through a DT_GNU_HASH table, as glibc's dl-lookup.c does:
//Bloom filter, bucket, then the hash chain, whose last entry has its
//low bit set. Bloom filter words are ElfW(Addr), the rest Elf32_Word
static ElfXX_Word lookupGnuHash(SymbolLookup* lookup,addr_t hashtable,bool* readable)
{
  uint32_t header[4];//nbuckets, symoffset, bloom_size, bloom_shift
  *readable=memcpyFromTargetNoDeath((byte*)header,hashtable,sizeof(header));
  if(!*readable || 0==header[0] || 0==header[2])
  {
    *readable=false;
    return STN_UNDEF;
  }
  uint32_t numBuckets=header[0];
  uint32_t symOffset=header[1];
  uint32_t bloomSize=header[2];
  uint32_t bloomShift=header[3];
  addr_t bloom=hashtable+sizeof(header);
  addr_t buckets=bloom+bloomSize*sizeof(addr_t);
  addr_t chains=buckets+numBuckets*sizeof(uint32_t);
  logprintf(ELL_INFO_V4,ELS_LINKMAP,"GNU hash table at 0x%lx with %i buckets\n",(unsigned long)hashtable,numBuckets);

  uint32_t h=gnuHash(lookup->symName);
  const uint32_t bitsPerWord=8*sizeof(addr_t);
  addr_t bloomWord;
  memcpyFromTarget((byte*)&bloomWord,bloom+sizeof(addr_t)*((h/bitsPerWord)%bloomSize),sizeof(bloomWord));
  addr_t mask=((addr_t)1<<(h%bitsPerWord)) | ((addr_t)1<<((h>>bloomShift)%bitsPerWord));
  if((bloomWord&mask)!=mask)
  {
    return STN_UNDEF;//definitely not in this object
  }
  uint32_t symIdx;
  memcpyFromTarget((byte*)&symIdx,buckets+sizeof(uint32_t)*(h%numBuckets),sizeof(symIdx));
  if(symIdx<symOffset)
  {
    return STN_UNDEF;
  }
  for(;;symIdx++)
  {
    uint32_t chainHash;
    memcpyFromTarget((byte*)&chainHash,chains+sizeof(uint32_t)*(symIdx-symOffset),sizeof(chainHash));
    if((chainHash|1)==(h|1))
    {
      int check=checkSymbolCandidate(lookup,symIdx);
      if(check)
      {
        return check>0?symIdx:STN_UNDEF;
      }
    }
    if(chainHash&1)
    {
      return STN_UNDEF;//end of this chain
    }
  }
}

//looks for the dynamic symbol with a given name
//in a linkmap entry
//returns true (and stores result) on success
bool locateSymbolInLinkMap(struct link_map* lm,addr_t* result,char* symName,int symNameHash)
{
  //todo: this is unsafe, need to check pages mapped into target
  //to make sure this access will be ok
  char nameBuf[256];
  memset(nameBuf, 0, 256);

  //Start out trying to copy a small amount, as trying to copy 256
  //bytes could extend past mapped memory
  int maxName = 32;
  do
  {
    memcpyFromTarget((byte*)nameBuf, (addr_t)lm->l_name, maxName);
  }
  while(nameBuf[maxName] != '\0' && (maxName += 32) <= 256);
  
  nameBuf[255]=0;
  if(!strlen(nameBuf))
  {
    //the executable itself has no name in the link map. It comes first,
    //and the dynamic linker binds to its definitions first too
    strcpy(nameBuf,"(the executable)");
  }
  
  logprintf(ELL_INFO_V2,ELS_LINKMAP,"Looking for symbol %s in link map for object %s loaded at 0x%lx with dynamic section at 0x%lx\n",symName,nameBuf,(unsigned long)lm->l_addr,(unsigned long)lm->l_ld);
    
  SymbolLookup lookup;
  memset(&lookup,0,sizeof(lookup));
  lookup.symName=symName;
  addr_t hashtable=0;
  addr_t gnuHashtable=0;
  
  //first we look at the link the linkmap entry has to the .dynamic section
  //for whatever program or library it corresponds to
  ElfXX_Dyn dyn;
  for(int i=0;;i++)
  {
    memcpyFromTarget((byte*)&dyn,(addr_t)(lm->l_ld+i),sizeof(dyn));
    if(dyn.d_tag==DT_NULL)
    {
      break;//end of .dynamic
    }
    //the dynamic linker rebases these entries in place, except in
    //objects it does not relocate (the vDSO)
    addr_t ptr=dyn.d_un.d_ptr;
    if(ptr && ptr<lm->l_addr)
    {
      ptr+=lm->l_addr;
    }
    switch(dyn.d_tag)
    {
    case DT_HASH:
      hashtable=ptr;
      break;
    case DT_GNU_HASH:
      gnuHashtable=ptr;
      break;
    case DT_STRTAB:
      lookup.strtab=ptr;
      break;
    case DT_SYMTAB:
      lookup.symtab=ptr;
      break;
    case DT_VERSYM:
      lookup.versym=ptr;
      break;
    default:
      break;
    }
  }

  if(!lookup.symtab || !lookup.strtab || (!hashtable && !gnuHashtable))
  {
    logprintf(ELL_WARN,ELS_LINKMAP,"Not examining symbols in library %s because not all the needed entries were found in the .dynamic section\n",nameBuf);
    return false;
  }

  //in practice, I sometimes see invalid hashtable entries and no good way that
  //I've found to detect them. So we just look for an invalid memory access and
  //bail when we get it, hope the symbol wasn't in that library
  bool readable;
  ElfXX_Word symIdx=gnuHashtable?
    lookupGnuHash(&lookup,gnuHashtable,&readable):
    lookupSysvHash(&lookup,hashtable,symNameHash,&readable);
  if(!readable)
  {
    logprintf(ELL_WARN,ELS_LINKMAP,"Not examining symbols in this library ('%s'), doesn't seem to contain valid hashtable\n",nameBuf);
    return false;
  }
  if(STN_UNDEF==symIdx)
  {
    return false;
  }
  logprintf(ELL_INFO_V1,ELS_LINKMAP,"Found symbol %s in %s\n",symName,nameBuf);
  *result=lm->l_addr+lookup.sym.st_value;//l_addr is used to rebase the symbol index
  return true;
}

//the passed ElfInfo object must correspond to the
//currently running target known to the methods
//in target.c
addr_t locateRuntimeSymbolInTarget(ElfInfo* e,char* name)
{
  //todo: cache this
  addr_t linkmapAddr=locateLinkMap(e);
  //there is a linkmap entry for the original binary and for each library that's been linked
  //in. We scan all the link maps and look for the symbol in the hash table of each
  //todo: is there a global hash table or something we can use. Some comments in
  //the code by grugq (mentioned in Attribution in the file header) seem to indicate
  //that he considers this method slow
  //for details of the linkmap structure see /usr/include/link.h

  struct link_map lm;
  memcpyFromTarget((byte*)&lm,linkmapAddr,sizeof(lm));
  for(;;memcpyFromTarget((byte*)&lm,(addr_t)lm.l_next,sizeof(lm)))
  {
    addr_t addr;//store the result address
    //can't seem to get rid of a sign cast warning in below line, it seems
    //different library versions of libelf have different signdness for the param there
    if(locateSymbolInLinkMap(&lm,&addr,name,elf_hash(name)))
    {
      return addr;
    }
    if(0==lm.l_next)
    {
      break;
    }
  }
  death("could not locate runtime symbol %s\n",name);
  return 0;
}
