#pragma once
#include "Zork2RoomShape.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace textadv_ui::zork2routes {
struct Point { int x=0,y=0; };
inline bool operator==(Point a,Point b){return a.x==b.x && a.y==b.y;}
inline bool operator!=(Point a,Point b){return !(a==b);}
struct Room {
  uint16_t id=0;
  int x=0,y=0,w=0,h=0;
  zork2shape::Shape shape=zork2shape::Shape::Rectangle;
};
struct Port { Point border,lead; int direction=-1; };
struct Route { Port departure,arrival; bool arrivalKnown=false,staircase=false; };
struct Segment { Point a,b; };
inline Point directionVector(int direction) {
  static constexpr Point vectors[]={{0,-1},{0,1},{-1,0},{1,0},{1,-1},{-1,-1},
    {1,1},{-1,1},{0,-1},{0,1},{1,0},{-1,0}};
  return direction>=0 && direction<12?vectors[direction]:Point{};
}
inline int opposite(int direction) {
  static constexpr int directions[]={1,0,3,2,7,6,5,4,9,8,11,10};
  return direction>=0 && direction<12?directions[direction]:-1;
}
inline bool vertical(int direction){return direction==8 || direction==9;}
inline std::vector<Point> outline(const Room& room) {
  const auto contour=zork2shape::outline(room.shape,room.x,room.y,room.w,room.h);
  std::vector<Point> result;result.reserve(contour.size());
  for(const auto& p:contour)result.push_back({p.x,p.y});
  return result;
}
namespace detail {
inline double cross(double ax,double ay,double bx,double by){return ax*by-ay*bx;}
inline Port rayPort(const Room& room,Point vector,int direction,int leadLength) {
  Point center{room.x+room.w/2,room.y+room.h/2};
  // Vertical travel is not a north/south command, and in/out is not east/west.
  // Separate their ray origins while keeping every port on the real outline.
  if(direction==8 || direction==9)center.x+=room.w/5;
  if(direction==10 || direction==11)center.y+=room.h/5;
  if((vector.x==0 && vector.y==0) || room.w<2 || room.h<2)return {center,center,-1};
  const auto polygon=outline(room);
  double nearest=std::numeric_limits<double>::infinity();
  for(size_t i=0;i<polygon.size();++i){
    const auto a=polygon[i],b=polygon[(i+1)%polygon.size()];
    const double ex=b.x-a.x,ey=b.y-a.y;
    const double divisor=cross(vector.x,vector.y,ex,ey);
    if(std::abs(divisor)<1e-9)continue;
    const double t=cross(a.x-center.x,a.y-center.y,ex,ey)/divisor;
    const double u=cross(a.x-center.x,a.y-center.y,vector.x,vector.y)/divisor;
    if(t>=0 && u>=-1e-9 && u<=1+1e-9)nearest=std::min(nearest,t);
  }
  if(!std::isfinite(nearest))return {center,center,-1};
  // One scalar step preserves exact N/S/E/W and 45-degree diagonal bearings
  // even when the irregular outline intersects between two screen pixels.
  const bool compass=direction>=0;
  const double step=compass?std::lround(nearest):nearest;
  const Point border{int(std::lround(center.x+vector.x*step)),int(std::lround(center.y+vector.y*step))};
  const double scale=compass?std::max(0,leadLength):std::max(0,leadLength)/std::hypot(double(vector.x),double(vector.y));
  return {border,{border.x+int(std::lround(vector.x*scale)),border.y+int(std::lround(vector.y*scale))},direction};
}
struct DPoint { double x,y; };
inline std::vector<DPoint> expandedOutline(const Room& room,int clearance) {
  const auto polygon=outline(room);
  std::vector<DPoint> expanded;expanded.reserve(polygon.size());
  const double margin=std::max(0,clearance);
  for(size_t i=0;i<polygon.size();++i){
    const auto before=polygon[(i+polygon.size()-1)%polygon.size()];
    const auto here=polygon[i],after=polygon[(i+1)%polygon.size()];
    const double px=here.x-before.x,py=here.y-before.y;
    const double nx=after.x-here.x,ny=after.y-here.y;
    const double previousLength=std::hypot(px,py),nextLength=std::hypot(nx,ny);
    if(margin==0){expanded.push_back({double(here.x),double(here.y)});continue;}
    // All room contours use positive winding: the outward normal is the
    // right-hand normal. Intersect neighbouring offset edge lines, retaining
    // double precision so the safety margin cannot shrink through rounding.
    const DPoint previousNormal=previousLength>0?DPoint{py/previousLength,-px/previousLength}:DPoint{0,0};
    const DPoint nextNormal=nextLength>0?DPoint{ny/nextLength,-nx/nextLength}:previousNormal;
    const DPoint a{here.x+previousNormal.x*margin,here.y+previousNormal.y*margin};
    const DPoint b{here.x+nextNormal.x*margin,here.y+nextNormal.y*margin};
    const double divisor=cross(px,py,nx,ny);
    if(std::abs(divisor)<1e-9)expanded.push_back(b);
    else {
      const double t=cross(b.x-a.x,b.y-a.y,nx,ny)/divisor;
      expanded.push_back({a.x+t*px,a.y+t*py});
    }
  }
  return expanded;
}
// Convex clipping tests the OPEN interior. For connector routing this is the
// expanded safety contour, so touching a real room frame is still rejected.
template<class Vertex>
inline bool crossesInterior(Point a,Point b,const std::vector<Vertex>& polygon) {
  if(polygon.size()<3)return false;
  double lo=0,hi=1;
  for(size_t i=0;i<polygon.size();++i){
    const auto p=polygon[i],q=polygon[(i+1)%polygon.size()];
    const double ex=q.x-p.x,ey=q.y-p.y;
    if(ex==0 && ey==0)continue;
    const double c=cross(ex,ey,a.x-p.x,a.y-p.y);
    const double delta=cross(ex,ey,b.x-a.x,b.y-a.y);
    if(std::abs(delta)<1e-9){if(c<=1e-7)return false;continue;}
    const double t=(1e-7-c)/delta;
    if(delta>0)lo=std::max(lo,t);else hi=std::min(hi,t);
    if(hi<=lo+1e-8)return false;
  }
  return hi>lo+1e-8 && hi>0 && lo<1;
}
}
inline Port port(const Room& room,int direction,int leadLength=12) {
  return detail::rayPort(room,directionVector(direction),direction,leadLength);
}
inline Route route(const Room& from,const Room& to,int departureDirection,int arrivalDirection=-1,int leadLength=12) {
  Route result;result.departure=port(from,departureDirection,leadLength);
  result.arrivalKnown=arrivalDirection>=0 && arrivalDirection<12;
  if(result.arrivalKnown)result.arrival=port(to,arrivalDirection,leadLength);
  else {
    const Point center{to.x+to.w/2,to.y+to.h/2};
    Point vector{result.departure.lead.x-center.x,result.departure.lead.y-center.y};
    if(vector==Point{})vector={-1,0};
    result.arrival=detail::rayPort(to,vector,-1,leadLength);
  }
  result.staircase=vertical(departureDirection) || (result.arrivalKnown && vertical(arrivalDirection));
  return result;
}
inline bool crossesInterior(Point a,Point b,const Room& room){return detail::crossesInterior(a,b,outline(room));}
inline bool crossesInterior(Point a,Point b,const Room& room,int clearance) {
  return detail::crossesInterior(a,b,detail::expandedOutline(room,clearance));
}
inline std::vector<Point> connector(const Route& route,const std::vector<Room>& rooms,int clearance=6,
                                    const std::vector<Segment>& occupied={}) {
  const auto a=route.departure.lead,b=route.arrival.lead;
  std::vector<std::vector<detail::DPoint>> polygons;polygons.reserve(rooms.size());
  std::vector<int> xs{a.x,b.x,(a.x+b.x)/2},ys{a.y,b.y,(a.y+b.y)/2};
  xs.reserve(rooms.size()*2+3);ys.reserve(rooms.size()*2+3);
  for(const auto& room:rooms){
    polygons.push_back(detail::expandedOutline(room,clearance));
    if(polygons.back().empty())continue;
    double left=polygons.back()[0].x,right=left,top=polygons.back()[0].y,bottom=top;
    for(const auto& p:polygons.back()){
      left=std::min(left,p.x);right=std::max(right,p.x);
      top=std::min(top,p.y);bottom=std::max(bottom,p.y);
    }
    xs.push_back(int(std::floor(left)));xs.push_back(int(std::ceil(right)));
    ys.push_back(int(std::floor(top)));ys.push_back(int(std::ceil(bottom)));
  }
  // Independent links must not inherit a shared corridor simply because it
  // was shortest for both. Offer lanes on either side of existing strokes.
  constexpr int laneGap=12;
  for(const auto& segment:occupied){
    if(segment.a.x==segment.b.x){
      xs.push_back(segment.a.x-laneGap);xs.push_back(segment.a.x+laneGap);
      ys.push_back(std::min(segment.a.y,segment.b.y)-laneGap);
      ys.push_back(std::max(segment.a.y,segment.b.y)+laneGap);
    }
    if(segment.a.y==segment.b.y){
      ys.push_back(segment.a.y-laneGap);ys.push_back(segment.a.y+laneGap);
      xs.push_back(std::min(segment.a.x,segment.b.x)-laneGap);
      xs.push_back(std::max(segment.a.x,segment.b.x)+laneGap);
    }
  }
  std::sort(xs.begin(),xs.end());xs.erase(std::unique(xs.begin(),xs.end()),xs.end());
  std::sort(ys.begin(),ys.end());ys.erase(std::unique(ys.begin(),ys.end()),ys.end());
  std::vector<Point> best;double bestLength=std::numeric_limits<double>::infinity();
  const auto consider=[&](std::vector<Point> points){
    points.erase(std::unique(points.begin(),points.end()),points.end());
    double length=0;
    for(size_t i=1;i<points.size();++i){
      for(const auto& polygon:polygons)if(detail::crossesInterior(points[i-1],points[i],polygon))return;
      const Point p=points[i-1],q=points[i];
      const double ux=q.x-p.x,uy=q.y-p.y;
      const double ulen=std::hypot(ux,uy);
      length+=ulen;
      if(length>=bestLength)return; // All subsequent costs are nonnegative.
      for(const auto& used:occupied){
        if(ulen<1 || used.a==used.b)continue;
        const double vx=used.b.x-used.a.x,vy=used.b.y-used.a.y;
        // Most connector sections are orthogonal. Their exact geometry needs
        // neither floating-point square roots nor projections on the MCU.
        if((p.x==q.x || p.y==q.y) &&
           (used.a.x==used.b.x || used.a.y==used.b.y)){
          const bool horizontal=p.y==q.y;
          const bool otherHorizontal=used.a.y==used.b.y;
          if(horizontal==otherHorizontal){
            const int distance=horizontal?std::abs(p.y-used.a.y):std::abs(p.x-used.a.x);
            if(distance<laneGap){
              const int lo=horizontal?std::min(p.x,q.x):std::min(p.y,q.y);
              const int hi=horizontal?std::max(p.x,q.x):std::max(p.y,q.y);
              const int otherLo=horizontal?std::min(used.a.x,used.b.x):std::min(used.a.y,used.b.y);
              const int otherHi=horizontal?std::max(used.a.x,used.b.x):std::max(used.a.y,used.b.y);
              const int overlap=std::min(hi,otherHi)-std::max(lo,otherLo);
              if(overlap>0)length+=double(overlap)*200*(laneGap-distance)/laneGap;
            }
          }else{
            const Point h1=horizontal?p:used.a,h2=horizontal?q:used.b;
            const Point v1=horizontal?used.a:p,v2=horizontal?used.b:q;
            const bool onHorizontal=v1.x>=std::min(h1.x,h2.x) && v1.x<=std::max(h1.x,h2.x);
            const bool onVertical=h1.y>=std::min(v1.y,v2.y) && h1.y<=std::max(v1.y,v2.y);
            const bool insideHorizontal=v1.x>std::min(h1.x,h2.x) && v1.x<std::max(h1.x,h2.x);
            const bool insideVertical=h1.y>std::min(v1.y,v2.y) && h1.y<std::max(v1.y,v2.y);
            // A stroke meeting the middle of another is still a false
            // junction, even when the intersection is one stroke's endpoint.
            if(onHorizontal && onVertical && (insideHorizontal || insideVertical))length+=80;
          }
          if(length>=bestLength)return;
          continue;
        }
        const double divisor=detail::cross(ux,uy,vx,vy);
        if(std::abs(divisor)<1e-6){
          const double distance=std::abs(detail::cross(ux,uy,used.a.x-p.x,used.a.y-p.y))/ulen;
          if(distance>=laneGap)continue;
          const double t1=((used.a.x-p.x)*ux+(used.a.y-p.y)*uy)/ulen;
          const double t2=((used.b.x-p.x)*ux+(used.b.y-p.y)*uy)/ulen;
          const double overlap=std::min(ulen,std::max(t1,t2))-std::max(0.0,std::min(t1,t2));
          if(overlap>0)length+=overlap*200*(laneGap-distance)/laneGap;
        }else{
          const double t=detail::cross(used.a.x-p.x,used.a.y-p.y,vx,vy)/divisor;
          const double u=detail::cross(used.a.x-p.x,used.a.y-p.y,ux,uy)/divisor;
          // Include T-junctions; only a shared endpoint of both sections is
          // allowed without a crossing cost (e.g. an authoritative port).
          const bool insideT=t>1e-6 && t<1-1e-6;
          const bool insideU=u>1e-6 && u<1-1e-6;
          if(t>=-1e-6 && t<=1+1e-6 && u>=-1e-6 && u<=1+1e-6 &&
             (insideT || insideU))length+=80;
        }
        if(length>=bestLength)return;
      }
    }
    // Prefer fewer bends when lengths are almost equal.
    length+=points.size()*.1;
    if(length<bestLength){bestLength=length;best=std::move(points);}
  };
  consider({a,b});consider({a,{a.x,b.y},b});consider({a,{b.x,a.y},b});
  for(const int x:xs)consider({a,{x,a.y},{x,b.y},b});
  for(const int y:ys)consider({a,{a.x,y},{b.x,y},b});
  return best; // Empty means no safe simple connector; never cut through a room.
}
inline std::vector<Segment> ladderSegments(Point a,Point b,int spacing=8,int halfWidth=4) {
  std::vector<Segment> result;
  const double length=std::hypot(double(b.x-a.x),double(b.y-a.y));
  if(length<1)return result;
  result.push_back({a,b});
  const int steps=std::clamp(int(length/std::max(1,spacing)),1,512);
  const double nx=-(b.y-a.y)/length,ny=(b.x-a.x)/length;
  for(int i=0;i<=steps;++i){
    const double t=double(i)/steps;
    const Point p{int(std::lround(a.x+(b.x-a.x)*t)),int(std::lround(a.y+(b.y-a.y)*t))};
    const int dx=int(std::lround(nx*halfWidth)),dy=int(std::lround(ny*halfWidth));
    result.push_back({{p.x-dx,p.y-dy},{p.x+dx,p.y+dy}});
  }
  return result;
}
}
