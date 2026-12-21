//f calls abs from the C library, then an abs the new version defines.
//The code of f stays the same
//before: 5
//after: 55
//cflags: -fno-builtin
#include "case.h"

int abs(int i);
#if VERSION==2
int abs(int i)
{
  return i==-5?55:i;
}
#endif

int f(void)
{
  return abs(-5);
}

void show(void)
{
  printf("%d\n",f());
}
