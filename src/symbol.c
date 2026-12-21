/*
  File: symbol.c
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
  Description: Functions for dealing with symbols in ELF files
*/

#include "symbol.h"
#include <assert.h>
#include "util/util.h"
#include "util/logging.h"
#include "patcher/versioning.h"
#include "elfutil.h"

void getSymbol(ElfInfo* e,int symIdx,GElf_Sym* outSym)
{
  Elf_Data* symTabData=getDataByERS(e,ERS_SYMTAB);
  if(!gelf_getsym(symTabData,symIdx,outSym))
  {
    death("gelf_getsym failed trying to get symbol at index %i in ELF %s\n",symIdx,e->fname);
  }
}

addr_t getSymAddress(ElfInfo* e,int symIdx)
{
  GElf_Sym sym;
  getSymbol(e,symIdx,&sym);
  return sym.st_value;
}

//Does name, without any version after an '@', match wanted? Versions in
//wanted are only ignored if versionedOK
static bool symbolNamesMatch(const char* name,const char* wanted,bool versionedOK)
{
  if(!strcmp(name,wanted))
  {
    return true;
  }
  size_t nameLen=strcspn(name,"@");
  size_t wantedLen=versionedOK?strcspn(wanted,"@"):strlen(wanted);
  return nameLen==wantedLen && !strncmp(name,wanted,nameLen);
}

static void stripSuffix(char* str,char* suffix)
{
  if(strEndsWith(str,suffix))
  {
    str[strlen(str)-strlen(suffix)]='\0';
  }
}

//The name of a section without the symbol name that -fdata-sections and
//-ffunction-sections append to it and, if versionedOK, without the
//version of patch sections. The returned string should be freed
static char* getBaseSectionName(ElfInfo* e,int scnIdx,char* symbolName,bool versionedOK)
{
  char* scnName=strdup(getSectionNameFromIdx(e,scnIdx));
  char* suffix=formatString(".%s",symbolName);
  stripSuffix(scnName,suffix);
  free(suffix);
  if(versionedOK)
  {
    suffix=formatString(".%s",getVersionStringOfPatchSections());
    stripSuffix(scnName,suffix);
    free(suffix);
  }
  return scnName;
}

static bool startsWith(const char* str,const char* prefix)
{
  return !strncmp(str,prefix,strlen(prefix));
}

//could a symbol named symbolName move from section scnIdxRef of ref to
//section scnIdx of e?
static bool symbolSectionsMatch(ElfInfo* e,int scnIdx,ElfInfo* ref,int scnIdxRef,
                                char* symbolName,int type,int flags)
{
  //A symbol from a relocatable object may be undefined there, or common
  //and only get a section when it is linked
  if(SHN_UNDEF==scnIdx || SHN_UNDEF==scnIdxRef ||
     SHN_COMMON==scnIdx || SHN_COMMON==scnIdxRef)
  {
    return true;
  }
  if(scnIdx>=SHN_LORESERVE || scnIdxRef>=SHN_LORESERVE)
  {
    return scnIdx==scnIdxRef;//not a real section, e.g. SHN_ABS
  }
  bool versionedOK=flags & ESFF_VERSIONED_SECTIONS_OK;
  char* scnName=getBaseSectionName(e,scnIdx,symbolName,versionedOK);
  char* scnNameRef=getBaseSectionName(ref,scnIdxRef,symbolName,versionedOK);
  bool match=!strcmp(scnName,scnNameRef);
  if(!match && STT_SECTION!=type && (flags & ESFF_BSS_MATCH_DATA_OK))
  {
    match=(startsWith(scnName,".data") && startsWith(scnNameRef,".bss")) ||
      (startsWith(scnName,".bss") && startsWith(scnNameRef,".data"));
  }
  if(!match)
  {
    logprintf(ELL_INFO_V2,ELS_SYMBOL,"%s fails on section name (%s vs %s)\n",symbolName,scnNameRef,scnName);
  }
  free(scnName);
  free(scnNameRef);
  return match;
}

