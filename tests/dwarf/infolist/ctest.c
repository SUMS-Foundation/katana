#include <stdio.h>

struct point
{
  int x;
  const char* label;
};

const struct point origin={0,"origin"};

int main(void)
{
  printf("%s %i\n",origin.label,origin.x);
  return 0;
}
