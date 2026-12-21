//The variable that get returns grows and moves. The code of get stays
//the same, but it must return the new place
//before: 1
//after: 21
#include "case.h"

#if VERSION==1
int array[4]={1,2,3,4};
#else
int array[5]={1,2,3,4,5};
#endif

int* get(void)
{
  return array;
}

void show(void)
{
#if VERSION==2
  array[0]=21;
#endif
  printf("%d\n",get()[0]);
}
