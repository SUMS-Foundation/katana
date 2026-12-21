/*
  File: relocation.h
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
  Description:  methods to deal with relocation and by association with some symbol issues
*/

#include "relocation.h"
#include "util/util.h"
#include "patcher/target.h"
#include <assert.h>
#include "symbol.h"
#include "util/logging.h"
#include "elfutil.h"

int countRelocations(Elf_Scn* relocScn)
{
  if(!relocScn)
  {
    return 0;
  }
  GElf_Shdr shdr;
  getShdr(relocScn,&shdr);
  assert(SHT_REL==shdr.sh_type || SHT_RELA==shdr.sh_type);
  return shdr.sh_entsize?elf_getdata(relocScn,NULL)->d_size/shdr.sh_entsize:0;
}

RelocInfo getRelocation(ElfInfo* e,Elf_Scn* relocScn,int idx)
{
  GElf_Shdr shdr;
  getShdr(relocScn,&shdr);
  Elf_Data* data=elf_getdata(relocScn,NULL);
  GElf_Rela rela;
  bool ok;
  if(SHT_RELA==shdr.sh_type)
  {
    ok=gelf_getrela(data,idx,&rela);
  }
  else
  {
    GElf_Rel rel;
    ok=gelf_getrel(data,idx,&rel);
    rela.r_offset=rel.r_offset;
    rela.r_info=rel.r_info;
    rela.r_addend=0;
  }
  if(!ok)
  {
    death("Could not read relocation %i in %s: %s\n",idx,e->fname,elf_errmsg(-1));
  }
  RelocInfo reloc;
  reloc.e=e;
  reloc.scnIdx=shdr.sh_info;
  reloc.r_offset=rela.r_offset;
  reloc.r_addend=rela.r_addend;
  //ELF64 because it is GElf
  reloc.relocType=ELF64_R_TYPE(rela.r_info);
  reloc.symIdx=ELF64_R_SYM(rela.r_info);
  return reloc;
}

void setRelocationOffset(Elf_Scn* relocScn,int idx,addr_t offset)
{
  Elf_Data* data=elf_getdata(relocScn,NULL);
  GElf_Rela rela;
  GElf_Rel rel;
  bool ok;
  if(ELF_T_RELA==data->d_type)
  {
    ok=gelf_getrela(data,idx,&rela);
    rela.r_offset=offset;
    ok=ok && gelf_update_rela(data,idx,&rela);
  }
  else
  {
    ok=gelf_getrel(data,idx,&rel);
    rel.r_offset=offset;
    ok=ok && gelf_update_rel(data,idx,&rel);
  }
  if(!ok)
  {
    death("Could not change relocation %i: %s\n",idx,elf_errmsg(-1));
  }
}

char* const secondaryPLTSections[]={".plt.sec",".plt.bnd",NULL};

//x86 encodings in PLT entries
#if defined(KATANA_X86_64_ARCH)
static const byte endbr[]={0xf3,0x0f,0x1e,0xfa};//endbr64, in CET (IBT) entries
#else
static const byte endbr[]={0xf3,0x0f,0x1e,0xfb};//endbr32
#endif
#define X86_BND_PREFIX 0xf2 //MPX entries
#define X86_OPCODE_FF 0xff //opcode of jmp and push with a ModRM operand

int getPLTGotOperands(const byte* entry,int len,int* offsets,int maxOffsets)
{
  //PLT entries reach the GOT through "jmp *disp32" or, in PLT0,
  //"push disp32" (RIP-relative on x86-64, absolute in i386 non-PIC
  //code). CET entries start with endbr and MPX entries put a
  //bnd prefix before the jmp. Lazy stubs ("push $n; jmp") have no GOT
  //reference and yield nothing
  int count=0;
  int pos=0;
  while(pos<len && count<maxOffsets)
  {
    if(pos+sizeof(endbr)<=len && !memcmp(entry+pos,endbr,sizeof(endbr)))
    {
      pos+=sizeof(endbr);
      continue;
    }
    if(X86_BND_PREFIX==entry[pos])
    {
      pos++;
    }
    if(pos+6<=len && X86_OPCODE_FF==entry[pos] &&
       (MODRM_DISP32_JMP==entry[pos+1] || MODRM_DISP32_PUSH==entry[pos+1]))
    {
      offsets[count++]=pos+2;
      pos+=6;
      continue;
    }
    break;
  }
  return count;
}

