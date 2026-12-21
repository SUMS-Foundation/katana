/*
  File: patchapply.c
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
  Date: January 2010
  Description: Read patch object files and apply them
*/

#include "elfutil.h"
#include "dwarftypes.h"
#include "hotpatch.h"
#include "target.h"
#include "fderead.h"
#include "dwarfvm.h"
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include "relocation.h"
#include "versioning.h"
#include <assert.h>
#include "symbol.h"
#include "elfwriter.h"
#include "util/logging.h"
#include "linkmap.h"
#include "safety.h"
#include "info/fdedump.h"
#include "constants.h"
#include <sys/wait.h>
#include <unistd.h>
#include "pmap.h"
#include "patchapply.h"
#include "katana_config.h"

ElfInfo* patchedBin=NULL;
ElfInfo* targetBin=NULL;
static addr_t patchTextAddr=0;
static addr_t patchDataAddr=0;

static void transformVarData(VarInfo* var,Map* fdeMap,ElfInfo* patch)
{
  logprintf(ELL_INFO_V2,ELS_PATCHAPPLY,"transforming var %s\n",var->name);
  FDE* transformerFDE=mapGet(fdeMap,&var->type->fde);
  if(!transformerFDE)
  {
    //todo: roll back atomically
    death("could not find transformer for variable %s referencing fde%i\n",var->name,var->type->fde);
  }
  patchDataWithFDE(var,transformerFDE,targetBin,patch,patchedBin);
}

//makes the symbol at symIdx, the same in targetBin and patchedBin, refer
//to a new address in patchedBin
static void moveSymbolInPatchedBin(int symIdx,addr_t newAddr)
{
  GElf_Sym sym;
  getSymbol(targetBin,symIdx,&sym);
  sym.st_value=newAddr;
  gelf_update_sym(getDataByERS(patchedBin,ERS_SYMTAB),symIdx,&sym);
}

//adds a symbol for a function or variable that the target did not have
static void addSymbolToPatchedBin(char* name,int type,char* scnName,addr_t addr)
{
  ElfXX_Sym sym;
  memset(&sym,0,sizeof(ElfXX_Sym));
  //todo: might not always be the case that it's global
  sym.st_info=ELFXX_ST_INFO(STB_GLOBAL,type);
  sym.st_name=addStrtabEntry(patchedBin,name);
  sym.st_shndx=elf_ndxscn(getSectionByName(patchedBin,scnName));
  sym.st_value=addr;
  addSymtabEntry(patchedBin,&sym);
}

static void relocateVar(VarInfo* var,ElfInfo* targetBin)
{
  int symIdx=getSymtabIdx(targetBin,var->name);

  //do this first so that addend computation will be done
  //before we change the symtab entry
  List* relocItems=getRelocationItemsFor(patchedBin,symIdx);

  //record in the patched binary that we're putting the variable here
  moveSymbolInPatchedBin(symIdx,var->newLocation);

  logprintf(ELL_INFO_V4,ELS_PATCHAPPLY,"var new location is 0x%x\n",var->newLocation);

  //we do need to do this because may contain some relocations
  //not in new code
  applyRelocations(relocItems,IN_MEM);
}

//an indirect jmp (6 bytes) followed by the address it jumps to
#define TRAMPOLINE_LEN (6+sizeof(addr_t))

//The trampoline overwrites the start of the old function, so stop
//before changing anything if it would run into whatever comes next
static void checkRoomForTrampoline(SubprogramInfo* func)
{
  int idx=getSymtabIdx(targetBin,func->name);
  if(STN_UNDEF==idx)
  {
    return;//a new function, nothing jumps to it from an old one
  }
  addr_t start=getSymAddress(targetBin,idx);
  for(int i=1;i<targetBin->symTabCount;i++)
  {
    GElf_Sym sym;
    getSymbol(targetBin,i,&sym);
    if(SHN_UNDEF!=sym.st_shndx && SHN_ABS!=sym.st_shndx &&
       STT_TLS!=ELF64_ST_TYPE(sym.st_info) &&
       sym.st_value>start && sym.st_value-start<TRAMPOLINE_LEN)
    {
      death("Cannot patch function %s: the jump to its new version needs %i bytes and only %i are free\n",
            func->name,(int)TRAMPOLINE_LEN,(int)(sym.st_value-start));
    }
  }
}

