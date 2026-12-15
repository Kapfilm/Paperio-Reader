#include "activities/games/textadv/Zork2RoomShape.h"
#include <cassert>
#include <vector>
using namespace textadv_ui::zork2shape;
struct Renderer {
  int strokes=0;
  void drawLine(int x,int y,int xx,int yy,int width,bool black) {
    assert(x>=20 && x<160 && xx>=20 && xx<160);
    assert(y>=30 && y<110 && yy>=30 && yy<110);
    assert(width==1 && black);++strokes;
  }
};
int main() {
  assert(forRoom("Комната-карусель")==Shape::Round);
  assert(forRoom("Круглая комната")==Shape::Round);
  assert(forRoom("Низкая комната")==Shape::Round);
  assert(forRoom("Комната с причудливыми углами")==Shape::Angled);
  assert(forRoom("Marble Hall")==Shape::Rectangle);
  assert(forRoom("Oddly-angled Room")==Shape::Angled);
  for(auto shape:{Shape::Rectangle,Shape::Round,Shape::Angled}) {
    Renderer renderer;draw(renderer,shape,20,30,140,80,3);
    assert(renderer.strokes==(shape==Shape::Round?96:shape==Shape::Angled?18:12));
    const auto points=outline(shape,20,30,140,80);
    for(const auto& p:points)assert(p.x>=20 && p.x<160 && p.y>=30 && p.y<110);
  }
  assert(outline(Shape::Round,0,0,0,0).empty());
}
