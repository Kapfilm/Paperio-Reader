#pragma once
#include "AtlasViewport.h"
#include <utility>

namespace textadv_ui::atlasview {
// A map's room centres are schematic (the maze is not Euclidean). Only these
// departure ports, not the connector between rooms, encode a compass command.
inline Point directionVector(int direction) {
  static constexpr Point vectors[]={{0,-1},{0,1},{-1,0},{1,0},{1,-1},{-1,-1},{1,1},{-1,1},{0,-1},{0,1}};
  return direction>=0 && direction<10?vectors[direction]:Point{0,0};
}
inline Point directionPort(Point room,int direction,int length=28) {
  const auto v=directionVector(direction);
  return {room.x+v.x*length,room.y+v.y*length};
}
struct RouteSegment { Point a,b; };
inline std::vector<RouteSegment> ladderSegments(Point a,Point b) {
  std::vector<RouteSegment> segments;
  const double length=std::hypot(double(b.x-a.x),double(b.y-a.y));
  if(length<1)return segments;
  const double dx=(b.x-a.x)/length,dy=(b.y-a.y)/length;
  const auto offset=[&](Point p,double sign){return Point{int(std::lround(p.x-dy*5*sign)),int(std::lround(p.y+dx*5*sign))};};
  segments.push_back({a,b}); // One bold spine, rather than two parallel rails.
  const int steps=std::clamp(int(length/8),1,512);
  for(int i=0;i<=steps;++i){
    const double distance=length*i/steps;
    const Point p{int(std::lround(a.x+dx*distance)),int(std::lround(a.y+dy*distance))};
    segments.push_back({offset(p,-1),offset(p,1)});
  }
  return segments;
}
}
