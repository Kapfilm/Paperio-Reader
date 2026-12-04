#pragma once
#include "AtlasViewport.h"
#include "ExplorationMap.h"
#include "Zork1Atlas.h"
#include "ZorkMapRoutes.h"
#include "UiFonts.h"
#if FREEINK_DEVICE_X4CLASSIC || PAPERIO_ZORK_EXTERNAL_DATA
#include "ZorkPackageData.h"
#endif
#include <algorithm>
#include <limits>
#include <string>
#include <vector>

namespace textadv_ui::atlasview {
struct PlotStats { int rooms=0,labels=0; };
// Fixed room cards make the discovered world readable as a schematic. The
// original atlas remains available for older packages without schematic data.
template<class Renderer>
PlotStats drawSchematicPlot(Renderer& renderer,const ExplorationMap& map,int selected,bool zoomed,Rect canvas) {
  PlotStats stats;
  if(selected<0 || selected>=int(map.rooms.size()) || canvas.w<30 || canvas.h<30)return stats;
  const auto* chosen=zork1atlas::find(map.rooms[selected].id);if(!chosen)return stats;
  const int worldW=zork1atlas::nodeWidth(),worldH=zork1atlas::nodeHeight();
  const auto bounds=zork1atlas::bounds(chosen->area);
  const double fit=std::min(double(canvas.w-20)/std::max(1,bounds.right-bounds.left),
                            double(canvas.h-20)/std::max(1,bounds.bottom-bounds.top));
  // Surface paths have wider spacing than the underground grid. Keep the
  // selected card and its immediate neighbours on screen, rather than zooming
  // so far in that every side room becomes a clipped empty rectangle.
  const double focusWidth=chosen->area==zork1atlas::Surface?760.0:560.0;
  const double scale=zoomed?std::max(fit,std::min(1.0,double(canvas.w-24)/focusWidth)):fit;
  const auto camera=[](double selected,double low,double high,double halfSpan){
    return high-low<=2*halfSpan?(low+high)/2:std::clamp(selected,low+halfSpan,high-halfSpan);
  };
  const Viewport view{canvas,scale,
    zoomed?camera(chosen->x,bounds.left,bounds.right,canvas.w/(2*scale)):(bounds.left+bounds.right)/2.0,
    zoomed?camera(chosen->y,bounds.top,bounds.bottom,canvas.h/(2*scale)):(bounds.top+bounds.bottom)/2.0};
  const auto line=[&](Point a,Point b,int width=1){
    const int inset=width/2;
    if(clipLine({canvas.x+inset,canvas.y+inset,canvas.w-2*inset,canvas.h-2*inset},a,b))
      renderer.drawLine(a.x,a.y,b.x,b.y,width,true);
  };
  const auto arrow=[&](Point a,Point b,int width=2){
    line(a,b,width);
    const double length=std::hypot(double(b.x-a.x),double(b.y-a.y));if(length<5)return;
    const double dx=(b.x-a.x)/length,dy=(b.y-a.y)/length;
    const double wing=std::min(6.0,length/2);
    line(b,{int(std::lround(b.x-dx*wing-dy*wing/2)),int(std::lround(b.y-dy*wing+dx*wing/2))},width);
    line(b,{int(std::lround(b.x-dx*wing+dy*wing/2)),int(std::lround(b.y-dy*wing-dx*wing/2))},width);
  };
  const auto ladder=[&](Point a,Point b){
    const auto segments=ladderSegments(a,b);
    for(size_t i=0;i<segments.size();++i)line(segments[i].a,segments[i].b,i==0?3:2);
  };
  struct Node {const zork1atlas::Place* place;Point center;Rect box;bool selected,current;};
  std::vector<Node> nodes;
  const int lh=renderer.getLineHeight(UI_HINT_FONT_ID);
  const int bw=std::max(zoomed?105:10,int(std::lround(worldW*scale)));
  const int bh=std::max(zoomed?2*lh+20:8,int(std::lround(worldH*scale)));
  for(const auto& room:map.rooms){
    const auto* p=zork1atlas::find(room.id);if(!p || p->area!=chosen->area)continue;
    const auto c=view.project(p->x,p->y);
    nodes.push_back({p,c,{c.x-bw/2,c.y-bh/2,bw,bh},p->id==chosen->id,p->id==map.current});
  }
  const auto nodeFor=[&](uint16_t id)->const Node*{for(const auto& n:nodes)if(n.place->id==id)return &n;return nullptr;};
  const auto boundary=[&](const Node& n,int direction){
    const auto d=directionVector(direction);
    // Stairs have their own lane: an UP/DOWN port must not sit on top
    // of the compass NORTH/SOUTH port of the same room.
    const int stairLane=direction==8 || direction==9?n.box.w/3:0;
    return Point{n.center.x+d.x*(n.box.w/2)+stairLane,n.center.y+d.y*(n.box.h/2)};
  };
  const auto towards=[&](const Node& n,Point p){
    const double dx=p.x-n.center.x,dy=p.y-n.center.y;
    if(dx==0 && dy==0)return Point{n.box.x+n.box.w/2,n.box.y};
    const double fraction=1.0/std::max(std::abs(dx)/std::max(1,n.box.w/2),std::abs(dy)/std::max(1,n.box.h/2));
    return Point{int(std::lround(n.center.x+dx*fraction)),int(std::lround(n.center.y+dy*fraction))};
  };
  const int stub=zoomed?12:std::max(6,int(18*scale));
  const auto port=[&](const Node& n,int direction){return directionPort(boundary(n,direction),direction,stub);};
  const auto hits=[&](Point a,Point b){
    int count=0;
    for(const auto& n:nodes){const auto r=n.box;
      if(a.y==b.y && a.y>r.y && a.y<r.y+r.h-1 && std::max(a.x,b.x)>r.x && std::min(a.x,b.x)<r.x+r.w-1)++count;
      else if(a.x==b.x && a.x>r.x && a.x<r.x+r.w-1 && std::max(a.y,b.y)>r.y && std::min(a.y,b.y)<r.y+r.h-1)++count;
    }
    return count;
  };
  const auto road=[&](Point a,Point b){
    std::vector<Point> best;
    long bestCost=std::numeric_limits<long>::max();
    const auto consider=[&](std::vector<Point> route){
      long score=0;
      for(size_t i=1;i<route.size();++i)score+=100000L*hits(route[i-1],route[i])+std::abs(route[i].x-route[i-1].x)+std::abs(route[i].y-route[i-1].y);
      if(score<bestCost){bestCost=score;best=std::move(route);}
    };
    consider({a,{b.x,a.y},b});consider({a,{a.x,b.y},b});
    if(bestCost>=100000){
      // Routes use the gaps around cards, never their centres. Candidate
      // channels are deterministic so an unchanged journal does not jump.
      for(const auto& n:nodes){
        for(int x:{n.box.x-10,n.box.x+n.box.w+10})consider({a,{x,a.y},{x,b.y},b});
        for(int y:{n.box.y-10,n.box.y+n.box.h+10})consider({a,{a.x,y},{b.x,y},b});
      }
    }
    for(size_t i=1;i<best.size();++i)line(best[i-1],best[i],1);
  };
  struct Label {Rect box;std::string text;};std::vector<Label> directionLabels;
  const char* names[]={"С","Ю","З","В","СВ","СЗ","ЮВ","ЮЗ","Вв.","Вн.","Вход","Выход"};
  const auto directionLabel=[&](const Node& n,int direction,Point p){
    if(direction<0 || direction>11 || (!n.selected && !n.current) || !zoomed)return;
    const std::string text=names[direction];const int tw=renderer.getTextWidth(UI_HINT_FONT_ID,text.c_str());
    const auto d=directionVector(direction);
    Rect box{p.x+(d.x<0?-tw-4:d.x>0?4:-tw/2),p.y+(d.y<0?-lh-3:d.y>0?3:-lh/2),tw,lh};
    if(!canvas.contains(box))return;
    for(const auto& other:nodes)if(box.overlaps(other.box))return;
    for(const auto& old:directionLabels)if(box.overlaps(old.box))return;
    directionLabels.push_back({box,text});
  };
  std::vector<std::pair<uint16_t,uint16_t>> drawn;
  for(const auto& exit:map.exits){
    const auto* from=nodeFor(exit.from);const auto* to=nodeFor(exit.to);
    if(!from && !to)continue;
    if(exit.direction>=12)continue;
    if(from){
      const bool stairs=exit.direction==8 || exit.direction==9;
      const auto start=exit.direction<10?boundary(*from,exit.direction):towards(*from,to?to->center:Point{from->center.x+100,from->center.y});
      const auto departure=exit.direction<10?port(*from,exit.direction):Point{start.x+stub,start.y};
      if(stairs){ladder(start,departure);arrow(start,departure,2);}else arrow(start,departure,2);
      directionLabel(*from,exit.direction,departure);
      if(!to)continue; // The other region is reached only in the real game.
      if(from==to){
        road(departure,{departure.x+12,departure.y+12});
        line({departure.x+12,departure.y+12},{departure.x+12,departure.y});line({departure.x+12,departure.y},departure);continue;
      }
      const auto key=std::minmax(exit.from,exit.to);const std::pair<uint16_t,uint16_t> pair{key.first,key.second};
      if(std::find(drawn.begin(),drawn.end(),pair)!=drawn.end())continue;
      drawn.push_back(pair);
      int reverse=-1;for(const auto& other:map.exits)if(other.from==exit.to && other.to==exit.from && other.direction<12){reverse=other.direction;break;}
      const auto arrival=reverse>=0 && reverse<10?port(*to,reverse):towards(*to,departure);
      road(departure,arrival);
    }else if(to){
      // An observed incoming stair is a landmark, not an invented reverse exit.
      if(exit.direction==8 || exit.direction==9){
        const int incoming=exit.direction==8?9:8;const auto edge=boundary(*to,incoming),outside=port(*to,incoming);
        ladder(outside,edge);arrow(outside,edge,2);
      }
    }
  }
  for(const auto& label:directionLabels){
    renderer.fillRect(label.box.x,label.box.y,label.box.w,label.box.h,false);
    renderer.drawText(UI_HINT_FONT_ID,label.box.x,label.box.y,label.text.c_str(),true);
  }
  // Draw cards last: no connector or arrow may obscure the Russian room name.
  for(const auto& n:nodes){
    const Rect visible{std::max(canvas.x,n.box.x),std::max(canvas.y,n.box.y),
      std::min(canvas.x+canvas.w,n.box.x+n.box.w)-std::max(canvas.x,n.box.x),
      std::min(canvas.y+canvas.h,n.box.y+n.box.h)-std::max(canvas.y,n.box.y)};
    if(visible.w<=0 || visible.h<=0)continue;
    ++stats.rooms;renderer.fillRect(visible.x,visible.y,visible.w,visible.h,false);
    if(!canvas.contains(n.box)){
      line({n.box.x,n.box.y},{n.box.x+n.box.w-1,n.box.y},n.current?3:1);
      line({n.box.x,n.box.y+n.box.h-1},{n.box.x+n.box.w-1,n.box.y+n.box.h-1},n.current?3:1);
      line({n.box.x,n.box.y},{n.box.x,n.box.y+n.box.h-1},n.current?3:1);
      line({n.box.x+n.box.w-1,n.box.y},{n.box.x+n.box.w-1,n.box.y+n.box.h-1},n.current?3:1);continue;
    }
    const int radius=std::min(6,std::min(n.box.w,n.box.h)/4);
    renderer.drawRoundedRect(n.box.x,n.box.y,n.box.w,n.box.h,n.current?3:1,radius,true);
    if(n.selected && n.box.w>16 && n.box.h>16)renderer.drawRoundedRect(n.box.x+4,n.box.y+4,n.box.w-8,n.box.h-8,1,std::max(1,radius-2),true);
    const int inset=n.selected?10:7;const int maxLines=std::min(3,(n.box.h-inset*2)/std::max(1,lh));
    if(maxLines>0 && n.box.w>inset*2+8){
      const auto wrapped=renderer.wrappedText(UI_HINT_FONT_ID,n.place->label,n.box.w-inset*2,maxLines);
      int y=n.box.y+(n.box.h-int(wrapped.size())*lh)/2;
      for(const auto& part:wrapped){
        const auto text=renderer.truncatedText(UI_HINT_FONT_ID,part.c_str(),n.box.w-inset*2);
        renderer.drawText(UI_HINT_FONT_ID,n.box.x+(n.box.w-renderer.getTextWidth(UI_HINT_FONT_ID,text.c_str()))/2,y,text.c_str(),true);y+=lh;
      }
      if(!wrapped.empty())++stats.labels;
    }
    if(n.current && n.box.w>24 && n.box.h>24)renderer.fillRect(n.box.x+5,n.box.y+5,5,5,true);
  }
  return stats;
}

// Shared by the firmware and the host visual regression renderer.
template<class Renderer>
PlotStats drawLegacyPlot(Renderer& renderer,const ExplorationMap& map,int selected,bool zoomed,Rect canvas) {
  PlotStats stats;
  if(selected<0 || selected>=int(map.rooms.size()))return stats;
  const auto* center=zork1atlas::find(map.rooms[selected].id);if(!center)return stats;
  const auto bounds=zork1atlas::bounds(center->area);
  const auto view=viewport(canvas,bounds.left,bounds.top,bounds.right,bounds.bottom,zoomed,center->x,center->y);
  const auto line=[&](Point a,Point b,int width=1){
    const int inset=width/2;
    const Rect safe{canvas.x+inset,canvas.y+inset,canvas.w-inset*2,canvas.h-inset*2};
    if(clipLine(safe,a,b))renderer.drawLine(a.x,a.y,b.x,b.y,width,true);
  };
  std::vector<Rect> occupied;
  Rect houseLabel{};std::string houseTitle;
  const auto projected=[&](const zork1atlas::Place& place){return view.project(place.x,place.y);};
  // The white house is introduced at the start of every Zork I playthrough.
  // Keep it as a surface landmark even when an older save has no map journal.
  // Its footprint exposes no unvisited rooms, objects or secret entrances.
  if(center->area==zork1atlas::Surface) {
    const auto h=zork1atlas::HouseBounds;
    const auto a=view.project(h.left,h.top),b=view.project(h.right,h.bottom);
    const int roof=std::max(12,int(28*view.scale));
    line({a.x,a.y+roof},{(a.x+b.x)/2,a.y},2);line({(a.x+b.x)/2,a.y},{b.x,a.y+roof},2);
    line({a.x,a.y+roof},{a.x,b.y},2);line({a.x,b.y},b,2);line(b,{b.x,a.y+roof},2);
#if FREEINK_DEVICE_X4CLASSIC || PAPERIO_ZORK_EXTERNAL_DATA
    const std::string title=b.x-a.x<150?zorkpackage::data().houseShort:zorkpackage::data().houseLong;
#else
    const std::string title=b.x-a.x<150?"ДОМ":"БЕЛЫЙ ДОМ";
#endif
    const int tw=renderer.getTextWidth(UI_HINT_FONT_ID,title.c_str());
    const auto caption=view.project(zork1atlas::HouseLabelX,zork1atlas::HouseLabelY);
    const Rect label{caption.x,caption.y,tw,renderer.getLineHeight(UI_HINT_FONT_ID)};
    if(canvas.contains(label)){
      houseLabel=label;houseTitle=title;
      occupied.push_back({label.x-3,label.y-3,label.w+6,label.h+6});
    }
  }
  // Solid departure arrows carry the ACTUAL command direction. Dotted
  // connectors are schematic: maze exits need not have opposite return paths
  // and the destination's fixed atlas position need not be north of a N exit.
  const auto arrow=[&](Point a,Point b){
    const double length=std::hypot(double(b.x-a.x),double(b.y-a.y));if(length<12)return;
    const double dx=(b.x-a.x)/length,dy=(b.y-a.y)/length;
    line(b,{int(std::lround(b.x-dx*8-dy*4)),int(std::lround(b.y-dy*8+dx*4))},3);
    line(b,{int(std::lround(b.x-dx*8+dy*4)),int(std::lround(b.y-dy*8-dx*4))},3);
  };
  const auto dotted=[&](Point a,Point b){
    const double length=std::hypot(double(b.x-a.x),double(b.y-a.y));if(length<1)return;
    const double dx=(b.x-a.x)/length,dy=(b.y-a.y)/length;
    for(double at=0;at<length;at+=7){
      const double end=std::min(length,at+3);
      line({int(std::lround(a.x+at*dx)),int(std::lround(a.y+at*dy))},
           {int(std::lround(a.x+end*dx)),int(std::lround(a.y+end*dy))},1);
    }
  };
  const auto ladder=[&](Point a,Point b){
    const auto segments=ladderSegments(a,b);
    for(size_t i=0;i<segments.size();++i)line(segments[i].a,segments[i].b,i==0?3:2);
  };
  const auto protectPort=[&](Point p,uint16_t room){
    if(room!=center->id && room!=map.current)return;
    const Rect marker{p.x-9,p.y-9,19,19};
    if(canvas.contains(marker))occupied.push_back(marker);
  };
  std::vector<std::pair<uint16_t,uint16_t>> drawn,stairsDrawn;
  for(const auto& e:map.exits) {
    const auto* from=zork1atlas::find(e.from);const auto* to=zork1atlas::find(e.to);
    if(!from || !to)continue;
    const bool fromHere=from->area==center->area,toHere=to->area==center->area;
    if(!fromHere && !toHere)continue;
    const auto key=std::minmax(e.from,e.to);
    const std::pair<uint16_t,uint16_t> pair{key.first,key.second};
    const auto start=projected(*from),finish=projected(*to);
    if(e.direction==8 || e.direction==9){
      if(std::find(stairsDrawn.begin(),stairsDrawn.end(),pair)!=stairsDrawn.end()){
        if(fromHere){const auto departure=directionPort(start,e.direction,fromHere && toHere?28:34);arrow(start,departure);protectPort(departure,e.from);}
        continue;
      }
      stairsDrawn.push_back(pair);
      if(fromHere && toHere){
        const auto departure=directionPort(start,e.direction);
        ladder(start,departure);ladder(departure,finish);arrow(start,departure);protectPort(departure,e.from);
      } else if(fromHere){
        const auto departure=directionPort(start,e.direction,34);
        ladder(start,departure);arrow(start,departure);protectPort(departure,e.from);
      } else {
        // An observed incoming stair remains visible on this side without
        // revealing a room on the other map or claiming an untried return exit.
        const auto entry=directionPort(finish,e.direction==8?9:8,34);
        ladder(entry,finish);arrow(entry,finish);protectPort(entry,e.to);
      }
      continue;
    }
    if(!fromHere || !toHere)continue;
    const bool compass=e.direction<8;
    const auto departure=compass?directionPort(start,e.direction):start;
    if(compass){line(start,departure,3);arrow(start,departure);protectPort(departure,e.from);}
    // Unlike the shared road, every observed directional alias retains its
    // own port; deduplicating room pairs must not turn N into NE or hide N.
    int reverseDirection=-1;
    for(const auto& other:map.exits)if(other.from==e.to && other.to==e.from && other.direction<8){reverseDirection=other.direction;break;}
    const auto arrival=reverseDirection>=0?directionPort(finish,reverseDirection):finish;
    if(std::find(drawn.begin(),drawn.end(),pair)!=drawn.end()){
      // Connect additional aliases to the same destination, keeping the
      // departure solid and the layout-only portion explicitly dotted.
      if(compass)dotted(departure,arrival);
      continue;
    }
    drawn.push_back(pair);
    std::vector<Point> road;
    const auto exterior=[&](uint16_t first,uint16_t second,std::vector<Point> forward){
      if(e.from==first && e.to==second){road=std::move(forward);return true;}
      if(e.from==second && e.to==first){std::reverse(forward.begin(),forward.end());road=std::move(forward);return true;}
      return false;
    };
    if(center->area==zork1atlas::Surface){
#if FREEINK_DEVICE_X4CLASSIC || PAPERIO_ZORK_EXTERNAL_DATA
      for(const auto& route:zorkpackage::data().routes){
        std::vector<Point> points;
        for(const auto& point:route.points)points.push_back({point.x,point.y});
        if(exterior(route.from,route.to,std::move(points)))break;
      }
#else
      exterior(64,137,{{253,497},{253,402},{318,337},{421,337}}) ||
      exterior(137,85,{{421,337},{524,337},{589,402},{589,497}}) ||
      exterior(85,209,{{589,497},{589,592},{524,657},{421,657}}) ||
      exterior(209,64,{{421,657},{318,657},{253,592},{253,497}});
#endif
    }
    if(road.empty())road={departure,arrival};
    else {
      for(auto& p:road)p=view.project(p.x,p.y);
      road.front()=departure;road.back()=arrival;
    }
    for(size_t i=1;i<road.size();++i)dotted(road[i-1],road[i]);
    if(!compass && reverseDirection<0)arrow(road[road.size()-2],road.back());
  }
  // Erase crossing routes under the building caption, then draw it last.
  if(!houseTitle.empty()){
    renderer.fillRect(houseLabel.x,houseLabel.y,houseLabel.w,houseLabel.h,false);
    renderer.drawText(UI_HINT_FONT_ID,houseLabel.x,houseLabel.y,houseTitle.c_str());
  }
  struct Node { const zork1atlas::Place* place; Point p; bool selected,current; };
  std::vector<Node> nodes;
  for(const auto& room:map.rooms) {
    const auto* place=zork1atlas::find(room.id);if(!place || place->area!=center->area)continue;
    const auto p=projected(*place);
    if(!canvas.contains(Rect{p.x-10,p.y-10,21,21}))continue;
    nodes.push_back({place,p,room.id==center->id,room.id==map.current});
    occupied.push_back({p.x-11,p.y-11,23,23});
  }
  // Prioritize the selected location, current position and the surroundings of
  // the house. Full names are always available in the fixed information panel.
  std::stable_sort(nodes.begin(),nodes.end(),[&](const Node& a,const Node& b){
    const auto rank=[&](const Node& n){return n.selected?0:n.current?1:2;};
    return rank(a)<rank(b);
  });
  const int lh=renderer.getLineHeight(UI_HINT_FONT_ID);
  for(const auto& node:nodes) {
    ++stats.rooms;
    const int width=std::min(112,std::max(44,renderer.getTextWidth(UI_HINT_FONT_ID,node.place->label)+8));
    const auto lines=renderer.wrappedText(UI_HINT_FONT_ID,node.place->label,width-8,2);
    const int height=int(lines.size())*lh+6;
    Rect box;
    if(!labelBox(node.p,width,height,canvas,occupied,box,node.selected || node.current))continue;
    occupied.push_back({box.x-2,box.y-2,box.w+4,box.h+4});++stats.labels;
    line(node.p,{std::clamp(node.p.x,box.x,box.x+box.w-1),std::clamp(node.p.y,box.y,box.y+box.h-1)},1);
    renderer.fillRect(box.x,box.y,box.w,box.h,!node.selected?false:true);
    renderer.drawRect(box.x,box.y,box.w,box.h,1,true);
    int y=box.y+3;
    for(const auto& wrapped:lines){
      const auto text=renderer.truncatedText(UI_HINT_FONT_ID,wrapped.c_str(),box.w-8);
      renderer.drawText(UI_HINT_FONT_ID,box.x+(box.w-renderer.getTextWidth(UI_HINT_FONT_ID,text.c_str()))/2,y,text.c_str(),!node.selected);y+=lh;
    }
  }
  for(const auto& node:nodes){
    const auto p=node.p;
    renderer.fillRect(p.x-6,p.y-6,13,13,node.current);
    renderer.drawRect(p.x-6,p.y-6,13,13,node.selected?2:1,true);
    if(node.selected)renderer.drawRect(p.x-9,p.y-9,19,19,1,true);
  }
  return stats;
}
template<class Renderer>
PlotStats drawPlot(Renderer& renderer,const ExplorationMap& map,int selected,bool zoomed,Rect canvas) {
#if FREEINK_DEVICE_X4CLASSIC || PAPERIO_ZORK_EXTERNAL_DATA
  if(zork1atlas::schematic())return drawSchematicPlot(renderer,map,selected,zoomed,canvas);
#endif
  return drawLegacyPlot(renderer,map,selected,zoomed,canvas);
}

}