int pltEntrySize(GElf_Shdr* shdr)
{
  //an entry holds at least a 6-byte indirect jmp. The i386 linker
  //sets sh_entsize of .plt to 4 although its entries are 16 bytes
  return shdr->sh_entsize>=6?shdr->sh_entsize:0x10;
}

addr_t pltOperandTarget(const byte* entry,int offset,addr_t entryAddr)
{
  int32_t disp;
  memcpy(&disp,entry+offset,4);
#if defined(KATANA_X86_64_ARCH)
  return entryAddr+offset+4+disp;//RIP-relative
#else
  return (uint32_t)disp;//absolute
#endif
}

void setPLTOperandTarget(byte* entry,int offset,addr_t entryAddr,addr_t target)
{
#if defined(KATANA_X86_64_ARCH)
  int32_t disp=(int32_t)(target-(entryAddr+offset+4));
#else
  int32_t disp=(int32_t)target;
#endif
  memcpy(entry+offset,&disp,4);
}

//the address of the GOT slot that the PLT entry at entryAddr jumps
//through, or 0 if the entry has no such jmp
static addr_t getPLTEntryGotSlot(const byte* entry,int len,addr_t entryAddr)
{
  int offsets[PLT_MAX_GOT_OPERANDS];
  int n=getPLTGotOperands(entry,len,offsets,PLT_MAX_GOT_OPERANDS);
  for(int i=0;i<n;i++)
  {
    if(MODRM_DISP32_JMP==entry[offsets[i]-1])//jmp, not push
    {
      return pltOperandTarget(entry,offsets[i],entryAddr);
    }
  }
  return 0;
}

//find the entry of section scnName whose jmp goes through slot.
//Returns 0 if slot is 0 or there is no such entry
static addr_t findPLTEntryForGotSlot(ElfInfo* e,char* scnName,addr_t slot)
{
  Elf_Scn* scn=getSectionByName(e,scnName);
  if(!slot || !scn)
  {
    return 0;
  }
  GElf_Shdr shdr;
  getShdr(scn,&shdr);
  Elf_Data* data=elf_getdata(scn,NULL);
  int entsize=pltEntrySize(&shdr);
  for(int off=0;data && off+entsize<=data->d_size;off+=entsize)
  {
    if(slot==getPLTEntryGotSlot((byte*)data->d_buf+off,entsize,shdr.sh_addr+off))
    {
      return shdr.sh_addr+off;
    }
  }
  return 0;
}

//find the entry whose jmp goes through slot in the PLTs that calls go
//to (the secondary PLTs, then .plt), each name followed by suffix
static addr_t findCallablePLTEntryForGotSlot(ElfInfo* e,const char* suffix,addr_t slot)
{
  char name[32];
  addr_t entry=0;
  for(int i=0;!entry && secondaryPLTSections[i];i++)
  {
    snprintf(name,sizeof(name),"%s%s",secondaryPLTSections[i],suffix);
    entry=findPLTEntryForGotSlot(e,name,slot);
  }
  if(!entry)
  {
    snprintf(name,sizeof(name),".plt%s",suffix);
    entry=findPLTEntryForGotSlot(e,name,slot);
  }
  return entry;
}

//the GOT slot that relocations of type relocType in relocScn give for symIdx
static addr_t findGotSlotForSym(ElfInfo* e,Elf_Scn* relocScn,int symIdx,int relocType)
{
  int numRelocs=countRelocations(relocScn);
  for(int i=0;i<numRelocs;i++)
  {
    RelocInfo reloc=getRelocation(e,relocScn,i);
    if(reloc.symIdx==symIdx && reloc.relocType==relocType)
    {
      return reloc.r_offset;
    }
  }
  return 0;
}

#if defined(KATANA_X86_64_ARCH)
#define R_JUMP_SLOT R_X86_64_JUMP_SLOT
#define R_GLOB_DAT R_X86_64_GLOB_DAT
#define DYN_RELOC_SCN ".rela.dyn"
#else
#define R_JUMP_SLOT R_386_JMP_SLOT
#define R_GLOB_DAT R_386_GLOB_DAT
#define DYN_RELOC_SCN ".rel.dyn"
#endif

static addr_t findJumpSlotForSym(ElfInfo* e,int symIdx)
{
  Elf_Scn* pltRelScn=hasERS(e,ERS_RELX_PLT)?getSectionByERS(e,ERS_RELX_PLT):NULL;
  return findGotSlotForSym(e,pltRelScn,symIdx,R_JUMP_SLOT);
}

static addr_t findGlobDatSlotForSym(ElfInfo* e,int symIdx)
{
  return findGotSlotForSym(e,getSectionByName(e,DYN_RELOC_SCN),symIdx,R_GLOB_DAT);
}