static void insertTrampolineJump(addr_t insertAt,addr_t jumpTo)
{
  logprintf(ELL_INFO_V2,ELS_PATCHAPPLY,"inserting a jump at 0x%zx to 0x%zx\n",insertAt,jumpTo);
  int len=TRAMPOLINE_LEN;
  byte code[TRAMPOLINE_LEN]={0xFF,0x25};//jmp through a memory location
#ifdef KATANA_X86_ARCH
  uint32 operand=insertAt+6;//absolute address of that location
#elif defined(KATANA_X86_64_ARCH)
  uint32 operand=0;//relative to the end of the jmp
#else
  #error Unknown architecture
#endif
  memcpy(code+2,&operand,sizeof(operand));
  memcpy(code+6,&jumpTo,sizeof(jumpTo));
  
  memcpyToTarget(insertAt,code,len);
  //todo: probably don't need verify as memcpyToTarget can
  //be made to verify it's writings
  byte* verify=zmalloc(len);
  memcpyFromTarget(verify,insertAt,len);
  if(memcmp(code,verify,len))
  {
    death("failed to copy code into target properly\n");
  }
  free(verify);
}

static void applyVariablePatch(VarInfo* var,Map* fdeMap,ElfInfo* patch)
{
  int idx=getSymtabIdx(targetBin,var->name);
  int symIdxInPatch=getSymtabIdx(patch,var->name);
  GElf_Sym symInPatch;
  if(STN_UNDEF!=symIdxInPatch)
  {
    getSymbol(patch,symIdxInPatch,&symInPatch);
    var->newLocation=patchDataAddr+symInPatch.st_value;
  }
  if(idx!=STN_UNDEF)
  {
    logprintf(ELL_INFO_V1,ELS_PATCHAPPLY,"Fixing up existing variable %s\n",var->name);
    GElf_Sym sym;
    //todo: should make space for the variable in .data.new or something
    getSymbol(targetBin,idx,&sym);
    var->oldLocation=sym.st_value;
    //now always relocating because the contents of .data.new may matter. todo: is this correct
    if(!var->newLocation)
    {
      var->newLocation=var->oldLocation;//didn't need to relocate the bar
    }
    if(var->type->fde)//might not have an fde if just a constant with a changed initializer
    {
      transformVarData(var,fdeMap,patch);
    }
    if(var->newLocation!=var->oldLocation)
    {
      //do need to do this because may contain some relocations
      //not in .rela.text.new
      relocateVar(var,targetBin);
    }
  }
  else
  {
    logprintf(ELL_INFO_V1,ELS_PATCHAPPLY,"Creating new variable %s\n",var->name);
    
    if(STN_UNDEF==symIdxInPatch)
    {
      death("patch symbol table didn't have symbol for new variable %s\n",var->name);
    }
    addSymbolToPatchedBin(var->name,STT_OBJECT,".data.new",var->newLocation);
  }
}

static void applyFunctionPatch(SubprogramInfo* func)
{
  logprintf(ELL_INFO_V2,ELS_PATCHAPPLY,"patching function %s\n",func->name);
  //the whole text of the patch is already mapped in at patchTextAddr
  addr_t addr=patchTextAddr+func->lowpc;
  int idx=getSymtabIdx(targetBin,func->name);
  if(STN_UNDEF==idx)
  {
    addSymbolToPatchedBin(func->name,STT_FUNC,".text.new",addr);
    return;
  }
  //keep track of where the function is for future patches
  moveSymbolInPatchedBin(idx,addr);
  insertTrampolineJump(getSymAddress(targetBin,idx),addr);
}

