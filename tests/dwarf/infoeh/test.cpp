#include <cstdio>
#include <stdexcept>

static int thrower(int x)
{
  if(x)
  {
    throw std::runtime_error("thrown");
  }
  return 0;
}

int main(int argc,char** argv)
{
  try
  {
    thrower(argc);
  }
  catch(std::exception& e)
  {
    printf("caught %s\n",e.what());
  }
  return 0;
}
