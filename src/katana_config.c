/*
  File: config.h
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
  Date: February 2010
  Description: Program environment, options that can be configured
*/
#include "config.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <pwd.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include "util/logging.h"
#include "util/util.h"
#include "katana_config.h"

bool flags[EKCF_COUNT];
const char* flagNames[]={"checkPtraceWrites","invalid"};
struct Config config;

void setDefaultConfig()
{
  setFlag(EKCF_CHECK_PTRACE_WRITES,true);
  config.maxWaitForPatching=100;
}

bool isFlag(E_KATANA_CONFIG_FLAGS flag)
{
  assert(flag>=0 && flag<EKCF_COUNT);
  return flags[flag];
}

void setFlag(E_KATANA_CONFIG_FLAGS flag,bool state)
{
  assert(flag>=0 && flag<EKCF_COUNT);
  flags[flag]=state;
}

void loadConfigurationFile(const char* fname)
{
  FILE* f = fopen(fname,"r");
  if(!f)
  {
    death("Unable to load configuration file %s\n",fname);
  }
  fclose(f);
  logprintf(ELL_WARN,ELS_CONFIG,"Configuration file %s ignored: reading configuration files is not implemented yet\n",fname);
}

//the home directory of the user running katana. Uses $HOME unless
//katana runs in secure-execution mode (e.g. with file capabilities
//from setcap_katana.sh), then the password database
static char* homeDirectory(void)
{
  const char* home=secure_getenv("HOME");
  if(!home || !home[0])
  {
    struct passwd* pw=getpwuid(getuid());
    home=pw?pw->pw_dir:NULL;
  }
  return (home && home[0])?strdup(home):NULL;
}

static void loadIfPresent(const char* fname)
{
  struct stat s;
  if(0==stat(fname,&s) && S_ISREG(s.st_mode))
  {
    loadConfigurationFile(fname);
  }
}

void loadDefaultConfigurationFiles(void)
{
  loadIfPresent("/etc/katana");
  char* home=homeDirectory();
  if(home)
  {
    char* path=zmalloc(strlen(home)+strlen("/.config/katana")+1);
    sprintf(path,"%s/.katana",home);
    loadIfPresent(path);
    sprintf(path,"%s/.config/katana",home);
    loadIfPresent(path);
    free(path);
    free(home);
  }
  loadIfPresent(".katana");
}

