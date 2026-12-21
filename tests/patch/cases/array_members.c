//A struct grows. One of its array members stays the same, one gets longer
//before: 1 2 3
//after: 1 2 3 0
#include "case.h"

struct S
{
#if VERSION==2
  int added;
#endif
  int same[2];
  int longer[1+(VERSION==2)];
};
struct S s;

void start(void)
{
  s.same[0]=1;
  s.same[1]=2;
  s.longer[0]=3;
}

void show(void)
{
  printf("%d %d",s.same[0],s.same[1]);
  for(int i=0;i<VERSION;i++)
  {
    printf(" %d",s.longer[i]);
  }
  printf("\n");
}