//copies the section with name from patch into patchedBin with name newName
//if newName is NULL, it will be taken to be the same as name
static addr_t copyInEntireSection(ElfInfo* patch,char* name,char* newName)
{
  //todo: make sure copy in section word-aligned. Maybe even page
  //aligned? I don't think the latter is required though
  if(!newName)
  {
    newName=name;
  }
  //todo: perhaps might make more sense to mmap that part of the file?
  Elf_Scn* scn=getSectionByName(patch,name);
  if(!scn)
  {
    death("Failed to find section %s in patch\n",name);
  }
  Elf_Data* data=elf_getdata(scn,NULL);
  if(!data)
  {
    death("Failed to find data for section %s in patch\n",name);
  }
  addr_t addr=getFreeSpaceInTarget(data->d_size);
  if(data->d_size)
  {
    logprintf(ELL_INFO_V1,ELS_PATCHAPPLY,"mapping in the entirety of %s Copying %li bytes to 0x%lx\n",name,(long)data->d_size,(unsigned long)addr);
    memcpyToTarget(addr,data->d_buf,data->d_size);
  }
  else
  {
    logprintf(ELL_WARN,ELS_PATCHAPPLY,"Section %s does not contain any data, so cannot map it in\n",name);
  }

  //and create a section for it
  Elf_Scn* newscn = elf_newscn (patchedBin->e);
  GElf_Shdr shdr;
  getShdr(scn,&shdr);
  shdr.sh_addr=addr;
  shdr.sh_name=addShdrStrtabEntry(patchedBin,newName);
  shdr.sh_flags|=SHF_ALLOC;
  shdr.sh_link=0;//todo: should this be set?
  shdr.sh_info=0;//todo: should this be set?
  gelf_update_shdr(newscn,&shdr);
  Elf_Data* newdata=elf_newdata(newscn);
  *newdata=*data;
  newdata->d_buf=zmalloc(newdata->d_size);
  memcpy(newdata->d_buf,data->d_buf,data->d_size);

  //add a symbol
  ElfXX_Sym sym;
  memset(&sym,0,sizeof(ElfXX_Sym));
  sym.st_info=ELFXX_ST_INFO(STB_LOCAL,STT_SECTION);
  sym.st_name=0;//traditionally section symbols have no name (I dunno why) and
  //keeping this consistency helps in reindexing symbols
  sym.st_shndx=elf_ndxscn(newscn);
  sym.st_value=addr;
  addSymtabEntry(patchedBin,&sym);
  return addr;
}


//write out an ELF file representing the patched process, to find the
//new symbols and addresses in. It keeps the program headers of the
//target although sections have moved, so it cannot be run
static void writeOutPatchedBin(bool flushToDisk)
{
  //just mark everything as dirty, easier than keeping track on low level
  //todo: as optimization could keep track at low level
  elf_flagelf(patchedBin->e,ELF_C_SET,ELF_F_DIRTY);

  elf_flagelf(patchedBin->e,ELF_C_CLR,ELF_F_LAYOUT);
  if(elf_update(patchedBin->e,ELF_C_NULL)<0)
  {
    death("Failed to lay out the patched ELF file: %s\n",elf_errmsg(-1));
  }
  GElf_Ehdr ehdr;
  if(!gelf_getehdr(patchedBin->e,&ehdr))
  {
    death("Failed to get the ELF header of the patched ELF file: %s\n",elf_errmsg(-1));
  }
  for(int i=0;i<ehdr.e_phnum;i++)
  {
    GElf_Phdr phdr;
    if(!gelf_getphdr(targetBin->e,i,&phdr))
    {
      death("Failed to get program header %i of the target: %s\n",i,elf_errmsg(-1));
    }
    gelf_update_phdr(patchedBin->e,i,&phdr);
  }

  elf_flagelf(patchedBin->e,ELF_C_SET,ELF_F_DIRTY);
  elf_flagelf(patchedBin->e,ELF_C_SET,ELF_F_LAYOUT);
  if(elf_update(patchedBin->e,flushToDisk?ELF_C_WRITE:ELF_C_NULL)<0)
  {
    death("Failed to write out the patched ELF file: %s\n",elf_errmsg(-1));
  }
}


