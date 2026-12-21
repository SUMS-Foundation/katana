/*
  File: elfparse.c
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
  Date: January 10
  Description: Read information from an ELF file
*/

#include "elfparse.h"
#include <stdio.h>
#include <fcntl.h>
#include <stdlib.h>
#include <assert.h>
#include <unistd.h>
#include "util/logging.h"
#include "fderead.h"
#include "symbol.h"
#include "../config.h"

//The sections Katana looks for by name. Object files and patches may add
//a suffix to some of the names, such as .text.new
static const struct
{
  char* name;
  bool allowSuffix;
  E_RECOGNIZED_SECTION ers;
} recognizedSections[]=
{
  {".text",true,ERS_TEXT},
  {".data",true,ERS_DATA},
  {".rodata",true,ERS_RODATA},
  {".rela.text",true,ERS_RELA_TEXT},
  {".symtab",false,ERS_SYMTAB},
  {".strtab",false,ERS_STRTAB},
  {".dynsym",false,ERS_DYNSYM},
  {".dynstr",false,ERS_DYNSTR},
  {".dynamic",false,ERS_DYNAMIC},
  {".got",false,ERS_GOT},
  {".got.plt",false,ERS_GOTPLT},
  {".plt",false,ERS_PLT},
  {".rel.plt",false,ERS_RELX_PLT},
  {".rela.plt",false,ERS_RELX_PLT},
  {".debug_info",false,ERS_DEBUG_INFO},
  {".unsafe_functions",false,ERS_UNSAFE_FUNCTIONS},
};

//returns ERS_INVALID if the name is not in the table
static E_RECOGNIZED_SECTION recognizeSection(const char* name)
{
  for(int i=0;i<sizeof(recognizedSections)/sizeof(recognizedSections[0]);i++)
  {
    const char* known=recognizedSections[i].name;
    if(recognizedSections[i].allowSuffix?!strncmp(known,name,strlen(known)):!strcmp(known,name))
    {
      return recognizedSections[i].ers;
    }
  }
  return ERS_INVALID;
}

static void findELFSections(ElfInfo* e)
{
  elf_getshdrstrndx(e->e,&e->sectionHdrStrTblIdx);
  for(Elf_Scn* scn=elf_nextscn(e->e,NULL);scn;scn=elf_nextscn(e->e,scn))
  {
    GElf_Shdr shdr;
    getShdr(scn,&shdr);
    char* name=elf_strptr(e->e,e->sectionHdrStrTblIdx,shdr.sh_name);
    E_RECOGNIZED_SECTION ers=recognizeSection(name);
    if(ERS_INVALID==ers)
    {
      continue;
    }
    e->sectionIndices[ers]=elf_ndxscn(scn);
    switch(ers)
    {
    case ERS_SYMTAB:
      e->symTabCount=shdr.sh_size/gelf_fsize(e->e,ELF_T_SYM,1,EV_CURRENT);
      e->strTblIdx=shdr.sh_link;
      break;
    case ERS_TEXT:
      e->textStart=shdr.sh_addr;
      if(!strcmp(".text.new",name))
      {
        e->isPO=true;//only patch objects have it
      }
      break;
    default:
      break;
    }
  }
  //code built only for the large code model has .ltext, .ldata and
  //.lrodata instead
  //todo: support those sections
  e->textUsesSmallCodeModel=hasERS(e,ERS_TEXT) || hasERS(e,ERS_DATA) || hasERS(e,ERS_RODATA);
}

//the ELF file is always opened read-only. If you want to write a copy
//to disk, call writeOutElf. 
ElfInfo* openELFFile(char* fname)
{
  ElfInfo* e=zmalloc(sizeof(ElfInfo));
  e->fname=strdup(fname);
  e->fd=open(fname,O_RDONLY);
  if(e->fd < 0)
  {
    logprintf(ELL_WARN,ELS_MISC,"Failed to open elf file %s (open returned invalid fd)\n",fname);
    free(e->fname);
    free(e);
    return NULL;
  }
  e->e=elf_begin(e->fd,ELF_C_READ,NULL);
  if(!e->e)
  {
    logprintf(ELL_WARN,ELS_MISC,"Failed to open file %s as an ELF file %s\n",fname,elf_errmsg(-1));
    close(e->fd);
    free(e->fname);
    free(e);
    return NULL;
  }
  size_t nbytes;
  char* identBytes=elf_getident(e->e,&nbytes);
  switch(identBytes[EI_CLASS])
  {
  case ELFCLASS32:
    #ifdef KATANA_X86_64_ARCH
    logprintf(ELL_WARN,ELS_MISC,"This is a 64-bit version of katana but you are trying to work with a 32-bit ELF file. No testing or attempt to ensure correctness has been made for this case. You will probably do better compiling a 32-bit version of katana. If this feature is important to you, please send email to"PACKAGE_BUGREPORT"\n");
    #endif
    break;
  case ELFCLASS64:
#ifdef KATANA_X86_ARCH
    logprintf(ELL_WARN,ELS_MISC,"This is a 32-bit version of katana but you are trying to work with a 64-bit ELF file. No testing or attempt to ensure correctness has been made for this case. You will probably do better compiling a 32-bit version of katana. If this feature is important to you, please send email to"PACKAGE_BUGREPORT"\n");
#endif
    break;
  default:
    logprintf(ELL_WARN,ELS_MISC,"Unrecognized ELF class, results may not be what you want");
  }
  findELFSections(e);
  return e;
}

