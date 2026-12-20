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

//parser state for the relaxed JSON configuration format
typedef struct
{
  const char* text;
  size_t len;
  size_t pos;
  int line;
  const char* fname;
  char* err;
  size_t errLen;
  bool failed;
} ConfigParser;

#define CONFIG_MAX_FILE_SIZE (64*1024)
#define CONFIG_MAX_TOKEN 256
#define CONFIG_MAX_WAIT_SECONDS 86400

static bool configError(ConfigParser* p,const char* msg)
{
  if(!p->failed)
  {
    snprintf(p->err,p->errLen,"%s:%i: %s",p->fname,p->line,msg);
    p->failed=true;
  }
  return false;
}

static void skipSpace(ConfigParser* p)
{
  while(p->pos<p->len)
  {
    char c=p->text[p->pos];
    if('\n'==c)
    {
      p->line++;
    }
    else if(!(' '==c || '\t'==c || '\r'==c))
    {
      return;
    }
    p->pos++;
  }
}

static bool isBareChar(char c)
{
  return c && !strchr("{}[]:,\" \t\r\n",c);
}

//reads a quoted or unquoted string into buf
static bool readToken(ConfigParser* p,char* buf)
{
  size_t n=0;
  skipSpace(p);
  if(p->pos>=p->len)
  {
    return configError(p,"unexpected end of file");
  }
  if('"'==p->text[p->pos])
  {
    p->pos++;
    while(p->pos<p->len && '"'!=p->text[p->pos])
    {
      char c=p->text[p->pos++];
      if('\n'==c)
      {
        return configError(p,"unterminated string");
      }
      if('\\'==c && p->pos<p->len)
      {
        c=p->text[p->pos++];
      }
      if(n+1>=CONFIG_MAX_TOKEN)
      {
        return configError(p,"string too long");
      }
      buf[n++]=c;
    }
    if(p->pos>=p->len)
    {
      return configError(p,"unterminated string");
    }
    p->pos++;
  }
  else
  {
    while(p->pos<p->len && isBareChar(p->text[p->pos]))
    {
      if(n+1>=CONFIG_MAX_TOKEN)
      {
        return configError(p,"value too long");
      }
      buf[n++]=p->text[p->pos++];
    }
    if(0==n)
    {
      return configError(p,"expected a name or a value");
    }
  }
  buf[n]='\0';
  return true;
}

static bool expectChar(ConfigParser* p,char c)
{
  skipSpace(p);
  if(p->pos<p->len && c==p->text[p->pos])
  {
    p->pos++;
    return true;
  }
  char msg[32];
  snprintf(msg,sizeof(msg),"expected '%c'",c);
  return configError(p,msg);
}

static bool parseBool(ConfigParser* p,const char* key,bool* out)
{
  char buf[CONFIG_MAX_TOKEN];
  if(!readToken(p,buf))
  {
    return false;
  }
  if(!strcmp(buf,"true"))
  {
    *out=true;
  }
  else if(!strcmp(buf,"false"))
  {
    *out=false;
  }
  else
  {
    char msg[CONFIG_MAX_TOKEN+64];
    snprintf(msg,sizeof(msg),"%s must be true or false",key);
    return configError(p,msg);
  }
  return true;
}

static bool parseObject(ConfigParser* p,int depth);

//skips the value of a property this version does not know
static bool skipValue(ConfigParser* p,int depth)
{
  skipSpace(p);
  if(p->pos<p->len && '{'==p->text[p->pos])
  {
    return parseObject(p,depth+1);
  }
  char buf[CONFIG_MAX_TOKEN];
  return readToken(p,buf);
}

static bool parseProperty(ConfigParser* p,int depth,const char* key)
{
  if(1==depth && !strcmp(key,"maxWaitForPatching"))
  {
    char buf[CONFIG_MAX_TOKEN];
    if(!readToken(p,buf))
    {
      return false;
    }
    char* end;
    long val=strtol(buf,&end,10);
    if(!buf[0] || *end || val<1 || val>CONFIG_MAX_WAIT_SECONDS)
    {
      return configError(p,"maxWaitForPatching must be an integer from 1 to 86400");
    }
    config.maxWaitForPatching=(int)val;
    return true;
  }
  if(1==depth && !strcmp(key,"flags"))
  {
    skipSpace(p);
    if(p->pos>=p->len || '{'!=p->text[p->pos])
    {
      return configError(p,"flags must be an object");
    }
    return parseObject(p,depth+1);
  }
  if(2==depth && !strcmp(key,"checkPtraceWrites"))
  {
    bool val;
    if(!parseBool(p,key,&val))
    {
      return false;
    }
    setFlag(EKCF_CHECK_PTRACE_WRITES,val);
    return true;
  }
  logprintf(ELL_WARN,ELS_CONFIG,"%s:%i: unknown configuration property %s ignored\n",p->fname,p->line,key);
  return skipValue(p,depth);
}

//depth 1 is the top-level object, depth 2 an object inside it
static bool parseObject(ConfigParser* p,int depth)
{
  if(depth>2)
  {
    return configError(p,"objects nested too deeply");
  }
  if(!expectChar(p,'{'))
  {
    return false;
  }
  skipSpace(p);
  while(p->pos<p->len && '}'!=p->text[p->pos])
  {
    char key[CONFIG_MAX_TOKEN];
    if(!readToken(p,key) || !expectChar(p,':') || !parseProperty(p,depth,key))
    {
      return false;
    }
    skipSpace(p);
    if(p->pos<p->len && ','==p->text[p->pos])
    {
      p->pos++;
      skipSpace(p);
    }
    else if(p->pos<p->len && '}'!=p->text[p->pos])
    {
      return configError(p,"expected ',' or '}'");
    }
  }
  return expectChar(p,'}');
}

bool parseConfiguration(const char* text,size_t len,const char* fname,char* err,size_t errLen)
{
  ConfigParser p={text,len,0,1,fname,err,errLen,false};
  //a file that fails to parse changes nothing
  int oldWait=config.maxWaitForPatching;
  bool oldFlags[EKCF_COUNT];
  memcpy(oldFlags,flags,sizeof(flags));
  if(memchr(text,'\0',len))
  {
    configError(&p,"file contains a NUL byte");
  }
  else
  {
    skipSpace(&p);
    if(p.pos<p.len && parseObject(&p,1))
    {
      skipSpace(&p);
      if(p.pos<p.len)
      {
        configError(&p,"unexpected text after the closing '}'");
      }
    }
  }
  if(p.failed)
  {
    config.maxWaitForPatching=oldWait;
    memcpy(flags,oldFlags,sizeof(flags));
    return false;
  }
  return true;
}

void loadConfigurationFile(const char* fname)
{
  FILE* f=fopen(fname,"r");
  if(!f)
  {
    death("Unable to load configuration file %s\n",fname);
  }
  char* text=zmalloc(CONFIG_MAX_FILE_SIZE+1);
  size_t len=fread(text,1,CONFIG_MAX_FILE_SIZE+1,f);
  bool readError=ferror(f);
  fclose(f);
  if(readError)
  {
    death("Unable to read configuration file %s\n",fname);
  }
  if(len>CONFIG_MAX_FILE_SIZE)
  {
    death("Configuration file %s is larger than %i bytes\n",fname,CONFIG_MAX_FILE_SIZE);
  }
  char err[CONFIG_MAX_TOKEN+128];
  if(!parseConfiguration(text,len,fname,err,sizeof(err)))
  {
    death("%s\n",err);
  }
  free(text);
  logprintf(ELL_INFO_V2,ELS_CONFIG,"Loaded configuration file %s\n",fname);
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

