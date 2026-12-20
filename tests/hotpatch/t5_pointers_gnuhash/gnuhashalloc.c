/*
  File: gnuhashalloc.c
  Project: Katana
  License: GPLv2 or later, as in src/patcher/linkmap.c
  Description: a malloc for the t5_pointers_gnuhash hot-patch test.
  It is linked with --hash-style=gnu, so it has DT_GNU_HASH and no
  DT_HASH, as most libraries on current distributions. The program
  binds to this malloc, and Katana must use it too when it allocates
  memory in the target. Blocks carry a tag so the program can tell
  whether a block came from this allocator.
*/
#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern void* __libc_malloc(size_t size);
extern void* __libc_calloc(size_t n,size_t size);
extern void* __libc_realloc(void* ptr,size_t size);
extern void __libc_free(void* ptr);

#define TAG 0x4b4154414e41484bULL //"KHANATAK"
#define HEADER 16 //keeps the alignment malloc guarantees

static void* tagBlock(void* block)
{
  if(!block)
  {
    return NULL;
  }
  *(uint64_t*)block=TAG;
  return (char*)block+HEADER;
}

int gnuhashallocOwns(void* ptr)
{
  return ptr && TAG==*(uint64_t*)((char*)ptr-HEADER);
}

void* malloc(size_t size)
{
  return tagBlock(__libc_malloc(size+HEADER));
}

void* calloc(size_t n,size_t size)
{
  if(size && n>(SIZE_MAX-HEADER)/size)
  {
    return NULL;
  }
  return tagBlock(__libc_calloc(1,n*size+HEADER));
}

void free(void* ptr)
{
  if(!ptr)
  {
    return;
  }
  //blocks from other allocation functions (memalign...) are untagged
  if(gnuhashallocOwns(ptr))
  {
    *(uint64_t*)((char*)ptr-HEADER)=0;
    __libc_free((char*)ptr-HEADER);
  }
  else
  {
    __libc_free(ptr);
  }
}

void* realloc(void* ptr,size_t size)
{
  if(!ptr)
  {
    return malloc(size);
  }
  if(!gnuhashallocOwns(ptr))
  {
    return __libc_realloc(ptr,size);
  }
  return tagBlock(__libc_realloc((char*)ptr-HEADER,size+HEADER));
}