void endELF(ElfInfo* e)
{
  logprintf(ELL_INFO_V2,ELS_CLEANUP,"ending elf %s\n",e->fname);
  if(e->dataAllocatedByKatana)
  {
    //since we wrote this elf file we malloc'd all the
    //data sections, and therefore libelf won't free them,
    //so we have to do it ourselves
    for(Elf_Scn* scn=elf_nextscn (e->e,NULL);scn;scn=elf_nextscn(e->e,scn))
    {
      Elf_Data* data=elf_getdata(scn,NULL);
      if(data && data->d_buf)
      {
        free(data->d_buf);
      }
    }
  }
  if(e->dwarfInfo)
  {
    freeDwarfInfo(e->dwarfInfo);
  }
  //todo: this is not correct and leaks, need to a proper destroy function
  for(int i=0;i<e->callFrameInfo.numFDEs;i++)
  {
    free(e->callFrameInfo.fdes[i].instructions);
  }
  free(e->callFrameInfo.fdes);
  elf_end(e->e);
  free(e->fname);
  free(e);
}


//have to pass the name that the elf file will originally get written
//out to, because of the way elf_begin is set up
ElfInfo* duplicateElf(ElfInfo* e,char* outfname,bool flushToDisk,bool keepLayout)
{
  int outfd = open(outfname, O_WRONLY|O_CREAT|O_TRUNC,S_IRWXU|S_IRWXG|S_IROTH|S_IXOTH);
  if (outfd < 0)
  {
    logprintf(ELL_WARN,ELS_ELFWRITE,"cannot open output file '%s' for writing\n", outfname);
    perror("Error code is: ");
    return NULL;
  }
  //code inspired by ecp in elfutils tests
  Elf *outelf = elf_begin(outfd, ELF_C_WRITE, NULL);

  gelf_newehdr (outelf, gelf_getclass(e->e));
  GElf_Ehdr ehdr;
  if(!gelf_getehdr(e->e,&ehdr))
  {
    fprintf(stdout,"Failed to get ehdr from elf file we're duplicating: %s\n",elf_errmsg (-1));
    death(NULL);
  }
  gelf_update_ehdr(outelf,&ehdr);
  if(ehdr.e_phnum > 0)
  {
    int cnt;
    gelf_newphdr(outelf,ehdr.e_phnum);
    for (cnt = 0; cnt < ehdr.e_phnum; ++cnt)
    {
      GElf_Phdr phdr_mem;
      if(!gelf_getphdr(e->e,cnt,&phdr_mem))
      {
        fprintf(stdout,"Failed to get phdr from elf file we're duplicating: %s\n",elf_errmsg (-1));
        death(NULL);
      }
      gelf_update_phdr(outelf,cnt,&phdr_mem);
    }
  }
  Elf_Scn* scn=NULL;
  while ((scn = elf_nextscn(e->e,scn)))
  {
    Elf_Scn *newscn = elf_newscn (outelf);
    GElf_Shdr shdr;
    getShdr(scn,&shdr);
    gelf_update_shdr(newscn,&shdr);
    Elf_Data* newdata=elf_newdata(newscn);
    Elf_Data* data=elf_getdata (scn,NULL);
    assert(data);
    newdata->d_off=data->d_off;
    newdata->d_size=data->d_size;
    newdata->d_align=data->d_align;
    newdata->d_version=data->d_version;
    newdata->d_type=data->d_type;
    if(SHT_NOBITS!=shdr.sh_type && data->d_size)
    {
      newdata->d_buf=zmalloc(newdata->d_size);
      memcpy(newdata->d_buf,data->d_buf,data->d_size);
    }
  }


  elf_flagelf(outelf, ELF_C_SET, ELF_F_DIRTY);
  if(keepLayout)
  {
    elf_flagelf(outelf,ELF_C_SET,ELF_F_LAYOUT);
  }

  if (elf_update(outelf, flushToDisk?ELF_C_WRITE:ELF_C_NULL) <0)
  {
    fprintf(stdout,"Failed to write out elf file: %s\n",elf_errmsg (-1));
    return NULL;
  }
  ElfInfo* newE=zmalloc(sizeof(ElfInfo));
  newE->dataAllocatedByKatana=true;
  newE->fd=outfd;
  newE->fname=strdup(outfname);
  newE->e=outelf;
  findELFSections(newE);
  return newE;
}

//return true on success
bool writeOutElf(ElfInfo* e,char* outfname,bool keepLayout)
{
  ElfInfo* newE=duplicateElf(e,outfname,true,keepLayout);
  if(newE)
  {
    elf_end(newE->e);
    free(newE);
    return true;
  }
  return false;
}
