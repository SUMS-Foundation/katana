/*
  File: elfwriter.c
  Author: James Oakley
  Copyright (C): 2011 Dartmouth College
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
  Date: January 2011
  Description: routines for building an elf file for a patch-> Not thread safe
*/

#include "elfwriter.h"
#include <assert.h>
#include <fcntl.h>
#include <util/logging.h>
#include "constants.h"
#include "elfutil.h"


//global because libdwarf gives us no way of passing data into
//dwarfWriteSectionCallback. This means we cannot be concurrently
//generating two patch objects
static ElfInfo* patch=NULL;

//returns the offset into the section that the data was added at
addr_t addDataToScn(Elf_Data* dataDest, const void* data,int size)
{
  dataDest->d_buf=realloc(dataDest->d_buf,dataDest->d_size+size);
  MALLOC_CHECK(dataDest->d_buf);
  memcpy((byte*)dataDest->d_buf+dataDest->d_size,data,size);
  dataDest->d_size=dataDest->d_size+size;
  elf_flagdata(dataDest,ELF_C_SET,ELF_F_DIRTY);
  return dataDest->d_size-size;
}

//wipes out the existing information in dataDest and replaces it with data
void replaceScnData(Elf_Data* dataDest,void* data,int size)
{
  dataDest->d_buf=malloc(size);
  MALLOC_CHECK(dataDest->d_buf);
  memcpy((byte*)dataDest->d_buf,data,size);
  dataDest->d_size=size;
  elf_flagdata(dataDest,ELF_C_SET,ELF_F_DIRTY);
}

//like replaceScnData except only modifies size amount of data
//starting at offset. If offset+size is longer than the current length
//of the data, extends it as necessary
void modifyScnData(Elf_Data* dataDest,word_t offset,void* data,int size)
{
  if(offset+size > dataDest->d_size)
  {
    dataDest->d_buf=realloc(dataDest->d_buf,offset+size);
    MALLOC_CHECK(dataDest->d_buf);
    //zero out the data we just added that we won't fill
    if(offset > dataDest->d_size)
    {
      memset(dataDest->d_buf+dataDest->d_size,0,offset-dataDest->d_size);
    }
    dataDest->d_size=offset+size;
  }
  memcpy((byte*)dataDest->d_buf+offset,data,size);
  elf_flagdata(dataDest,ELF_C_SET,ELF_F_DIRTY);
}

//adds an entry to the string table, return its offset
int addStrtabEntry(ElfInfo* e, const char* str)
{
  Elf_Data* strtab_data=getDataByERS(e,ERS_STRTAB);
  return addDataToScn(strtab_data,str,strlen(str)+1);
}

//adds an entry to the section header string table, return its offset
int addShdrStrtabEntry(ElfInfo* e,char* str)
{
  Elf_Scn* scn=elf_getscn(e->e,e->sectionHdrStrTblIdx);
  assert(scn);
  return addDataToScn(elf_getdata(scn,NULL),str,strlen(str)+1);
}

//return index of entry in symbol table
int addSymtabEntry(ElfInfo* e,ElfXX_Sym* sym)
{
  addr_t offset=addDataToScn(getDataByERS(e,ERS_SYMTAB),sym,sizeof(ElfXX_Sym));
  int idx=offset/sizeof(ElfXX_Sym);
  e->symTabCount=idx+1;
  return idx;
}

//adds a symbol for the given section, returns its index
static int addSectionSymbol(ElfInfo* e,Elf_Scn* scn)
{
  ElfXX_Sym sym;
  memset(&sym,0,sizeof(ElfXX_Sym));
  sym.st_name=elfxx_getshdr(scn)->sh_name;
  sym.st_info=ELFXX_ST_INFO(STB_LOCAL,STT_SECTION);
  sym.st_shndx=elf_ndxscn(scn);
  return addSymtabEntry(e,&sym);
}