addr_t getGOTSlotForSym(ElfInfo* e,int symIdx)
{
  addr_t slot=findJumpSlotForSym(e,symIdx);
  if(!slot)
  {
    slot=findGlobDatSlotForSym(e,symIdx);
  }
  if(!slot)
  {
    death("could not find a GOT slot for symbol %i\n",symIdx);
  }
  return slot;
}

addr_t getPLTEntryForSym(ElfInfo* e,int symIdx)
{
  //find the GOT slot of the symbol, then the PLT entry that jumps
  //through it. This works for every PLT layout: classic, CET (calls go
  //to .plt.sec), MPX (.plt.bnd) and .plt.got, with or without lazy
  //binding. Katana's copies (.katana) are preferred when they exist
  addr_t slot=findJumpSlotForSym(e,symIdx);
  addr_t entry=findCallablePLTEntryForGotSlot(e,".katana",slot);
  if(!entry)
  {
    entry=findCallablePLTEntryForGotSlot(e,"",slot);
  }
  if(!entry)
  {
    //functions whose address is also taken get a GLOB_DAT slot and an
    //entry in .plt.got instead
    entry=findPLTEntryForGotSlot(e,".plt.got",findGlobDatSlotForSym(e,symIdx));
  }
  if(!entry)
  {
    death("could not find symbol in PLT\n");
  }
  return entry;
}

//relocations from code built with -fno-plt, which calls through the
//GOT slot itself. Returns false for any other relocation type
static bool relocateThroughGOT(RelocInfo* rel,idx_t symIdxDynamic,addr_t* value,int* bytesInAddr)
{
#if defined(KATANA_X86_64_ARCH)
  if(R_X86_64_GOTPCREL!=rel->relocType && R_X86_64_GOTPCRELX!=rel->relocType &&
     R_X86_64_REX_GOTPCRELX!=rel->relocType)
  {
    return false;
  }
  //G+GOT+A-P, 4 bytes, without relaxing the instruction
  *value=getGOTSlotForSym(rel->e,symIdxDynamic)+rel->r_addend-rel->r_offset;
  *bytesInAddr=4;
#else
  if(R_386_GOT32!=rel->relocType && R_386_GOT32X!=rel->relocType)
  {
    return false;
  }
  //only the form without a base register (ModRM mod=00 rm=101) is
  //supported: there the field holds the absolute slot address G+GOT+A
  Elf_Scn* relScn=elf_getscn(rel->e->e,rel->scnIdx);
  GElf_Shdr shdr;
  getShdr(relScn,&shdr);
  Elf_Data* scnData=elf_getdata(relScn,NULL);
  addr_t fieldOffset=rel->r_offset-shdr.sh_addr;
  if(fieldOffset<1 || fieldOffset+4>scnData->d_size ||
     MODRM_DISP32!=(((byte*)scnData->d_buf)[fieldOffset-1]&MODRM_MOD_RM_MASK))
  {
    death("R_386_GOT32/GOT32X relative to a GOT base register is not supported yet\n");
  }
  *value=getGOTSlotForSym(rel->e,symIdxDynamic)+rel->r_addend;
#endif
  return true;
}

