//A struct loses its last field, the others keep their run-time values
//before: 11 12
//after: 11 12 patched
#include "case.h"

struct S
{
  int a;
  int b;
#if VERSION==1
  int c;
#endif
};
struct S s={1,2};

void start(void)
{
  s.a=11;
  s.b=12;
}

void show(void)
{
  printf("%d %d%s\n",s.a,s.b,VERSION==2?" patched":"");
}