//The sections every patch object starts with, in file order. The string
//table comes first because adding any section needs it
static const struct
{
  E_RECOGNIZED_SECTION ers;
  char* name;
  word_t type;
  word_t flags;
  word_t align;
  word_t entsize;
  Elf_Type dataType;
} patchSections[]=
{
  {ERS_STRTAB,".strtab",SHT_STRTAB,0,1,0,ELF_T_BYTE},
  //initializers for new variables and new fields, and full entries for
  //the variables to transform
  {ERS_DATA,".data.new",SHT_PROGBITS,SHF_WRITE,1,0,ELF_T_BYTE},
  {ERS_SYMTAB,".symtab",SHT_SYMTAB,0,sizeof(word_t),sizeof(ElfXX_Sym),ELF_T_SYM},
  //symbol indices of the functions that must not have activation frames
  //during patching
  {ERS_UNSAFE_FUNCTIONS,".unsafe_functions",SHT_KATANA_UNSAFE_FUNCTIONS,0,sizeof(idx_t),0,ELF_T_BYTE},
  //never executed from here, so it needs no alignment
  {ERS_TEXT,".text.new",SHT_PROGBITS,SHF_EXECINSTR,1,0,ELF_T_BYTE},
  //strings and constants. Many of them may not be new, .rodata has too
  //little structure to tell
  {ERS_RODATA,".rodata.new",SHT_PROGBITS,0,1,0,ELF_T_BYTE},
  {ERS_RELA_TEXT,".rela.text.new",SHT_RELA,0,sizeof(word_t),sizeof(ElfXX_Rela),ELF_T_RELA},
};
#define NUM_PATCH_SECTIONS (sizeof(patchSections)/sizeof(patchSections[0]))

static void createSections(ElfInfo* e)
{
  e->dataAllocatedByKatana=true;
  for(int i=0;i<NUM_PATCH_SECTIONS;i++)
  {
    Elf_Scn* scn=elf_newscn(e->e);
    Elf_Data* data=elf_newdata(scn);
    data->d_align=patchSections[i].align;
    data->d_type=patchSections[i].dataType;
    data->d_version=EV_CURRENT;
    e->sectionIndices[patchSections[i].ers]=elf_ndxscn(scn);
    if(ERS_STRTAB==patchSections[i].ers)
    {
      addStrtabEntry(e,"");//offset 0 means no name
    }
    ElfXX_Shdr* shdr=elfxx_getshdr(scn);
    shdr->sh_name=addStrtabEntry(e,patchSections[i].name);
    shdr->sh_type=patchSections[i].type;
    shdr->sh_flags=patchSections[i].flags;
    shdr->sh_addralign=patchSections[i].align;
    shdr->sh_entsize=patchSections[i].entsize;
  }
  int symtabIdx=e->sectionIndices[ERS_SYMTAB];
  elfxx_getshdr(getSectionByERS(e,ERS_SYMTAB))->sh_link=e->sectionIndices[ERS_STRTAB];
  elfxx_getshdr(getSectionByERS(e,ERS_UNSAFE_FUNCTIONS))->sh_link=symtabIdx;
  ElfXX_Shdr* relaShdr=elfxx_getshdr(getSectionByERS(e,ERS_RELA_TEXT));
  relaShdr->sh_link=symtabIdx;
  relaShdr->sh_info=e->sectionIndices[ERS_TEXT];

  ElfXX_Sym undefinedSym;//the first symbol is all zeros
  memset(&undefinedSym,0,sizeof(ElfXX_Sym));
  addSymtabEntry(e,&undefinedSym);
  for(int i=0;i<NUM_PATCH_SECTIONS;i++)
  {
    addSectionSymbol(e,getSectionByERS(e,patchSections[i].ers));
  }
}

