/*
  File: katana.c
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
  Date: December, 2010
  Description:
*/
#include <signal.h>
#include "patchwrite/patchwrite.h"
#include "patcher/patchapply.h"
#include "patcher/versioning.h"
#include "util/logging.h"
#include "info/fdedump.h"
#include "info/dwinfo_dump.h"
#include "info/unsafe_funcs_dump.h"
#include "util/path.h"
#include "katana_config.h"
#include "rewriter/rewrite.h"
#include "shell/shell.h"
#include "fderead.h"

void configureFromCommandLine(int argc,char** argv);

static void sigsegReceived(int signum)
{
  death("katana segfaulting. . .\n");
}

static ElfInfo* openObject(char* fname)
{
  ElfInfo* e=openELFFile(fname);
  if(!e)
  {
    death("Cannot open %s\n",fname);
  }
  return e;
}

static void generatePatch(void)
{
  char* oldBinPath=joinPaths(config.oldSourceTree,config.objectName);
  char* newBinPath=joinPaths(config.newSourceTree,config.objectName);
  if(!config.outfileName)
  {
    config.outfileName=formatString("%s.po",oldBinPath);
  }
  ElfInfo* patch=createPatch(config.oldSourceTree,config.newSourceTree,oldBinPath,newBinPath,NULL,config.outfileName);
  endELF(patch);
  free(oldBinPath);
  free(newBinPath);
}

static void applyPatch(void)
{
  ElfInfo* target=getElfRepresentingProc(config.pid);
  if(!target)
  {
    death("Cannot open the executable of process %i\n",config.pid);
  }
  ElfInfo* patch=openObject(config.objectName);
  patch->isPO=true;
  readAndApplyPatch(config.pid,target,patch);
  endELF(patch);
}

static void printInfo(void)
{
  ElfInfo* e=openObject(config.objectName);
  Map* fdeMap=readDebugFrame(e,isFlag(EKCF_EH_FRAME));
  if(!fdeMap && e->isPO)
  {
    death("Unable to read frame info, can't print info\n");
  }
  if(!fdeMap && !isFlag(EKCF_EH_FRAME))
  {
    //most binaries have .eh_frame but no .debug_frame
    printf("No .debug_frame section, listing .eh_frame instead\n");
    fdeMap=readDebugFrame(e,true);
  }
  if(!fdeMap)
  {
    printf("No call frame information\n");
    fdeMap=integerMapCreate(1);
  }
  printf("*********Type and Function Info****************\n");
  printPatchDwarfInfo(e,fdeMap);

  //while katana is primarily for dealing with patches, it also has
  //some functionality for displaying general-purpose information
  //about DWARF and ELF information.
  if(e->isPO)
  {
    printf("\n*********Safety Info****************\n");
    printPatchUnsafeFuncsInfo(e);
    printf("\n*********Type Transformation Rules****************\n");
  }
  else
  {
    printf("\n*********Call Frame Information****************\n");
  }
  printCallFrameInfo(stdout,&e->callFrameInfo,e);
}

int main(int argc,char** argv)
{
  loggingDefaults();
  setDefaultConfig();
  loadDefaultConfigurationFiles();
  signal(SIGSEGV,&sigsegReceived);
  if(EV_NONE==elf_version(EV_CURRENT))
  {
    death("Failed to init ELF library\n");
  }
  configureFromCommandLine(argc,argv);
  switch(config.mode)
  {
  case EKM_SHELL:
    return doShell(config.inputFile);
  case EKM_GEN_PATCH:
    generatePatch();
    break;
  case EKM_APPLY_PATCH:
    applyPatch();
    break;
  case EKM_INFO:
    printInfo();
    break;
  case EKM_TEST_PASSTHROUGH:
    rewrite(openObject(config.objectName),config.outfileName);
    break;
  default:
    death("unhandled katana mode\n");
  }
  return 0;
}