//find the symbol matching the given symbol. If several match, the last
//one is returned
//e is the binary we're looking in
//ref is the elf object this symbol is in right now
idx_t findSymbol(ElfInfo* e,GElf_Sym* sym,ElfInfo* ref,int flags)
{
  bool dynamic=flags & ESFF_NEW_DYNAMIC;
  Elf_Data* symTabData=getDataByERS(e,dynamic?ERS_DYNSYM:ERS_SYMTAB);
  char* symbolName=getString(ref,sym->st_name);
  int bind=ELF64_ST_BIND(sym->st_info);
  int type=ELF64_ST_TYPE(sym->st_info);
  idx_t retval=STN_UNDEF;
  //todo: this is slow, build our own hash table
  int numEntries=symTabData->d_size/sizeof(ElfXX_Sym);
  for(int i=1;i<numEntries;i++)
  {
    //gelf_getsym cannot be used, the buffer may still be being filled
    ElfXX_Sym* sym2=(ElfXX_Sym*)symTabData->d_buf+i;
    int type2=ELFXX_ST_TYPE(sym2->st_info);
    char* name2=dynamic?getDynString(e,sym2->st_name):getString(e,sym2->st_name);
    bool bothSections=STT_SECTION==type && STT_SECTION==type2;
    if(!bothSections && !symbolNamesMatch(name2,symbolName,flags & ESFF_MANGLED_OK))
    {
      continue;
    }
    //The size is not compared because the size of a variable may have
    //changed
    if(bind!=ELFXX_ST_BIND(sym2->st_info) || sym->st_other!=sym2->st_other ||
       (type!=type2 && STT_NOTYPE!=type && STT_NOTYPE!=type2))
    {
      logprintf(ELL_INFO_V2,ELS_SYMBOL,"[%i] has the name %s but fails on bind, type or other\n",i,symbolName);
      continue;
    }
    if(symbolSectionsMatch(e,sym2->st_shndx,ref,sym->st_shndx,symbolName,type,flags))
    {
      logprintf(ELL_INFO_V1,ELS_SYMBOL,"found symbol %s at index %i\n",symbolName,i);
      retval=i;
    }
  }
  return retval;
}

GElf_Sym nativeSymToGELFSym(ElfXX_Sym sym)
{
  GElf_Sym res;
  res.st_name=sym.st_name;
  res.st_value=sym.st_value;
  res.st_size=sym.st_size;
  res.st_info=ELF64_ST_INFO(ELFXX_ST_BIND(sym.st_info),
                            ELFXX_ST_TYPE(sym.st_info));
  res.st_other=sym.st_other;
  res.st_shndx=sym.st_shndx;
  return res;
}


ElfXX_Sym gelfSymToNativeSym(GElf_Sym sym)
{
  ElfXX_Sym res;
  res.st_name=sym.st_name;
  res.st_value=sym.st_value;
  res.st_size=sym.st_size;
  res.st_info=ELFXX_ST_INFO(ELF64_ST_BIND(sym.st_info),
                            ELF64_ST_TYPE(sym.st_info));
  res.st_other=sym.st_other;
  res.st_shndx=sym.st_shndx;
  return res;
}

//from an index of a symbol in the old ELF structure,
//find it's index in the new ELF structure. Return STN_UNDEF if it cannot be found
int reindexSymbol(ElfInfo* old,ElfInfo* new,int oldIdx,int flags)
{
  //todo: need a method of apropriately handling local/week symbols
  //(other than section ones, which aren't really a big deal to handle)
  //we should be able to use the FILE symbols placed above local symbols
  //to do this
  
  GElf_Sym sym;
  //todo: in the future we could match on other things beside name
  //in case name was duplicated for some reason
  getSymbol(old,oldIdx,&sym);

  //do it once first without fuzzy matching
  //because always prefer exact match
  int flagsNoFuzzy=flags & ~ESFF_FUZZY_MATCHING_OK;
  idx_t idx=findSymbol(new,&sym,old,flagsNoFuzzy);
  if(STN_UNDEF==idx && flags!=flagsNoFuzzy)
  {
    idx=findSymbol(new,&sym,old,flags);
  }
  if(STN_UNDEF==idx)
  {
    char* symbolName=getString(old,sym.st_name);
    logprintf(ELL_WARN,ELS_SYMBOL,"Symbol '%s' could not be reindexed\n",symbolName);
  }
  return idx;
}

int getSymtabIdx(ElfInfo* e,char* symbolName)
{
  //todo: this is slow, build our own hash table
  for(int i=1;i<e->symTabCount;i++)
  {
    GElf_Sym sym;
    getSymbol(e,i,&sym);
    if(!strcmp(getString(e,sym.st_name),symbolName))
    {
      return i;
    }
  }
  logprintf(ELL_INFO_V1,ELS_SYMBOL,"Symbol '%s' not defined yet. This may or may not be a problem\n",symbolName);
  return STN_UNDEF;
}

//find the index of a symbol whose st_value is addr or where
//addr>st_value && addr<st_value+st_size
//only match symbols whose type is type and are for section scnIdx
//pass SHN_UNDEF for scnIdx to accept symbols referencing any section
//todo: this is slow. Could do smth much faster with interval tress or something
idx_t findSymbolContainingAddress(ElfInfo* e,addr_t addr,byte type,idx_t scnIdx)
{
  if(!hasERS(e, ERS_SYMTAB))
  {
    //we don't have a .symtab, can't guess a function
    return STN_UNDEF;
  }
  for(int i=1;i<e->symTabCount;i++)
  {
    GElf_Sym sym;
    getSymbol(e,i,&sym);
    if(ELFXX_ST_TYPE(sym.st_info)==type &&
       (sym.st_shndx==scnIdx || SHN_UNDEF==scnIdx) &&
       (sym.st_value==addr || 
        (sym.st_value<=addr &&
         sym.st_value+sym.st_size > addr)))
    {
      return i;
    }
  }
  return STN_UNDEF;
}
