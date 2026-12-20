#include <iostream>
#include <string>
#include <vector>

namespace shapes
{
  struct Shape
  {
    virtual ~Shape() {}
    int id=1;
  };
  class Circle : public Shape
  {
  public:
    std::string name="circle";
    std::vector<int> radii{1,2};
    int getId() const { return id; }
  };
}

const shapes::Circle* lastCircle;

int main()
{
  shapes::Circle c;
  lastCircle=&c;
  std::cout<<c.name<<" "<<c.getId()<<std::endl;
  return 0;
}
