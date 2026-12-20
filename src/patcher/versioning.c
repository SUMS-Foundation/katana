/*
  File: versioning.c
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
  Description: Deal with patch versioning
*/
#include "versioning.h"
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <pwd.h>
#include <unistd.h>
#include "util/logging.h"

//create dir (mode 0700) if needed and die unless it is a directory,
//not a symlink, owned by us and closed to other users. The parent
//directory /tmp is shared, so another user could create our
//directory first
static void makePrivateDir(const char* dir)
{
  if(0!=mkdir(dir,S_IRWXU) && EEXIST!=errno)
  {
    death("cannot create directory %s: %s\n",dir,strerror(errno));
  }
  struct stat s;
  if(0!=lstat(dir,&s))
  {
    death("cannot stat directory %s: %s\n",dir,strerror(errno));
  }
  if(!S_ISDIR(s.st_mode) || s.st_uid!=getuid() || (s.st_mode & (S_IRWXG|S_IRWXO)))
  {
    death("%s must be a directory owned by the user running katana with no access for other users\n",dir);
  }
}

#define KATANA_TMP_DIR_SIZE (sizeof("/tmp/katana-")+LOGIN_NAME_MAX)

//writes /tmp/katana-USER into buf, with USER from the password
//database (or the numeric uid) rather than the environment
static void getKatanaTmpDir(char* buf,size_t len)
{
  struct passwd* pw=getpwuid(getuid());
  if(pw && pw->pw_name && pw->pw_name[0] && !strchr(pw->pw_name,'/'))
  {
    snprintf(buf,len,"/tmp/katana-%s",pw->pw_name);
  }
  else
  {
    snprintf(buf,len,"/tmp/katana-%u",(unsigned)getuid());
  }
}

//writes /tmp/katana-USER/patched/PID into buf
static void getPatchedProcDir(char* buf,size_t len,int pid)
{
  char katanaDir[KATANA_TMP_DIR_SIZE];
  getKatanaTmpDir(katanaDir,sizeof(katanaDir));
  snprintf(buf,len,"%s/patched/%i",katanaDir,pid);
}

ElfInfo* getElfRepresentingProc(int pid)
{
  ElfInfo* result=NULL;
  struct stat s;
  char previousPatchesDir[PATH_MAX];
  getPatchedProcDir(previousPatchesDir,sizeof(previousPatchesDir),pid);
  //todo: enable this when actually supporting multiple versions
  //of patches
  if(0==stat(previousPatchesDir,&s) && false)
  {
    //this directory exists, there are previous patches
    struct dirent** dirEntries;
    int numEntries=scandir(previousPatchesDir,&dirEntries,NULL,versionsort);
    //we only care about the newest version, i.e the highest version number
    char* vname=strdup(dirEntries[numEntries-1]->d_name);
    free(dirEntries);
    char buf[256];
    snprintf(buf,256,"%s/%s/exe",previousPatchesDir,vname);
    result=openELFFile(buf);
  }
  else
  {
    char execPath[128];
    snprintf(execPath,128,"/proc/%i/exe",pid);
    struct stat s;
    if(0!=stat(execPath,&s))
    {
      logprintf(ELL_ERR,ELS_VERSION,"%s does not exist or permission is denied. Is this a GNU/Linux system or other unix system with a Plan-9 style /proc filesystem? If it is, then the process may have exited",execPath);
    }
    result=openELFFile(execPath);
  }
  //todo: handle the case where the written elf file
  //is corrupted. Try to detect that
  findELFSections(result);
  return result;
}

char* createKatanaDirs(int pid,int version)
{
  char katanaDir[KATANA_TMP_DIR_SIZE];
  getKatanaTmpDir(katanaDir,sizeof(katanaDir));
  makePrivateDir(katanaDir);
  char dir[PATH_MAX];
  snprintf(dir,sizeof(dir),"%s/patched",katanaDir);
  makePrivateDir(dir);
  getPatchedProcDir(dir,sizeof(dir),pid);
  makePrivateDir(dir);
  size_t len=strlen(dir);
  snprintf(dir+len,sizeof(dir)-len,"/%i",version);
  makePrivateDir(dir);
  return strdup(dir);
}

int calculateVersionAfterPatch(int pid,ElfInfo* patch)
{
  //todo: versioning (hardcoded patching to version 1 here)
  return 1;
}

char* getVersionStringOfPatchSections()
{
  //todo: figure out an actual versioning system
  return "new";
}
