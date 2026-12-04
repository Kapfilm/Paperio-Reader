#pragma once
#include "ExplorationMap.h"
#include "Zork1Atlas.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
namespace textadv_ui::zorkmapnav {
// The atlas is a view of the player's current physical layer, not a way to
// jump between the surface and the dungeon by selecting an old visited room.
inline bool sameLayer(uint16_t current,uint16_t candidate) {
  const auto* here=zork1atlas::find(current);
  const auto* there=zork1atlas::find(candidate);
  return here && there && (here->area==zork1atlas::Surface)==(there->area==zork1atlas::Surface);
}
inline int validSelection(const ExplorationMap& map,int selected) {
  if(selected>=0 && selected<int(map.rooms.size()) && sameLayer(map.current,map.rooms[selected].id))return selected;
  const int current=map.index(map.current);
  return current>=0 && zork1atlas::find(map.current)?current:-1;
}
inline std::vector<int> selectionOrder(const ExplorationMap& map,int selected=-1) {
  std::vector<int> order;
  selected=validSelection(map,selected);
  if(selected<0)return order;
  const auto area=zork1atlas::find(map.rooms[selected].id)->area;
  for(size_t i=0;i<map.rooms.size();++i){
    const auto* place=zork1atlas::find(map.rooms[i].id);
    if(place && place->area==area && sameLayer(map.current,place->id))order.push_back(int(i));
  }
  std::stable_sort(order.begin(),order.end(),[&](int a,int b){
    const auto* x=zork1atlas::find(map.rooms[a].id);
    const auto* y=zork1atlas::find(map.rooms[b].id);
    if(x->y!=y->y)return x->y<y->y;
    if(x->x!=y->x)return x->x<y->x;
    return x->id<y->id;
  });
  return order;
}
inline int nextSelection(const ExplorationMap& map,int selected,int delta) {
  const int valid=validSelection(map,selected);
  if(valid<0)return selected;
  if(valid!=selected)return valid;
  const auto order=selectionOrder(map,selected);
  if(order.empty())return selected;
  auto found=std::find(order.begin(),order.end(),selected);
  if(found==order.end())return order.front();
  const int64_t index=found-order.begin();
  const auto next=std::clamp(index+int64_t(delta),int64_t{0},int64_t(order.size()-1));
  return order[static_cast<size_t>(next)];
}
inline int nextArea(const ExplorationMap& map,int selected,int delta) {
  const int valid=validSelection(map,selected);
  if(valid<0)return selected;
  if(valid!=selected)return valid;
  if(!delta)return selected;
  const auto* place=zork1atlas::find(map.rooms[selected].id);
  // The explicit area controls follow the printed scheme; side controls never
  // enter this list. A region is available only after at least one visit.
  constexpr std::array<uint8_t,5> areas{{0,1,2,4,3}};
  const auto position=std::find(areas.begin(),areas.end(),place->area);
  if(position==areas.end())return selected;
  const int direction=delta<0?-1:1;
  for(int at=int(position-areas.begin())+direction;at>=0 && at<int(areas.size());at+=direction){
    int candidate=-1;
    for(size_t i=0;i<map.rooms.size();++i){
      const auto* p=zork1atlas::find(map.rooms[i].id);
      if(p && p->area==areas[at] && sameLayer(map.current,p->id)){candidate=int(i);break;}
    }
    if(candidate<0)continue;
    // Returning to the player's region highlights the real location. In other
    // regions use the first room in map reading order, not discovery order.
    const int current=map.index(map.current);
    if(current>=0 && zork1atlas::find(map.current)->area==areas[at])return current;
    const auto order=selectionOrder(map,candidate);
    if(!order.empty())return order.front();
  }
  return selected;
}
}
