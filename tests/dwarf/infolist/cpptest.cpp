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
  enum Color {RED};
  union Size;
  extern Size* lastSize;
  union Size {int area; double radius;};
}
//another type of the same name
enum Color {BLUE};

shapes::Color shapeColor;
Color color;
shapes::Size size;

const shapes::Circle* lastCircle;

int main()
{
  shapes::Circle c;
  lastCircle=&c;
  shapeColor=shapes::RED;
  color=BLUE;
  size.area=1;
  std::cout<<c.name<<" "<<c.getId()<<std::endl;
  return 0;
}
