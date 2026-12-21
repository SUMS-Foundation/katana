//An array grows. Its old elements keep their run-time values and the
//new one gets its initializer
//before: 11 2 3 44
//after: 11 2 3 44 5
#include "case.h"

#if VERSION==1
int array[4]={1,2,3,4};
#else
int array[5]={1,2,3,4,5};
#endif

void start(void)
{
  array[0]=11;
  array[3]=44;
}

void show(void)
{
  for(int i=0;i<sizeof(array)/sizeof(int);i++)
  {
    printf(i?" %d":"%d",array[i]);
  }
  printf("\n");
}
