//An array that got shorter
//before: 1 2
//error: got shorter
#include "case.h"

int a[4-VERSION]={1,2};

void show(void)
{
  printf("%d %d\n",a[0],a[1]);
}
