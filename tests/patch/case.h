//The program around each test case. patch_test.py compiles every case
//with VERSION 1 for the running program and 2 for the patched one
#include <stdio.h>
#include <unistd.h>

void start(void) __attribute__((weak));
void show(void);

int main(void)
{
  if(start)
  {
    start();
  }
  while(1)
  {
    show();
    fflush(stdout);
    usleep(20000);
  }
}
