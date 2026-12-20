/*
  File: peektest.c
  Project: Katana
  License: GPLv2 or later, as in src/patcher/target.c
  Description: unit tests for reading target memory with ptrace,
  including ranges that end at the end of a mapping
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include "patcher/target.h"

static int failures=0;
static byte* page;
static long pageSize;

static void check(const char* what,bool ok)
{
  if(!ok)
  {
    printf("FAIL: %s\n",what);
    failures++;
  }
}

//read len bytes ending endOffset bytes before the end of the mapped page
static void checkRead(int len,int endOffset)
{
  byte buf[64];
  memset(buf,0,sizeof(buf));
  byte* start=page+pageSize-endOffset-len;
  char what[96];
  snprintf(what,sizeof(what),"read %i bytes ending %i bytes before the hole",len,endOffset);
  bool ok=memcpyFromTargetNoDeath(buf,(long)start,len);
  check(what,ok && 0==memcmp(buf,start,len));
}

int main()
{
  pageSize=sysconf(_SC_PAGESIZE);
  //a mapped page followed by an unmapped one, filled with a pattern
  page=mmap(NULL,2*pageSize,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
  if(MAP_FAILED==page)
  {
    perror("mmap");
    return 1;
  }
  munmap(page+pageSize,pageSize);
  for(long i=0;i<pageSize;i++)
  {
    page[i]=(byte)(i*7+3);
  }
  //the child shares the layout through fork; we read its copy
  pid_t child=fork();
  if(0==child)
  {
    for(;;)
    {
      pause();
    }
  }
  startPtrace(child);
  int lens[]={1,3,4,7,8,9,13,16,17,33};
  for(int i=0;i<sizeof(lens)/sizeof(lens[0]);i++)
  {
    checkRead(lens[i],0);//ends at the end of the mapping
    checkRead(lens[i],1);//ends one byte before it
    checkRead(lens[i],5);//not word-aligned
  }
  byte buf[16];
  check("read crossing into the hole fails",
        !memcpyFromTargetNoDeath(buf,(long)(page+pageSize-4),8));
  kill(child,SIGKILL);
  waitpid(child,NULL,0);
  if(failures)
  {
    printf("%i peek tests failed\n",failures);
    return 1;
  }
  printf("all peek tests passed\n");
  return 0;
}
