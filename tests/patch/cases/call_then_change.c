//The code after a relocated call changes, not the call itself
//before: 5
//after: 6
#include "case.h"

void g(void) {}

int f(void)
{
  g();
  return VERSION+4;
}

void show(void)
{
  printf("%d\n",f());
}
