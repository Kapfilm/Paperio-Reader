#include "../../src/activities/games/textadv/AtlasViewport.h"
#include "../../src/activities/games/textadv/ZorkMapRoutes.h"
#include <cassert>
#include <cmath>
#include <vector>

int main() {
  using namespace textadv_ui::atlasview;
  // A schematic destination can lie anywhere: the solid departure segment
  // still encodes exactly the player's compass command, not its coordinates.
  const Point room{200,200};
  for(int direction=0;direction<8;++direction){
    const auto port=directionPort(room,direction);
    const auto v=directionVector(direction);
    assert(port.x-room.x==v.x*28 && port.y-room.y==v.y*28);
    if(direction<2)assert(port.x==room.x);
    if(direction==2 || direction==3)assert(port.y==room.y);
  }
  assert(directionPort(room,8).y<room.y && directionPort(room,9).y>room.y);
  assert(ladderSegments(room,room).empty());
  for(const Point end:std::vector<Point>{{200,100},{200,300},{100,200},{300,200},{300,100},{100,300}}){
    const auto ladder=ladderSegments(room,end);assert(ladder.size()>=4);
    assert(ladder[0].a.x==room.x && ladder[0].a.y==room.y);
    assert(ladder[0].b.x==end.x && ladder[0].b.y==end.y);
    for(size_t i=1;i<ladder.size();++i){
      const auto rung=ladder[i];
      assert((end.x-room.x)*(rung.b.x-rung.a.x)+(end.y-room.y)*(rung.b.y-rung.a.y)==0);
    }
  }
  const Rect canvas{20,100,440,450};
  for (bool zoomed : {false,true}) {
    auto v=viewport(canvas,100,70,1040,790,zoomed,421,497);
    auto c=v.project(421,497),n=v.project(421,337),s=v.project(421,657),w=v.project(253,497),e=v.project(589,497);
    assert(n.y<c.y && s.y>c.y && w.x<c.x && e.x>c.x);
    if(zoomed){assert(std::abs(c.x-(canvas.x+canvas.w/2))<=1 && std::abs(c.y-(canvas.y+canvas.h/2))<=1);}
    const auto x=v.project(521,497),y=v.project(421,597);
    assert(std::abs((x.x-c.x)-(y.y-c.y))<=1); // no aspect distortion
  }
  for(int x1=-200;x1<800;x1+=80) for(int y1=-200;y1<1000;y1+=80)
    for(int x2=-200;x2<800;x2+=100) for(int y2=-200;y2<1000;y2+=100) {
      Point a{x1,y1},b{x2,y2};
      if(clipLine(canvas,a,b)){assert(canvas.contains(a.x,a.y));assert(canvas.contains(b.x,b.y));}
    }
  Point a{0,0},b{0,900};assert(!clipLine(canvas,a,b));
  a={0,300};b={900,300};assert(clipLine(canvas,a,b));assert(a.x==20 && b.x==459);
  Rect box;
  std::vector<Rect> occupied{{210,310,20,20}};
  assert(labelBox({220,320},100,40,canvas,occupied,box));
  assert(canvas.contains(box) && !box.overlaps(occupied[0]));
  occupied={canvas};assert(!labelBox({220,320},100,40,canvas,occupied,box));
  assert(!labelBox({220,320},600,40,canvas,{},box));
}
