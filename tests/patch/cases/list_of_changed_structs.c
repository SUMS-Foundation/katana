//A pointer to a struct that points to its own type
//before: 1 2 3 
//after: 1 2 3 patched
#include "case.h"

struct Node
{
#if VERSION==2
  int added;
#endif
  int value;
  const struct Node* next;
};
struct Node third={.value=3};
struct Node second={.value=2};
struct Node first={.value=1};
const struct Node* list;

void start(void)
{
  second.next=&third;
  first.next=&second;
  list=&first;
}

void show(void)
{
  for(const struct Node* node=list;node;node=node->next)
  {
    printf("%d ",node->value);
  }
  printf("%s\n",VERSION==2?"patched":"");
}
