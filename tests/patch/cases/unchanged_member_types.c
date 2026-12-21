//A struct grows, the types of its struct, union, enum, const and pointer
//members stay the same
//before: 11 12 13 14 15 16
//after: 11 12 13 14 15 16 patched
#include "case.h"

struct Inner
{
  int a;
  int b;
};
struct S
{
#if VERSION==2
  int added;
#endif
  struct Inner inner;
  union {int number; char text[4];} u;
  enum {ZERO,FOURTEEN=14} e;
  const int c;
  struct Inner* pointer;
};
struct Inner target={16,17};
struct S s={.e=ZERO,.c=15};

void start(void)
{
  s.inner.a=11;
  s.inner.b=12;
  s.u.number=13;
  s.e=FOURTEEN;
  s.pointer=&target;
}

void show(void)
{
  printf("%d %d %d %d %d %d%s\n",s.inner.a,s.inner.b,s.u.number,s.e,s.c,s.pointer->a,
         VERSION==2?" patched":"");
}
