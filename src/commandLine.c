/*
  File: commandLine.c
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
    
  Project:  Katana
  Date: November 2010
  Description: Parsing of the command line
*/

#include "config.h"
#include "katana_config.h"
#include <unistd.h>
#include "util/util.h"
#include "util/logging.h"

static void printUsage(FILE* out)
{
  fprintf(out,
          "%s\n"
          "Usage:\n"
          "  katana                  Run the Katana shell interactively\n"
          "  katana SCRIPT_FILENAME  Run a Katana shell script\n"
          "  katana [-c CONFIG] -g [-o OUTPUT_FILE] OLD_OBJECTS_DIR NEW_OBJECTS_DIR EXECUTABLE_NAME\n"
          "                          Generate a patch\n"
          "  katana [-c CONFIG] -p [-s] PATCH_FILENAME PID\n"
          "                          Apply a patch to a running process\n"
          "  katana -l [-H] PATCH_FILE\n"
          "                          List patch information (-H: call frame\n"
          "                          information from .eh_frame, not .debug_frame)\n"
          "  katana -r -o OUTPUT_FILE ELF_FILE\n"
          "                          Read an ELF file and write it back out (debugging)\n"
          "  katana -h               Print this help\n"
          "  katana -V               Print the version\n"
          "See the katana(1) man page and doc/katana.org for details.\n",
          PACKAGE_STRING);
}

void configureFromCommandLine(int argc,char** argv)
{
  int opt;
  char* configFile=NULL;
  bool stopTarget=false;
  while((opt=getopt(argc,argv,"hc:slrHgpo:V"))>0)
  {
    switch(opt)
    {
    case 'g':
      if(config.mode!=EKM_NONE)
      {
        death("only one of g,p,l,r may be specified\n");
      }
      config.mode=EKM_GEN_PATCH;
      break;
    case 'p':
      if(config.mode!=EKM_NONE)
      {
        death("only one of g,p,l,r may be specified\n");
      }
      config.mode=EKM_APPLY_PATCH;
      break;
    case 'o':
      config.outfileName=strdup(optarg);
      break;
    case 'l':
      if(config.mode!=EKM_NONE)
      {
        death("only one of g,p,l,r may be specified\n");
      }
      config.mode=EKM_INFO;
      break;
    case 's':
      stopTarget=true;
      break;
    case 'c':
      configFile=optarg;
      break;
    case 'H':
      setFlag(EKCF_EH_FRAME,true);
      break;
    case 'r':
      if(config.mode!=EKM_NONE)
      {
        death("only one of g,p,l,r may be specified\n");
      }
      //this is a debug option at the moment. It is not intended to be
      //used generally. It's functionality may change from time to
      //time. At the moment it is a new major mode of operation which
      //expects there to be one argument after the options which
      //specifies a program to read. That program is loaded and then
      //written out again.
      config.mode=EKM_TEST_PASSTHROUGH;
      break;
    case 'h':
      printUsage(stdout);
      exit(0);
    case 'V':
      fprintf(stdout,"%s\n",PACKAGE_STRING);
      exit(0);
    default:
      //getopt has already reported the unknown option or missing argument
      printUsage(stderr);
      exit(2);
    }
  }

  //-s only applies when applying a patch
  if(stopTarget)
  {
    if(EKM_APPLY_PATCH!=config.mode)
    {
      death("-s may only be used with -p\n");
    }
    setFlag(EKCF_P_STOP_TARGET,true);
  }

  //the file given with -c loads last, after the default files
  if(configFile)
  {
    loadConfigurationFile(configFile);
  }

  if(EKM_NONE==config.mode)
  {
    config.mode=EKM_SHELL;
    if(argc-optind>0)
    {
      config.inputFile=argv[optind];
    }
  }
  else if(EKM_GEN_PATCH==config.mode)
  {
    if(argc-optind<3)
    {
      death("Usage to generate patch: katana -g [-o OUT_FILE] OLD_SOURCE_TREE NEW_SOURCE_TREE EXEC");
    }
    config.oldSourceTree=argv[optind];
    config.newSourceTree=argv[optind+1];
    config.objectName=argv[optind+2];
    if(!strcmp(config.oldSourceTree,config.newSourceTree))
    {
      death("OLD_SOURCE_TREE and NEW_SOURCE_TREE must be different paths\n");
    }
  }
  else if(EKM_APPLY_PATCH==config.mode)
  {
    if(argc-optind<2)
    {
      death("Usage to apply patch: katana -p [-s] PATCH_FILE PID\nSee the man page for a description of options\n");
    }
    config.objectName=argv[optind];
    printf("patch file is %s\n",config.objectName);
    config.pid=atoi(argv[optind+1]);
    fprintf(stderr,"pid is %i\n",config.pid);
  }
  else if(EKM_INFO==config.mode)
  {
    if(argc-optind<1)
    {
      death("Usage to list patch info: katana -l [-H] PATCH_FILE\n");
    }
    config.objectName=argv[optind];
    logprintf(ELL_INFO_V3,ELS_MISC,"patch file is %s\n",config.objectName);
  }
  else if(EKM_TEST_PASSTHROUGH==config.mode)
  {
    if(argc-optind<1)
    {
      death("Usage to rewrite binary: katana -r -o OUTPUT_FILE ELF_FILE\n");
    }
    if(!config.outfileName)
    {
      death("-r needs an output file given with -o\n");
    }
    config.objectName=argv[optind];
  }
}
