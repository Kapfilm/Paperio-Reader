#pragma once
#include "AtlasViewport.h"
#include "ExplorationMap.h"
#include "Zork1Atlas.h"
#include "ZorkMapRoutes.h"
#include "UiFonts.h"
#include <algorithm>
#include <string>
#include <vector>

namespace textadv_ui::atlasview {
struct PlotStats { int rooms=0,labels=0; };
// Shared by the firmware and the host visual regression renderer.
template<class Renderer>
PlotStats drawPlot(Renderer& renderer,const ExplorationMap& map,int selected,bool zoomed,Rect canvas) {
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
    const std::string title=b.x-a.x<150?"ДОМ":"БЕЛЫЙ ДОМ";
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
      exterior(64,137,{{253,497},{253,402},{318,337},{421,337}}) ||
      exterior(137,85,{{421,337},{524,337},{589,402},{589,497}}) ||
      exterior(85,209,{{589,497},{589,592},{524,657},{421,657}}) ||
      exterior(209,64,{{421,657},{318,657},{253,592},{253,497}});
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
}