//called once the sections have been mapped from the patch into
//the binary so that relocations are correct: refer to the correct
//symbol indices and PC relative relocations are ok
static void fixupPatchRelocations(ElfInfo* patch)
{
  Elf_Scn* relTextScn=getSectionByName(patch,".rela.text.new");
  //go through and reindex all of the symbols
  Elf_Data* data=elf_getdata(relTextScn,NULL);
  int numRelocs=data->d_size/sizeof(ElfXX_Rela);
  Elf_Scn* textScn=getSectionByName(patch,".text.new");
  Elf_Data* textData=elf_getdata(textScn,NULL);
  GElf_Shdr shdr;
  getShdr(textScn,&shdr);
  addr_t oldTextNewStart=shdr.sh_addr;

  for(int i=0;i<numRelocs;i++)
  {
    ElfXX_Rela* rela=((ElfXX_Rela*)data->d_buf)+i;
    int symIdx=ELFXX_R_SYM(rela->r_info);
    int type=ELFXX_R_TYPE(rela->r_info);
    GElf_Sym sym;
    getSymbol(patch,symIdx,&sym);

    int flags=ESFF_MANGLED_OK | ESFF_BSS_MATCH_DATA_OK;
    if(ELF64_ST_TYPE(sym.st_info)!=STT_SECTION)
    {
      flags|=ESFF_VERSIONED_SECTIONS_OK;
    }
    int reindex=reindexSymbol(patch,patchedBin,symIdx,flags);
    logprintf(ELL_INFO_V2,ELS_SYMBOL,"reindexed to %i at 0x%x\n",reindex,(uint)getSymAddress(patchedBin,reindex));
    if(STN_UNDEF==reindex)
    {
      death("Could not reindex symbol from patch to patchedBin\n");
    }
    rela->r_info=ELFXX_R_INFO(reindex,type);
    addr_t newOffset=rela->r_offset-oldTextNewStart+patchTextAddr;

    //fix up PC32-relocations so we keep the same absolute address
    //hopefully most of them will be properly fixed up by PLT or GOT
    //todo: even allow this at all? Issue warning later
    //if some not taken care of?
    if(type==R_386_PC32 || type==R_X86_64_PC32 || type==R_X86_64_PLT32)
    {
      assert(rela->r_offset+sizeof(uint32) <= textData->d_size);
      uint32 addrAccessed;
      memcpy(&addrAccessed,textData->d_buf+rela->r_offset,sizeof(addrAccessed));
      //if we were using a PC-relative relocation and the PC wasn't in the patch text,
      //have to update it for this relocation
      //todo: don't do this if the relocation was actually
      //for something relative to the patch
      addr_t diff=patchTextAddr-oldTextNewStart;
      logprintf(ELL_INFO_V2,ELS_RELOCATION,"for PC32 relocation, modifying access at 0x%x to access 0x%x by adding 0x%x\n",(uint)newOffset,(uint)(addrAccessed+diff),(uint)diff);
      addr_t newAddr=addrAccessed+diff;
        
      memcpyToTarget(newOffset,(byte*)&newAddr,4);//always copy only 4 bytes b/c this is PC32
        //todo: I'm not sure this is necessary here, since we do
        //relocations later. I think it is though. Look into this
    }
    if(R_X86_64_PC64==type)
    {
      death("Support for R_X86_64_PC64 still needs to be implemented. Please file a bug report\n");
    }
    rela->r_offset=newOffset;
  }
}

typedef struct
{
  addr_t oldAddr;
  addr_t size;
  addr_t newAddr;
} GotCopy;

//where address target in one of the GOT sections in gots is in its copy,
//or 0 if target is in none of them
static addr_t translateToGotCopy(addr_t target,GotCopy* gots,int numGots)
{
  for(int g=0;g<numGots;g++)
  {
    if(gots[g].size && target>=gots[g].oldAddr && target<gots[g].oldAddr+gots[g].size)
    {
      return target-gots[g].oldAddr+gots[g].newAddr;
    }
  }
  return 0;
}

//rewrite the GOT operands of the PLT copy pltScn (copied from oldPLTAddress)
//so they reach the copies of the GOT sections in gots. Lazy stubs have no
//GOT operand; their relative jmp to PLT0 still holds
static void rewritePLTCopy(Elf_Scn* pltScn,addr_t oldPLTAddress,GotCopy* gots,int numGots)
{
  GElf_Shdr shdr;
  getShdr(pltScn,&shdr);
  Elf_Data* pltData=elf_getdata(pltScn,NULL);
  int entsize=pltEntrySize(&shdr);
  for(int entryOffset=0;entryOffset+entsize<=pltData->d_size;entryOffset+=entsize)
  {
    byte* entry=(byte*)pltData->d_buf+entryOffset;
    int offsets[PLT_MAX_GOT_OPERANDS];
    int n=getPLTGotOperands(entry,entsize,offsets,PLT_MAX_GOT_OPERANDS);
    for(int i=0;i<n;i++)
    {
      addr_t target=pltOperandTarget(entry,offsets[i],oldPLTAddress+entryOffset);
      addr_t newTarget=translateToGotCopy(target,gots,numGots);
      if(!newTarget)
      {
        logprintf(ELL_WARN,ELS_PATCHAPPLY,"PLT entry at 0x%zx refers to 0x%zx, outside the GOT\n",(size_t)(oldPLTAddress+entryOffset),(size_t)target);
        continue;
      }
      setPLTOperandTarget(entry,offsets[i],shdr.sh_addr+entryOffset,newTarget);
      memcpyToTarget(shdr.sh_addr+entryOffset+offsets[i],entry+offsets[i],4);
    }
  }
}

