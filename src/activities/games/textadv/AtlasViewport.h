#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace textadv_ui::atlasview {
struct Point { int x, y; };
struct Rect {
  int x, y, w, h;
  bool contains(int px,int py) const { return px>=x && py>=y && px<x+w && py<y+h; }
  bool contains(const Rect& r) const { return r.x>=x && r.y>=y && r.x+r.w<=x+w && r.y+r.h<=y+h; }
  bool overlaps(const Rect& r) const { return x<r.x+r.w && r.x<x+w && y<r.y+r.h && r.y<y+h; }
};
// Preserve the source map's aspect and compass orientation in both views.
struct Viewport {
  Rect canvas;
  double scale, centerX, centerY;
  Point project(int x,int y) const {
    return {int(std::lround(canvas.x+canvas.w/2.0+(x-centerX)*scale)),
            int(std::lround(canvas.y+canvas.h/2.0+(y-centerY)*scale))};
  }
};
inline Viewport viewport(Rect canvas,int left,int top,int right,int bottom,bool zoomed,int selectedX,int selectedY) {
  const double fit=std::min(double(canvas.w-20)/std::max(1,right-left),double(canvas.h-20)/std::max(1,bottom-top));
  return {canvas,zoomed?std::max(1.1,fit*3.0):fit,
          zoomed?double(selectedX):(left+right)/2.0,zoomed?double(selectedY):(top+bottom)/2.0};
}
// Clip partially visible links before submitting coordinates to the EPD driver.
inline bool clipLine(Rect r,Point& a,Point& b) {
  if(r.w<1 || r.h<1) return false;
  double x0=a.x,y0=a.y,x1=b.x,y1=b.y;
  const double dx=x1-x0,dy=y1-y0;
  double low=0,high=1;
  const auto cut=[&](double p,double q){
    if(p==0) return q>=0;
    const double t=q/p;
    if(p<0){if(t>high)return false;low=std::max(low,t);}
    else {if(t<low)return false;high=std::min(high,t);}
    return true;
  };
  if(!cut(-dx,x0-r.x) || !cut(dx,r.x+r.w-1-x0) || !cut(-dy,y0-r.y) || !cut(dy,r.y+r.h-1-y0)) return false;
  a={std::clamp(int(std::lround(x0+low*dx)),r.x,r.x+r.w-1),std::clamp(int(std::lround(y0+low*dy)),r.y,r.y+r.h-1)};
  b={std::clamp(int(std::lround(x0+high*dx)),r.x,r.x+r.w-1),std::clamp(int(std::lround(y0+high*dy)),r.y,r.y+r.h-1)};
  return true;
}
inline bool labelBox(Point anchor,int width,int height,Rect canvas,const std::vector<Rect>& occupied,Rect& box,bool essential=false) {
  const std::array<Rect,8> candidates={{{anchor.x-width/2,anchor.y+9,width,height},
    {anchor.x-width/2,anchor.y-height-9,width,height},{anchor.x+10,anchor.y-height/2,width,height},
    {anchor.x-width-10,anchor.y-height/2,width,height},{anchor.x+10,anchor.y+9,width,height},
    {anchor.x-width-10,anchor.y+9,width,height},{anchor.x+10,anchor.y-height-9,width,height},
    {anchor.x-width-10,anchor.y-height-9,width,height}}};
  for(const auto& candidate:candidates) {
    if(!canvas.contains(candidate)) continue;
    bool free=true;for(const auto& r:occupied)if(candidate.overlaps(r)){free=false;break;}
    if(free){box=candidate;return true;}
  }
  if(essential){
    // A dense overview must still name the selected location. Search farther
    // along a short leader without ever moving its geographic anchor.
    for(int distance:{24,48,80,112})for(int dy:{-1,0,1})for(int dx:{-1,0,1}){
      if(!dx && !dy)continue;
      Rect candidate{anchor.x+dx*distance-width/2,anchor.y+dy*distance-height/2,width,height};
      if(!canvas.contains(candidate))continue;
      bool free=true;for(const auto& r:occupied)if(candidate.overlaps(r)){free=false;break;}
      if(free){box=candidate;return true;}
    }
    // Dense underground overviews may have no nearby label slot. Keep the
    // selected room named by using the closest free slot in the viewport.
    long best=-1;
    for(int y=canvas.y;y+height<=canvas.y+canvas.h;y+=8)for(int x=canvas.x;x+width<=canvas.x+canvas.w;x+=8){
      Rect candidate{x,y,width,height};
      bool free=true;for(const auto& r:occupied)if(candidate.overlaps(r)){free=false;break;}
      if(!free)continue;
      const long dx=x+width/2-anchor.x,dy=y+height/2-anchor.y,distance=dx*dx+dy*dy;
      if(best<0 || distance<best){best=distance;box=candidate;}
    }
    if(best>=0)return true;
  }
  return false;
}
}
