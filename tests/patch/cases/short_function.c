//The jump to the new f would overwrite the start of h
//cflags: -falign-functions=1 -fcf-protection=none
//before: 5 7
//error: Cannot patch function f
#include "case.h"

#if VERSION==1
__attribute__((naked)) int f(void) { __asm__("mov $5,%eax; ret"); }
#else
__attribute__((naked)) int f(void) { __asm__("mov $6,%eax; ret"); }
#endif
__attribute__((naked)) int h(void) { __asm__("mov $7,%eax; ret"); }

void show(void)
{
  printf("%d %d\n",f(),h());
}