//apply the given relocation
void applyRelocation(RelocInfo* rel,ELF_STORAGE_TYPE type)
{
  Elf_Scn* relScn=elf_getscn(rel->e->e,rel->scnIdx);
  GElf_Shdr shdr;
  getShdr(relScn,&shdr);
  if(type==IN_MEM && !(shdr.sh_flags&SHF_ALLOC))
  {
    //nothing to do, this section isn't in memory
    return;
  }
    
  addr_t addrToBeRelocated=rel->r_offset;

  addr_t newAddrAccessed;
  int bytesInAddr=sizeof(addr_t);//this is needed because for x86_64, it may actually
  //be less, some relocations are only for 32 bits
  int symIdx=rel->symIdx;
  GElf_Sym sym;
  getSymbol(rel->e,symIdx,&sym);

  byte symType=ELF64_ST_TYPE(sym.st_info);
  if(sym.st_shndx==SHN_UNDEF && 0==sym.st_value && STT_FUNC==symType)
  {
    char* symName=getString(rel->e,sym.st_name);
    logprintf(ELL_INFO_V2,ELS_RELOCATION,"applying relocation at 0x%x for symbol %s\n",(uint)addrToBeRelocated,symName);
    logprintf(ELL_INFO_V1,ELS_RELOCATION,"Symbol %s should be relocated from the PLT\n",symName);
    //get the index of the symbol in the dynamic symbol table, because
    //that's what we'll be matching against when looking at the symbols
    //referenced in .rel.plt
    idx_t symIdxDynamic=reindexSymbol(rel->e,rel->e,symIdx,ESFF_FUZZY_MATCHING_OK | ESFF_NEW_DYNAMIC);

    byte relocType=rel->relocType;
    if(!relocateThroughGOT(rel,symIdxDynamic,&newAddrAccessed,&bytesInAddr))
    {
      newAddrAccessed=getPLTEntryForSym(rel->e,symIdxDynamic);
      logprintf(ELL_INFO_V2,ELS_RELOCATION,"Relocated address at 0x%x to 0x%x, after PLT lookup\n",(uint)addrToBeRelocated,newAddrAccessed);
      //may have to do some additional fixups
      //use if structure rather than switch b/c of duplicate
      //case values
      if(R_386_PC32==relocType || R_X86_64_PC32==relocType)
      {
        newAddrAccessed=newAddrAccessed-rel->r_offset-4;//4 b/c 32 bits
        bytesInAddr=4;
      }
      else if(R_X86_64_PLT32==relocType)//same value as R_386_PLT32
      {
        //L+A-P with L the PLT entry
        newAddrAccessed=newAddrAccessed+rel->r_addend-rel->r_offset;
        bytesInAddr=4;
      }
      else if(R_X86_64_PC64==relocType)
      {
        newAddrAccessed=newAddrAccessed-rel->r_offset-8;
      }
    }
  }
  else
  {
    //regular relocation, not dealing with the PLT
    addr_t addrNew=sym.st_value;
    logprintf(ELL_INFO_V2,ELS_RELOCATION,"applying RELA relocation at 0x%x for symbol %s\n",(uint)addrToBeRelocated,getString(rel->e,sym.st_name));
    logprintf(ELL_INFO_V3,ELS_RELOCATION,"\tRelocation type is %i and addend is 0x%x\n",rel->relocType,rel->r_addend);
    if(R_386_32==rel->relocType || R_X86_64_32==rel->relocType || R_X86_64_64==rel->relocType)
    {
      logprintf(ELL_INFO_V3,ELS_RELOCATION,"\tRELA relocation at 0x%zx is straight 32 or 64 bit\n",addrToBeRelocated);
      newAddrAccessed=addrNew+rel->r_addend;
#ifdef KATANA_X86_64_ARCH
      if(R_X86_64_32==rel->relocType)
      {
        bytesInAddr=4;//not using all 8 bytes the architecture might suggest
      }
#endif
    }
    else if(R_386_PC32==rel->relocType || R_X86_64_PC32==rel->relocType ||
            R_X86_64_PLT32==rel->relocType)
    {
      //a PLT32 call to a function defined in the program itself is
      //resolved like PC32
      logprintf(ELL_INFO_V3,ELS_RELOCATION,"\tRELA relocation at 0x%zx is PC32\n",addrToBeRelocated);
#ifdef KATANA_X86_64_ARCH
      bytesInAddr=4;//not using all 8 bytes the architecture might suggest
#endif
      logprintf(ELL_INFO_V4,ELS_RELOCATION,"\taddrNew: 0x%zx, r_offset: 0x%zx\n",addrNew,rel->r_offset);
      newAddrAccessed=addrNew+rel->r_addend-rel->r_offset;

    }
    else if(R_X86_64_32S==rel->relocType)
    {
      newAddrAccessed=addrNew+signExtend32To64(rel->r_addend);
      bytesInAddr=4;//a 32-bit field, sign-extended by the CPU
    }
    else
    {
      death("relocation type %i we can't handle yet (for RELA)\n",rel->relocType);
    }

  }

  if(IN_MEM & type && shdr.sh_flags & SHF_ALLOC)
  {
    logprintf(ELL_INFO_V4,ELS_RELOCATION,"Writing 0x%zx at 0x%zx\n",newAddrAccessed,addrToBeRelocated);
    memcpyToTarget(addrToBeRelocated,(byte*)&newAddrAccessed,bytesInAddr);
  }
  if(ON_DISK & type)
  {
    Elf_Data* data=elf_getdata(relScn,NULL);
    void* dataptr=data->d_buf+(addrToBeRelocated-shdr.sh_addr);
    memcpy(dataptr,&newAddrAccessed,bytesInAddr);
  }
}

