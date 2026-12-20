/*
  File: configtest.c
  Project: Katana
  License: GPLv2 or later, as in src/katana_config.c
  Description: unit tests for the configuration file parser
*/
#include <stdio.h>
#include <string.h>
#include "katana_config.h"

static int failures=0;

static void expectParse(const char* text,bool ok,const char* errPart)
{
  char err[512]="";
  bool result=parseConfiguration(text,strlen(text),"t",err,sizeof(err));
  if(result!=ok || (errPart && !strstr(err,errPart)))
  {
    printf("FAIL: \"%s\" returned %i, error \"%s\"\n",text,result,err);
    failures++;
  }
}

static void expectValues(int wait,bool check)
{
  if(config.maxWaitForPatching!=wait || isFlag(EKCF_CHECK_PTRACE_WRITES)!=check)
  {
    printf("FAIL: expected wait %i check %i, got wait %i check %i\n",
           wait,check,config.maxWaitForPatching,isFlag(EKCF_CHECK_PTRACE_WRITES));
    failures++;
  }
}

int main()
{
  setDefaultConfig();
  expectValues(100,true);

  //empty files and empty objects change nothing
  expectParse("",true,NULL);
  expectParse(" \n{ }\n",true,NULL);
  expectValues(100,true);

  //unquoted and quoted names and values, trailing comma
  expectParse("{maxWaitForPatching: 5, flags: {checkPtraceWrites: false}}",true,NULL);
  expectValues(5,false);
  expectParse("{\"maxWaitForPatching\": \"7\",\n \"flags\": {\"checkPtraceWrites\": \"true\",},\n}",true,NULL);
  expectValues(7,true);

  //unknown properties are skipped, values still apply
  expectParse("{future: x, other: {a: 1}, maxWaitForPatching: 9}",true,NULL);
  expectValues(9,true);

  //errors name the line
  expectParse("{\n\n maxWaitForPatching: 0\n}",false,"t:3: maxWaitForPatching");
  expectParse("{maxWaitForPatching: 86401}",false,"from 1 to 86400");
  expectParse("{maxWaitForPatching: 5x}",false,"must be an integer");
  expectParse("{maxWaitForPatching: -3}",false,"must be an integer");
  expectParse("{flags: {checkPtraceWrites: yes}}",false,"true or false");
  expectParse("{flags: true}",false,"flags must be an object");
  expectParse("{flags: {a: {b: 1}}}",false,"nested too deeply");
  expectParse("{maxWaitForPatching: 5",false,"expected '}'");
  expectValues(9,true);
  expectParse("{flags: {checkPtraceWrites: false}, maxWaitForPatching: 0}",false,"from 1");
  expectValues(9,true);
  expectParse("{maxWaitForPatching 5}",false,"expected ':'");
  expectParse("{a: 1 b: 2}",false,"expected ',' or '}'");
  expectParse("{a: \"open\n}",false,"unterminated string");
  expectParse("{} {}",false,"after the closing");
  expectParse("maxWaitForPatching: 5",false,"expected '{'");
  expectParse("{,}",false,"expected a name or a value");
  char err[512];
  if(parseConfiguration("{a: 1}\0",7,"t",err,sizeof(err)) || !strstr(err,"NUL byte"))
  {
    printf("FAIL: NUL byte accepted\n");
    failures++;
  }
  expectValues(9,true);//a file that fails to parse changes nothing

  if(failures)
  {
    printf("%i configuration parser checks failed\n",failures);
    return 1;
  }
  return 0;
}