//fill a GOT copy at newAddr with the target's live GOT at oldAddr.
//The executable on disk holds unresolved slots (lazy stub addresses,
//empty GOT[1] and GOT[2]); with BIND_NOW the lazy stubs are never set
//up, so the copy must carry the values the dynamic linker wrote
static void copyLiveGOT(addr_t oldAddr,addr_t newAddr,word_t size)
{
  byte* buf=zmalloc(size);
  memcpyFromTarget(buf,oldAddr,size);
  memcpyToTarget(newAddr,buf,size);
  free(buf);
}

//copy PLT and GOT to new locations, as we may need to expand them
///todo: this function may not work for x86-64 Large Code Model
static void katanaPLT(void)
{
  //todo: need to handle this differently if patching
  //something that's already been patched
  
  //we do the following
  //1. copy .plt, .got, and .got.plt into new locations (%.katana)
  //2. copy .rel(a).plt and .rel(a).rel(a).plt into new locations (%.katana)
  //   rel(a).rel(a).plt not implemented yet because I don't know what it does
  //3. fix up relocations/addresses as necessary
  //currently we copy them without any changes. The purpose of this is so that
  //32-bit calls in .text/etc will work correctly after we've relocated other
  //sections. Eventually we will also allow adding in new symbols

  if(!targetBin->sectionIndices[ERS_PLT])
  {
    //built with -fno-plt: calls go through the GOT directly, and
    //relocations against the GOT use the target's own GOT
    logprintf(ELL_INFO_V1,ELS_PATCHAPPLY,"target has no .plt, not copying the PLT and GOT\n");
    return;
  }
  GElf_Shdr shdr;
  getShdrByERS(targetBin,ERS_GOT,&shdr);
  addr_t oldGOTAddress=shdr.sh_addr;
  word_t oldGOTSize=shdr.sh_size;
  addr_t oldGOTPLTAddress=0;
  addr_t newGOTPLTAddress=0;
  word_t oldGOTPLTSize=0;

  //////////////////////////////////////////////////
  //copy in the PLT section so other sections can reference it
  getShdrByERS(targetBin,ERS_PLT,&shdr);
  addr_t oldPLTAddress=shdr.sh_addr;
  copyInEntireSection(targetBin,".plt",".plt.katana");
  Elf_Scn* pltScn=getSectionByName(patchedBin,".plt.katana");
  assert(pltScn);
  patchedBin->sectionIndices[ERS_PLT]=elf_ndxscn(pltScn);

  
  //////////////////////////////////////////////////////////////////
  //deal with GOT/PLTGOT stuff
  //copy in .got and .got.plt. We will not have to do anything strange
  //to these sections: they contain absolute addresses
  //it is my understanding (based on p. 47 of the Elf Format Reference at
  //http://www.skyfree.org/linux/references/Elf_Format.pdf) that the first
  //entry will always be the address of the .dynamic section. I am not sure
  //whether this resides in .got or .got.plt
  //todo: figure out what does reside in .got if .got.plt exists
  addr_t newGOTAddress=copyInEntireSection(targetBin,".got",".got.katana");
  copyLiveGOT(oldGOTAddress,newGOTAddress,oldGOTSize);
  Elf_Scn* gotScn=getSectionByName(patchedBin,".got.katana");
  assert(gotScn);
  patchedBin->sectionIndices[ERS_GOT]=elf_ndxscn(gotScn);
  if(getSectionByName(targetBin,".got.plt"))
  {
    getShdrByERS(targetBin,ERS_GOTPLT,&shdr);
    oldGOTPLTAddress=shdr.sh_addr;
    oldGOTPLTSize=shdr.sh_size;
    newGOTPLTAddress=copyInEntireSection(targetBin,".got.plt",".got.plt.katana");
    copyLiveGOT(oldGOTPLTAddress,newGOTPLTAddress,oldGOTPLTSize);
    Elf_Scn* gotPltScn=getSectionByName(patchedBin,".got.plt.katana");
    assert(gotPltScn);
    patchedBin->sectionIndices[ERS_GOTPLT]=elf_ndxscn(gotPltScn);
  }

  ////////////////////////////////////////////////////////////////
  //deal with RELPLT stuff
  char* pltRelScnName=".rela.plt";
  Elf_Scn* pltRelScn=getSectionByName(targetBin,pltRelScnName);
  if(!pltRelScn)
  {
    pltRelScnName=".rel.plt";
    pltRelScn=getSectionByName(targetBin,pltRelScnName);
  }
  if(pltRelScn)
  {
    char buffer[128];
    snprintf(buffer,128,"%s.katana",pltRelScnName);
    copyInEntireSection(targetBin,pltRelScnName,buffer);
    pltRelScn=getSectionByName(patchedBin,buffer);
    assert(pltRelScn);
    patchedBin->sectionIndices[ERS_RELX_PLT]=elf_ndxscn(pltRelScn);
    //now have to make this section reference our new plt section, not the old plt section
    getShdr(pltRelScn,&shdr);
    shdr.sh_link=patchedBin->sectionIndices[ERS_SYMTAB];
    shdr.sh_info=elf_ndxscn(pltScn);
    gelf_update_shdr(pltRelScn,&shdr);
    //.rela.plt does not actually exist to relocate addresses in the PLT
    //It provides relocation entries which describe how to get to GOT entries.
    //so what we need to do now to make .rela.plt.katana behave properly
    //is change the r_offset values to make it refer to entries in .got.plt.katana (if it exists)
    //or .got.katana if it does not
    //todo: should perhaps read the PLTGOT entry in .dynamic for this?
    //      or maybe the symbol _GLOBAL_OFFSET_TABLE_?
    //      It's unclear from the ABI
    addr_t oldAddress=oldGOTPLTAddress;
    addr_t newAddress=newGOTPLTAddress;
    if(!oldAddress)
    {
      oldAddress=oldGOTAddress;
      newAddress=newGOTAddress;
    }
    for(int i=0;i<countRelocations(pltRelScn);i++)
    {
      //todo: should we check the type or are we just assuming it's always JUMP_SLOT
      addr_t slot=getRelocation(patchedBin,pltRelScn,i).r_offset;
      setRelocationOffset(pltRelScn,i,slot-oldAddress+newAddress);
    }
  }
  //todo: what do we need to do with .rela.rela.plt? What is it for?
  //      doesn't seem to be mentioned in any standards

  ////////////////////////////////////////////////////
  //actually deal with the PLT
  //point the GOT operands of the PLT copies at the GOT copies
  GotCopy gots[]={{oldGOTAddress,oldGOTSize,newGOTAddress},
                  {oldGOTPLTAddress,oldGOTPLTSize,newGOTPLTAddress}};
  int numGots=sizeof(gots)/sizeof(gots[0]);
  rewritePLTCopy(pltScn,oldPLTAddress,gots,numGots);
  for(int i=0;secondaryPLTSections[i];i++)
  {
    Elf_Scn* scn=getSectionByName(targetBin,secondaryPLTSections[i]);
    if(scn)
    {
      char newName[32];
      snprintf(newName,sizeof(newName),"%s.katana",secondaryPLTSections[i]);
      GElf_Shdr oldShdr;
      getShdr(scn,&oldShdr);
      copyInEntireSection(targetBin,secondaryPLTSections[i],newName);
      rewritePLTCopy(getSectionByName(patchedBin,newName),oldShdr.sh_addr,gots,numGots);
    }
  }
}

