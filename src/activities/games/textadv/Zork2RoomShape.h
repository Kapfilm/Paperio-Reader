#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace textadv_ui::zork2shape {
enum class Shape { Rectangle, Round, Angled };
// Names are the translated room titles, never an unvisited exit table.
inline Shape forRoom(const std::string& name) {
  if (name.find("Комната-карусель") != std::string::npos ||
      name.find("Круглая комната") != std::string::npos ||
      name.find("Низкая комната") != std::string::npos ||
      name.find("Carousel Room") != std::string::npos ||
      name.find("Circular Room") != std::string::npos || name.find("Low Room") != std::string::npos)
    return Shape::Round;
  if (name.find("причудливыми углами") != std::string::npos ||
      name.find("Oddly-angled Room") != std::string::npos) return Shape::Angled;
  return Shape::Rectangle;
}
struct Point { int x, y; };
// Round rooms use a smooth ellipse in the card footprint. This is a map symbol,
// not a claim about the room's dimensions; names retain a readable central area.
inline std::vector<Point> outline(Shape shape,int x,int y,int w,int h) {
  std::vector<Point> points;
  if(w<2 || h<2)return points;
  if(shape==Shape::Round) {
    const double cx=x+(w-1)/2.0,cy=y+(h-1)/2.0;
    for(int i=0;i<32;++i) {
      const double angle=i*6.283185307179586/32;
      points.push_back({int(std::lround(cx+(w-1)/2.0*std::cos(angle))),
                        int(std::lround(cy+(h-1)/2.0*std::sin(angle)))});
    }
  } else if(shape==Shape::Angled) {
    // Deliberately unequal corners express the room description, without
    // encoding the diamond puzzle or revealing any undiscovered connection.
    points={{x+w/6,y},{x+w*3/4,y},{x+w-1,y+h/3},{x+w*7/8,y+h-1},
            {x+w/4,y+h-1},{x,y+h*2/3}};
  } else points={{x,y},{x+w-1,y},{x+w-1,y+h-1},{x,y+h-1}};
  return points;
}
template<class Renderer>
void draw(Renderer& renderer,Shape shape,int x,int y,int w,int h,int thickness) {
  // Draw one-pixel inset contours: thick diagonal strokes can otherwise extend
  // outside the card bounds on display backends with square line caps.
  for(int inset=0;inset<thickness;++inset) {
    const auto contour=outline(shape,x+inset,y+inset,w-2*inset,h-2*inset);
    for(size_t i=0;i<contour.size();++i) {
      const auto& a=contour[i];const auto& b=contour[(i+1)%contour.size()];
      renderer.drawLine(a.x,a.y,b.x,b.y,1,true);
    }
  }
}
}