//apply a list of relocations (list value type is GElf_Reloc)
void applyRelocations(List* relocs,ELF_STORAGE_TYPE type)
{
  for(List* li=relocs;li;li=li->next)
  {
    applyRelocation(li->value,type);
  }
}


//The addend of a relocation from a REL section, which the relocated
//field itself holds
static addr_t computeAddend(RelocInfo* reloc)
{
  switch(reloc->relocType)
  {
  case R_386_COPY:
  case R_386_GLOB_DAT:
  case R_386_JMP_SLOT:
    //these have no addend, and r_offset may not even be in the section
    return 0;
  }

  GElf_Sym sym;
  getSymbol(reloc->e,reloc->symIdx,&sym);
  //st_value of a common symbol is an alignment, not an address
  addr_t symVal=SHN_COMMON==sym.st_shndx?0:sym.st_value;
  Elf_Scn* scn=elf_getscn(reloc->e->e,reloc->scnIdx);
  word_t field=getWordAtAbs(scn,reloc->r_offset,IN_MEM);
  switch(reloc->relocType)
  {
  case R_386_32:
    return field-symVal;
  case R_386_GOT32:
  case R_386_GOT32X:
    //nothing relocates the field before the patch is applied
    return field;
  case R_386_PC32:
    {
      //the CPU adds the field to the address of the next instruction
      addr_t addend=field-symVal+reloc->r_offset+sizeof(addr_t);
      if(0==symVal && addend==reloc->r_offset)
      {
        //the linker has not resolved the field, so it still holds the
        //addend that makes it relative to the next instruction
        return -sizeof(addr_t);
      }
      return addend;
    }
  default:
    death("Relocation type %i is not supported in REL sections\n",reloc->relocType);
  }
  return 0;
}

static void appendRelocation(List** head,List** tail,RelocInfo reloc,Elf_Scn* relocScn)
{
  GElf_Shdr shdr;
  getShdr(relocScn,&shdr);
  RelocInfo* copy=zmalloc(sizeof(RelocInfo));
  *copy=reloc;
  if(SHT_REL==shdr.sh_type)
  {
    copy->r_addend=computeAddend(copy);
  }
  List* li=zmalloc(sizeof(List));
  li->value=copy;
  listAppend(head,tail,li);
}

List* getRelocationItemsInRange(ElfInfo* e,Elf_Scn* relocScn,addr_t lowAddr,addr_t highAddr)
{
  List* head=NULL;
  List* tail=NULL;
  int numRelocs=countRelocations(relocScn);
  for(int i=0;i<numRelocs;i++)
  {
    RelocInfo reloc=getRelocation(e,relocScn,i);
    if(reloc.r_offset>=lowAddr && reloc.r_offset<=highAddr)
    {
      appendRelocation(&head,&tail,reloc,relocScn);
    }
  }
  return head;
}

List* getRelocationItemsFor(ElfInfo* e,int symIdx)
{
  List* head=NULL;
  List* tail=NULL;
  for(Elf_Scn* scn=elf_nextscn(e->e,NULL);scn;scn=elf_nextscn(e->e,scn))
  {
    GElf_Shdr shdr;
    getShdr(scn,&shdr);
    if(SHT_REL!=shdr.sh_type && SHT_RELA!=shdr.sh_type)
    {
      continue;
    }
    int numRelocs=countRelocations(scn);
    for(int i=0;i<numRelocs;i++)
    {
      RelocInfo reloc=getRelocation(e,scn,i);
      if(reloc.symIdx==symIdx)
      {
        appendRelocation(&head,&tail,reloc,scn);
      }
    }
  }
  return head;
}

//get the section containing relocations for the given function
//if want only the general relocation section, pass null for function name
//return NULL if there is no relocation section
Elf_Scn* getRelocationSection(ElfInfo* e,char* fnname)
{
  //with -ffunction-sections every function has its own relocation section
  static const char* const prefixes[]={".rel.text",".rela.text"};
  char buf[1024];
  Elf_Scn* relocScn=NULL;
  for(int i=0;!relocScn && i<2;i++)
  {
    snprintf(buf,sizeof(buf),"%s.%s",prefixes[i],fnname);
    relocScn=getSectionByName(e,buf);
  }
  for(int i=0;!relocScn && i<2;i++)
  {
    relocScn=getSectionByName(e,prefixes[i]);
  }
  if(!relocScn)
  {
    logprintf(ELL_INFO_V1,ELS_RELOCATION,"function %s in %s has no relocation section\n",fnname,e->fname);
  }
  return relocScn;
}