static word_t sectionSizeOrZero(ElfInfo* e,char* name)
{
  Elf_Scn* scn=getSectionByName(e,name);
  if(!scn)
  {
    return 0;
  }
  GElf_Shdr shdr;
  getShdr(scn,&shdr);
  return shdr.sh_size;
}

//how much memory the sections of the patch and the copies of the PLT and
//GOT need in the target
static word_t memoryNeeded(ElfInfo* patch)
{
  word_t amount=0;
  char* sectionsToMapIn[]={".text.new",".rodata.new",".data.new",".rela.text.new",NULL};
  for(int i=0;sectionsToMapIn[i];i++)
  {
    amount+=sectionSizeOrZero(patch,sectionsToMapIn[i]);
  }
  //include their sizes so we can use ALTPLT/EXTPLT technique from ERESI/Elfsh
  //(programs built with -fno-plt have no .plt, katanaPLT then copies nothing)
  if(hasERS(targetBin,ERS_PLT))
  {
    char* tables[]={".got",".got.plt",".plt",NULL};
    for(int i=0;tables[i];i++)
    {
      amount+=sectionSizeOrZero(targetBin,tables[i]);
    }
    for(int i=0;secondaryPLTSections[i];i++)
    {
      amount+=sectionSizeOrZero(targetBin,secondaryPLTSections[i]);
    }
  }
  return amount;
}

