#pragma once
#include "AtlasViewport.h"
#include "ExplorationMap.h"
#include "Zork2MapRoutes.h"
#include <array>
#include <string>
#include <utility>

namespace textadv_ui::zork2mapview {
using zork2routes::Point;
using zork2routes::Room;
using atlasview::Rect;
struct Stats { int exits=0,entries=0,links=0,unknownEntries=0,stairs=0,hints=0; };
inline int reverseDirection(const ExplorationMap& map,const ExplorationMap::Exit& exit) {
  int first=-1;
  for(const auto& back:map.exits)if(back.from==exit.to && back.to==exit.from){
    if(back.direction==zork2routes::opposite(exit.direction))return back.direction;
    if(first<0)first=back.direction;
  }
  return first;
}
// Draw after room cards: round/angled corners belong to the map, not to the
// rectangular erase area of the room's text. Room positions never encode a move.
template<class Renderer>
Stats draw(Renderer& renderer,const ExplorationMap& map,const std::vector<Room>& rooms,
           Rect canvas,int font,bool labels=true) {
  Stats stats;
  std::vector<zork2routes::Segment> occupiedLinks;
  std::vector<bool> occupiedStairs;
  std::vector<Rect> captions;
  std::vector<zork2routes::Port> portCaptions;
  const auto find=[&](uint16_t id)->const Room*{
    for(const auto& room:rooms)if(room.id==id)return &room;
    return nullptr;
  };
  const auto visible=[&](const Room& room){
    return canvas.contains(Rect{room.x,room.y,room.w,room.h});
  };
  std::vector<Room> visibleRooms;
  for(const auto& room:rooms)if(visible(room))visibleRooms.push_back(room);
  const auto clipped=[&](Point& a,Point& b,int margin=0){
    atlasview::Point aa{a.x,a.y},bb{b.x,b.y};
    if(!atlasview::clipLine({canvas.x-margin,canvas.y-margin,canvas.w+2*margin,canvas.h+2*margin},aa,bb))return false;
    a={aa.x,aa.y};b={bb.x,bb.y};return true;
  };
  const auto line=[&](Point a,Point b,int width=1,bool black=true){
    const int inset=width/2;
    const Rect safe{canvas.x+inset,canvas.y+inset,canvas.w-2*inset,canvas.h-2*inset};
    atlasview::Point aa{a.x,a.y},bb{b.x,b.y};
    if(atlasview::clipLine(safe,aa,bb))renderer.drawLine(aa.x,aa.y,bb.x,bb.y,width,black);
  };
  const auto dotted=[&](Point a,Point b){
    if(!clipped(a,b))return;
    const double length=std::hypot(double(b.x-a.x),double(b.y-a.y));
    if(length<1)return;
    const double dx=(b.x-a.x)/length,dy=(b.y-a.y)/length;
    for(double at=0;at<length;at+=7){
      const double end=std::min(length,at+3);
      line({int(std::lround(a.x+at*dx)),int(std::lround(a.y+at*dy))},
           {int(std::lround(a.x+end*dx)),int(std::lround(a.y+end*dy))});
    }
  };
  const auto ladder=[&](Point a,Point b){
    if(!clipped(a,b,5))return; // Include rungs reaching into the viewport.
    const auto parts=zork2routes::ladderSegments(a,b);
    for(size_t i=0;i<parts.size();++i)line(parts[i].a,parts[i].b,i?2:3);
  };
  const auto shaft=[&](const zork2routes::Port& port){
    if(zork2routes::vertical(port.direction))ladder(port.border,port.lead);
    else line(port.border,port.lead,2);
  };
  const auto arrow=[&](const zork2routes::Port& port){
    atlasview::Point a{port.border.x,port.border.y},b{port.lead.x,port.lead.y};
    const Rect safe{canvas.x+1,canvas.y+1,canvas.w-2,canvas.h-2};
    if(!atlasview::clipLine(safe,a,b))return;
    const double length=std::hypot(double(b.x-a.x),double(b.y-a.y));
    if(length<5)return;
    const auto v=zork2routes::directionVector(port.direction);
    const double norm=std::hypot(double(v.x),double(v.y));if(norm<1)return;
    const double dx=v.x/norm,dy=v.y/norm;
    line({b.x,b.y},{int(std::lround(b.x-dx*5-dy*3)),int(std::lround(b.y-dy*5+dx*3))},2);
    line({b.x,b.y},{int(std::lround(b.x-dx*5+dy*3)),int(std::lround(b.y-dy*5-dx*3))},2);
  };
  const auto caption=[&](const zork2routes::Port& port){
    if(!labels || port.direction<8)return;
    static const char* names[]={"Вв.","Вн.","Вх.","Вых."};
    const auto* text=names[port.direction-8];
    const int width=renderer.getTextWidth(font,text),height=renderer.getLineHeight(font);
    const Rect candidates[]={{port.lead.x+6,port.lead.y-height/2,width,height},
                             {port.lead.x-width-6,port.lead.y-height/2,width,height},
                             {port.lead.x+6,port.lead.y+5,width,height},
                             {port.lead.x+6,port.lead.y-height-5,width,height},
                             {port.lead.x-width-6,port.lead.y+5,width,height},
                             {port.lead.x-width-6,port.lead.y-height-5,width,height}};
    for(const auto& box:candidates){
      if(!canvas.contains(box))continue;
      bool occupied=false;
      for(const auto& room:rooms)if(box.overlaps({room.x,room.y,room.w,room.h})){occupied=true;break;}
      if(!occupied)for(const auto& previous:captions)if(box.overlaps(previous)){occupied=true;break;}
      if(!occupied)for(const auto& link:occupiedLinks){
        atlasview::Point a{link.a.x,link.a.y},b{link.b.x,link.b.y};
        if(atlasview::clipLine({box.x-5,box.y-5,box.w+10,box.h+10},a,b)){occupied=true;break;}
      }
      if(!occupied){renderer.drawText(font,box.x,box.y,text);captions.push_back(box);return;}
    }
  };
  std::vector<std::array<int,4>> joined;
  // Reserve every visible exit before routing any middle. A later connection
  // must not run through an earlier (or not-yet-painted) directional arrow.
  std::vector<zork2routes::Segment> routingUsed;
  for(const auto& room:visibleRooms){
    unsigned mask=0;
    const int index=map.index(room.id);
    if(index>=0)mask=map.rooms[index].describedExits;
    for(const auto& exit:map.exits)if(exit.from==room.id && exit.direction<12)mask|=1u<<exit.direction;
    for(int direction=0;direction<12;++direction)if(mask&(1u<<direction)){
      const auto port=zork2routes::port(room,direction);
      routingUsed.push_back({port.border,port.lead});
    }
  }
  for(const auto& exit:map.exits){
    const auto* from=find(exit.from);const auto* to=find(exit.to);
    if(!from || !to || exit.direction>=12 || (!visible(*from) && !visible(*to)))continue;
    const int back=reverseDirection(map,exit);
    auto route=zork2routes::route(*from,*to,exit.direction,back);
    if(back>=0){
      const std::array<int,4> key=exit.from<exit.to
        ?std::array<int,4>{exit.from,exit.direction,exit.to,back}
        :std::array<int,4>{exit.to,back,exit.from,exit.direction};
      if(std::find(joined.begin(),joined.end(),key)!=joined.end())continue;
      joined.push_back(key);
    }
    // Only painted cards obstruct connectors. Keep both endpoint contours even
    // when one lies outside the viewport, so its actual port stays authoritative.
    auto obstacles=visibleRooms;
    if(!visible(*from))obstacles.push_back(*from);
    if(!visible(*to))obstacles.push_back(*to);
    const auto path=zork2routes::connector(route,obstacles,6,routingUsed);
    if(path.empty())continue; // Directional stubs remain; never cut through a third room.
    for(size_t i=1;i<path.size();++i){
      if(route.staircase)ladder(path[i-1],path[i]);
      else dotted(path[i-1],path[i]);
    }
    for(size_t i=1;i<path.size();++i){
      occupiedLinks.push_back({path[i-1],path[i]});
      occupiedStairs.push_back(route.staircase);
      routingUsed.push_back({path[i-1],path[i]});
    }
    ++stats.links;
    if(route.arrivalKnown){shaft(route.arrival);++stats.entries;}
    else {
      // This is a destination marker, NOT an invented side/return direction.
      const Rect mark{route.arrival.lead.x-3,route.arrival.lead.y-3,7,7};
      if(canvas.contains(mark))zork2shape::draw(renderer,zork2shape::Shape::Round,mark.x,mark.y,mark.w,mark.h,1);
      ++stats.unknownEntries;
    }
  }
  std::vector<std::pair<uint16_t,int>> departures;
  for(const auto& exit:map.exits){
    const auto* room=find(exit.from);if(!room || !visible(*room) || exit.direction>=12)continue;
    const std::pair<uint16_t,int> key{exit.from,exit.direction};
    if(std::find(departures.begin(),departures.end(),key)!=departures.end())continue;
    departures.push_back(key);
    const auto port=zork2routes::port(*room,exit.direction);
    shaft(port);arrow(port);++stats.exits;
    occupiedLinks.push_back({port.border,port.lead});portCaptions.push_back(port);
    occupiedStairs.push_back(zork2routes::vertical(exit.direction));
    if(zork2routes::vertical(exit.direction))++stats.stairs;
  }
  for(const auto& room:visibleRooms){
    const int index=map.index(room.id);if(index<0)continue;
    unsigned mask=map.rooms[index].describedExits;
    for(const auto& exit:map.exits)if(exit.from==room.id)mask &= ~(1u<<exit.direction);
    for(int direction=0;direction<12;++direction)if(mask & (1u<<direction)){
      const auto port=zork2routes::port(room,direction);
      if(zork2routes::vertical(direction))ladder(port.border,port.lead);
      else line(port.border,port.lead);
      arrow(port);++stats.hints;
      occupiedLinks.push_back({port.border,port.lead});portCaptions.push_back(port);
      occupiedStairs.push_back(zork2routes::vertical(direction));
    }
  }
  // Apply bridges after shafts too: a middle touching another exit's lead
  // must not become a false T-junction when that arrow is painted last.
  std::vector<Point> bridges;
  for(size_t i=0;i<occupiedLinks.size();++i)for(size_t j=i+1;j<occupiedLinks.size();++j){
    const auto a=occupiedLinks[i],b=occupiedLinks[j];
    const double dx=a.b.x-a.a.x,dy=a.b.y-a.a.y,ex=b.b.x-b.a.x,ey=b.b.y-b.a.y;
    const double divisor=dx*ey-dy*ex;if(std::abs(divisor)<1e-9)continue;
    const double ox=b.a.x-a.a.x,oy=b.a.y-a.a.y;
    const double t=(ox*ey-oy*ex)/divisor,u=(ox*dy-oy*dx)/divisor;
    if(t<0 || t>1 || u<0 || u>1)continue;
    const bool endA=t<1e-6 || t>1-1e-6,endB=u<1e-6 || u>1-1e-6;
    if(endA && endB)continue;
    const Point center{int(std::lround(a.a.x+t*dx)),int(std::lround(a.a.y+t*dy))};
    if(!canvas.contains(center.x,center.y))continue;
    bool done=false;for(const auto p:bridges)if(std::abs(p.x-center.x)<8 && std::abs(p.y-center.y)<8){done=true;break;}
    if(done)continue;
    // Keep the line ending here on top; its matching exit shaft continues it.
    const size_t over=endA?i:j;const auto segment=occupiedLinks[over];
    const double vx=segment.b.x-segment.a.x,vy=segment.b.y-segment.a.y,length=std::hypot(vx,vy);
    if(length<1)continue;
    const int sx=int(std::lround(vx/length*6)),sy=int(std::lround(vy/length*6));
    const Point start{center.x-sx,center.y-sy},finish{center.x+sx,center.y+sy};
    line(start,finish,9,false);
    if(occupiedStairs[over])ladder(start,finish);else line(start,finish,2);
    bridges.push_back(center);
  }
  for(const auto& port:portCaptions)caption(port);
  return stats;
}
}