//Must be called before any other routines for each patch object to
//create. Filename is just used for identification purposes it is not
//enforced to correspond to file. If file is NULL, however, a new file
//will be created at filename
ElfInfo* startPatchElf(FILE* file,char* filename)
{
  if(!file)
  {
    file=fopen(filename,"w");
  }
  patch=zmalloc(sizeof(ElfInfo));
  patch->isPO=true;
  patch->fname=strdup(filename);
  int outfd = fileno(file);

  patch->e = elf_begin (outfd, ELF_C_WRITE, NULL);
  //todo: get rid of the need for permissive. Need it right now
  //because libdwarf creates some sections with wrong entsizes.
  elf_flagelf(patch->e,ELF_C_SET,ELF_F_PERMISSIVE);
  ElfXX_Ehdr* ehdr=elfxx_newehdr(patch->e);
  if(!ehdr)
  {
    death("Unable to create new ehdr\n");
  }
  ehdr->e_ident[EI_MAG0]=ELFMAG0;
  ehdr->e_ident[EI_MAG1]=ELFMAG1;
  ehdr->e_ident[EI_MAG2]=ELFMAG2;
  ehdr->e_ident[EI_MAG3]=ELFMAG3;
  ehdr->e_ident[EI_CLASS]=ELFCLASSXX;
  ehdr->e_ident[EI_DATA]=ELFDATA2LSB;
  ehdr->e_ident[EI_VERSION]=EV_CURRENT;
  ehdr->e_ident[EI_OSABI]=ELFOSABI_LINUX;//todo: support systems other than Linux
#ifdef KATANA_X86_ARCH
  ehdr->e_machine=EM_386;
#elif defined(KATANA_X86_64_ARCH)
  ehdr->e_machine=EM_X86_64;
#else
#error Unknown architecture
#endif
  
  ehdr->e_type=ET_NONE;//not relocatable, or executable, or shared object, or core, etc
  ehdr->e_version=EV_CURRENT;

  createSections(patch);
  ehdr->e_shstrndx=patch->sectionIndices[ERS_STRTAB];
  //todo: perhaps the two string tables should be separate. ELF
  //normally does this, but using only the one has worked ok for me so
  //far. I should look into it.
  patch->strTblIdx=patch->sectionHdrStrTblIdx=ehdr->e_shstrndx;
  return patch;
}

static void finalizeDataSize(ElfInfo* e,Elf_Scn* scn,Elf_Data* data)
{
  ElfXX_Shdr* shdr=elfxx_getshdr(scn);
  shdr->sh_size=data->d_size;
  elf_flagshdr(scn,ELF_C_SET,ELF_F_DIRTY);
  if(shdr->sh_type!=SHT_NOBITS)
  {
    elf_flagdata(data,ELF_C_SET,ELF_F_DIRTY);
  }
  logprintf(ELL_INFO_V3,ELS_ELFWRITE,"finalizing data size to 0x%x for section with name %s(%i)\n",shdr->sh_size,getScnHdrString(e,shdr->sh_name),shdr->sh_name);
}

static void dieFromOverlap(ElfInfo* e,char* where,ElfXX_Shdr* first,ElfXX_Shdr* second)
{
  death("Sections '%s' and '%s' in ELF file %s overlap %s, presumably from the first section expanding to 0x%zx bytes. Moving sections to make room is not yet implemented\n",
        getScnHdrString(e,first->sh_name),getScnHdrString(e,second->sh_name),
        e->fname,where,(size_t)first->sh_size);
}

//dies if a section that grew now overlaps the next one, in memory or in
//the file. Note that this test is not foolproof, we're assuming that two
//overlapping sections are listed one after the other
static void checkForOverlaps(ElfInfo* e)
{
  ElfXX_Shdr* lastInMemory=NULL;
  ElfXX_Shdr* lastInFile=NULL;
  for(Elf_Scn* scn=elf_nextscn(e->e,NULL);scn;scn=elf_nextscn(e->e,scn))
  {
    ElfXX_Shdr* shdr=elfxx_getshdr(scn);
    bool hasFileData=SHT_NOBITS!=shdr->sh_type;
    //.tbss is only a template for thread-local storage, it takes no
    //space in the address space of the program
    bool isTbss=(shdr->sh_flags & SHF_TLS) && !hasFileData;
    if((shdr->sh_flags & SHF_ALLOC) && !isTbss)
    {
      if(lastInMemory && lastInMemory->sh_addr<=shdr->sh_addr &&
         lastInMemory->sh_addr+lastInMemory->sh_size > shdr->sh_addr)
      {
        dieFromOverlap(e,"in memory",lastInMemory,shdr);
      }
      lastInMemory=shdr;
    }
    //libelf chooses the file offsets of patch objects
    if(hasFileData && !e->isPO)
    {
      if(lastInFile && lastInFile->sh_offset<=shdr->sh_offset &&
         lastInFile->sh_offset+lastInFile->sh_size > shdr->sh_offset)
      {
        dieFromOverlap(e,"in the file",lastInFile,shdr);
      }
      lastInFile=shdr;
    }
  }
}