//The address right after the executable's own mappings: the regions
//contiguous with the first one that belong to the same file or are
//anonymous (.bss). The small code model needs the patch near the
//beginning of the binary
//TODO: make sure this is scalable, that I've taken
//all possibilities into account
static addr_t findEndOfExecutable(int pid)
{
  MappedRegion* regions=NULL;
  int numRegions=getMemoryMap(pid,&regions);
  if(numRegions<1)
  {
    return 0;
  }
  int last=0;
  while(last+1<numRegions && regions[last+1].low==regions[last].high &&
        (!strcmp(regions[last+1].name,regions[0].name) ||
         !strcmp(regions[last+1].name,PMAP_ANONYMOUS_NAME)))
  {
    last++;
  }
  addr_t end=regions[last].high;
  free(regions);
  return end;
}

void readAndApplyPatch(int pid,ElfInfo* targetBin_,ElfInfo* patch)
{
  //patch application uses the link-time addresses of the target, so
  //a position-independent executable loaded elsewhere cannot be patched
  GElf_Ehdr targetEhdr;
  if(gelf_getehdr(targetBin_->e,&targetEhdr) && ET_DYN==targetEhdr.e_type)
  {
    death("the target is a position-independent executable (ET_DYN), which Katana cannot patch yet. Build it with -no-pie\n");
  }
  startPtrace(pid);
  targetBin=targetBin_;
  
  
  //we create an on-disk version of the patched binary
  //setting this up is much easier than modifying the in-memory ELF
  //structures. It does, however, allow us to write an accurate symbol table,
  //relocation info, etc. This allows applying a patch to
  //an executable that's already had a patch applied to it.
  int version=calculateVersionAfterPatch(pid,patch);
  char* dir=createKatanaDirs(pid,version);
  char patchedBinFname[256];
  snprintf(patchedBinFname,256,"%s/exe",dir);
  free(dir);
  elf_flagelf(targetBin->e,ELF_C_SET,ELF_F_LAYOUT);
  patchedBin=duplicateElf(targetBin,patchedBinFname,false,true);
  
  elf_flagelf(patchedBin->e,ELF_C_SET,ELF_F_LAYOUT);//we assume all responsibility
  //for layout. For some reason libelf seems to have issues with some of the program
  //headers such that the program can't execute if we don't do this.
  //I suspect either a bug in libelf or something wrong with my own usage, but
  //I have no idea what I might be doing wrong and don't have the patience to debug libelf
  //right now, so we'll just work around this by doing layout manually
  //see http://uw713doc.sco.com/en/man/html.3elf/elf_update.3elf.html (or some
  //other manpage on elf_update) for a description of what we now
  //have to take care of manually
  //note: this actually isn't working, I can't get the ELF
  //file written out in such a way that it executes. I need to figure
  //this out more

  //go through variables in the patch file and apply their fixups
  //todo: we're assuming for now that symbols in the binary the patch was generated
  //with and in the target binary are going to have the same values
  //this isn't necessarily going to be the case
  char cwd[PATH_MAX];
  getcwd(cwd,PATH_MAX);
  DwarfInfo* diPatch=readDWARFTypes(patch,cwd);
  Map* fdeMap=readDebugFrame(patch,false);//get mapping between fde offsets and fde structures
  if(!fdeMap)
  {
    death("Unable to read frame info, can't apply patch\n");
  }
  


  //we need to know where malloc lives in the target because
  //we may need it when dealing with the heap
  addr_t mallocAddr=locateRuntimeSymbolInTarget(targetBin,"malloc");
  if(mallocAddr)
  {
    setMallocAddress(mallocAddr);
  }
  else
  {
    death("Cannot find malloc in the target program\n");
  }
  setTargetTextStart(targetBin->textStart);

  
  for(List* cuLi=diPatch->compilationUnits;cuLi;cuLi=cuLi->next)
  {
    CompilationUnit* cu=cuLi->value;
    SubprogramInfo** subprograms=(SubprogramInfo**)dictValues(cu->subprograms);
    for(int i=0;subprograms[i];i++)
    {
      checkRoomForTrampoline(subprograms[i]);
    }
    free(subprograms);
  }

  bringTargetToSafeState(targetBin,patch,pid);

  //reserve memory in a big block so that we'll have as much as we need
  addr_t reserved=reserveFreeSpaceInTarget(memoryNeeded(patch),findEndOfExecutable(pid));
  if(reserved > 0xFFFFFFFF && patchedBin->textUsesSmallCodeModel)
  {
    //todo: if at first we don't succeed, try again
    death("Needed to put new memory pages in the lower 32 bits of the address space and was unable to accomplish this\n");
  }

  //map in the entirety of .text.new
  patchTextAddr=copyInEntireSection(patch,".text.new",NULL);

  //map in entirety of .rodata.new
  copyInEntireSection(patch,".rodata.new",NULL);

  patchDataAddr=copyInEntireSection(patch,".data.new",NULL);

  //todo: now that we're trying to copy everything into the lower 32-bits even if
  //on x86_64, this isn't really necessary, is it?
  katanaPLT();
  
  writeOutPatchedBin(false);

  logprintf(ELL_INFO_V1,ELS_PATCHAPPLY,"======Applying patches=======\n");
  for(List* cuLi=diPatch->compilationUnits;cuLi;cuLi=cuLi->next)
  {
    CompilationUnit* cu=cuLi->value;
    logprintf(ELL_INFO_V1,ELS_PATCHAPPLY,"reading patch compilation unit %s\n",cu->name);

    //first patch variables
    VarInfo** vars=(VarInfo**) dictValues(cu->tv->globalVars);
    for(int i=0;vars[i];i++)
    {
      applyVariablePatch(vars[i],fdeMap,patch);
    }
    free(vars);

    //then patch functions
    SubprogramInfo** subprograms=(SubprogramInfo**)dictValues(cu->subprograms);
    for(int i=0;subprograms[i];i++)
    {
      applyFunctionPatch(subprograms[i]);
    }
    free(subprograms);
  }


  mapDelete(fdeMap,NULL,free);
  logprintf(ELL_INFO_V1,ELS_PATCHAPPLY,"======Fixup Patch Relocations=======\n");
  fixupPatchRelocations(patch);
  logprintf(ELL_INFO_V1,ELS_PATCHAPPLY,"====================================\n");
  copyInEntireSection(patch,".rela.text.new",NULL);

  writeOutPatchedBin(false);

  logprintf(ELL_INFO_V1,ELS_PATCHAPPLY,"======Performing Patch Relocations=======\n");
    
  //now perform relocations to our functions to give them a chance
  //of working
  Elf_Scn* relTextScn=getSectionByName(patchedBin,".rela.text.new");
  int textScnIdx=elf_ndxscn(getSectionByName(patchedBin,".text.new"));
  for(int i=0;i<countRelocations(relTextScn);i++)
  {
    RelocInfo reloc=getRelocation(patchedBin,relTextScn,i);
    reloc.scnIdx=textScnIdx;
    applyRelocation(&reloc,IN_MEM);//todo: on disk as well
  }

  writeOutPatchedBin(true);
  endELF(targetBin);
  endELF(patchedBin);
  cleanupDwarfVM();
  endPtrace(isFlag(EKCF_P_STOP_TARGET));
  printf("Patch applied successfully\n");
}
