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

static void parse(const char* text)
{
  parseConfiguration(text,strlen(text),"t");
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
  parse("");
  parse(" \n{ }\n");
  expectValues(100,true);

  //unquoted and quoted names and values, trailing comma
  parse("{maxWaitForPatching: 5, flags: {checkPtraceWrites: false}}");
  expectValues(5,false);
  parse("{\"maxWaitForPatching\": \"7\",\n \"flags\": {\"checkPtraceWrites\": \"true\",},\n}");
  expectValues(7,true);

  //unknown properties are skipped, values still apply
  parse("{future: x, other: {a: 1}, maxWaitForPatching: 9}");
  expectValues(9,true);

  if(failures)
  {
    printf("%i configuration parser checks failed\n",failures);
    return 1;
  }
  return 0;
}