//prepare a modified elf object for writing
void finalizeModifiedElf(ElfInfo* e)
{
  for(Elf_Scn* scn=elf_nextscn(e->e,NULL);scn;scn=elf_nextscn(e->e,scn))
  {
    finalizeDataSize(e,scn,elf_getdata(scn,NULL));
  }
  //todo: do a second pass and make all the layouts come out right.
  checkForOverlaps(e);
}

int reindexSectionForPatch(ElfInfo* e,int scnIdx,ElfInfo* patch)
{
  char* scnName=getSectionNameFromIdx(e,scnIdx);
  if(!strcmp(".rodata",scnName))
  {
    return patch->sectionIndices[ERS_RODATA];
  }
  Elf_Scn* patchScn=getSectionByName(patch,scnName);
  if(!patchScn)
  {
    //create an empty section with that name, only so that a symbol can
    //refer to it and get reindexed to the section in the original
    //binary when the patch is applied
    GElf_Shdr shdr;
    getShdr(elf_getscn(e->e,scnIdx),&shdr);
    patchScn=elf_newscn(patch->e);
    elf_newdata(patchScn);//libelf cannot write a section without data
    ElfXX_Shdr* patchShdr=elfxx_getshdr(patchScn);
    patchShdr->sh_type=shdr.sh_type;
    patchShdr->sh_link=shdr.sh_link;
    patchShdr->sh_info=shdr.sh_info;
    patchShdr->sh_addralign=shdr.sh_addralign;
    patchShdr->sh_name=addStrtabEntry(patch,scnName);
    addSectionSymbol(patch,patchScn);
  }
  return elf_ndxscn(patchScn);
}

//returns the index of the symbol for the given section
static int findSectionSymbol(ElfInfo* e,Elf_Scn* scn)
{
  ElfXX_Sym* syms=getDataByERS(e,ERS_SYMTAB)->d_buf;
  int scnIdx=elf_ndxscn(scn);
  for(int i=0;i<e->symTabCount;i++)
  {
    if(STT_SECTION==ELFXX_ST_TYPE(syms[i].st_info) && scnIdx==syms[i].st_shndx)
    {
      return i;
    }
  }
  death("Section %i of the patch has no symbol\n",scnIdx);
  return STN_UNDEF;
}

int dwarfWriteSectionCallback(const char* name,int size,Dwarf_Unsigned type,
                              Dwarf_Unsigned flags,Dwarf_Unsigned link,
                              Dwarf_Unsigned info,Dwarf_Unsigned* sectNameIdx,
                              void* user_data, int* error)
{
  *error=0;
  //libdwarf asks for the same section more than once
  Elf_Scn* scn=getSectionByName(patch,name);
  if(scn)
  {
    *sectNameIdx=findSectionSymbol(patch,scn);
    return elf_ndxscn(scn);
  }

  scn=elf_newscn(patch->e);
  ElfXX_Shdr* shdr=elfxx_getshdr(scn);
  shdr->sh_name=addStrtabEntry(patch,name);
  shdr->sh_type=type;
  shdr->sh_flags=flags;
  shdr->sh_size=size;
  shdr->sh_entsize=1; //todo: find some way to actually set this intelligently
  shdr->sh_link=(0==link && SHT_REL==type)?patch->sectionIndices[ERS_SYMTAB]:link;
  shdr->sh_info=info;
  if(!strcmp(".debug_info",name))
  {
    patch->sectionIndices[ERS_DEBUG_INFO]=elf_ndxscn(scn);
  }
  //todo: the symbol has no value, because we don't yet know where the
  //section will end up
  *sectNameIdx=addSectionSymbol(patch,scn);
  return elf_ndxscn(scn);
}
