#pragma once
#include "ExplorationMap.h"
#include <algorithm>
#include <cstdint>

namespace textadv_ui::zork2travel {
// Exact shipped story: Zork II release 63 / 860811 / checksum 17554.
// Only reliability flags are inspected; no unexplored exits are disclosed.
struct State {
  bool supported=false;
  uint16_t room=0,spell=0,deaths=0,balloonLocation=0;
  bool carouselStopped=false,mazeSolved=false,dead=false;
};
template<class VM> State inspect(const VM& vm) {
  State state;
  state.supported=vm.matchesStory(63,"860811",17554);
  if(!state.supported)return state;
  state.room=vm.currentRoomId();
  state.carouselStopped=vm.storyGlobal(6)!=0;
  state.mazeSolved=vm.storyGlobal(13)!=0;
  state.spell=vm.storyGlobal(95);
  state.dead=vm.storyGlobal(102)!=0;
  state.deaths=vm.storyGlobal(106);
  state.balloonLocation=vm.storyGlobal(146);
  return state;
}
inline bool angled(uint16_t room) {
  switch(room){case 185:case 121:case 142:case 242:case 19:
    case 202:case 226:case 75:case 95:return true;default:return false;}
}
// Known invariant targets in rooms whose exit routines can substitute a random
// direction. This validates observed edges, and never inserts an unvisited one.
inline bool canonicalExit(uint16_t from,uint16_t to,int direction) {
  if(direction<0 || direction>=12)return false;
  if(from==144){
    // N,S,W,E,NE,NW,SE,SW: CAROUSEL-ROOM's physical passages.
    static constexpr uint16_t targets[]={30,159,207,218,212,172,238,206};
    return direction<8 && to==targets[direction];
  }
  if(from==187)return (direction==3 && to==87) || ((direction==6 || direction==11) && to==190);
  if(!angled(from))return true;
  switch(from){
    case 185:return direction==6 && to==19;
    case 121:return (direction==1 && to==19)||(direction==6 && to==202)||(direction==7 && to==242);
    case 142:return direction==7 && to==19;
    case 242:return (direction==4 && to==121)||(direction==6 && to==75)||(direction==3 && to==19);
    case 19:{
      static constexpr uint16_t targets[]={121,75,242,202,142,185,95,226,240,162};
      return direction<10 && to==targets[direction];
    }
    case 202:return (direction==2 && to==19)||(direction==5 && to==121)||(direction==7 && to==75);
    case 226:return direction==4 && to==19;
    case 75:return (direction==0 && to==19)||(direction==5 && to==242)||(direction==4 && to==202);
    case 95:return direction==5 && to==19;
  }
  return false;
}
inline bool stableRoomDirection(const State& state,uint16_t from,int direction) {
  if(from==144)return state.carouselStopped && direction<8;
  if(from==187)return !state.carouselStopped && (direction==3 || direction==6 || direction==11);
  if(angled(from) && !state.mazeSolved)return from==19 && direction==8;
  return true;
}
inline bool randomSpell(uint16_t spell){return spell==3 || spell==7;}
inline bool reliable(const State& before,const State& after,int direction) {
  if(!before.supported && !after.supported)return true;
  if(!before.supported || !after.supported || direction<0 || direction>=12)return false;
  // A death/forced flight can happen after the command's ordinary movement.
  if(before.dead || after.dead || before.deaths!=after.deaths ||
     randomSpell(before.spell) || randomSpell(after.spell))return false;
  // Balloon timers run after commands too. Its drift is not a directional walk.
  if(before.balloonLocation!=after.balloonLocation &&
     before.room==before.balloonLocation && after.room==after.balloonLocation)return false;
  return stableRoomDirection(before,before.room,direction) &&
         stableRoomDirection(after,before.room,direction) &&
         canonicalExit(before.room,after.room,direction);
}
inline void prune(ExplorationMap& map,const State& state) {
  if(!state.supported)return;
  map.exits.erase(std::remove_if(map.exits.begin(),map.exits.end(),[&](const ExplorationMap::Exit& exit){
    return !stableRoomDirection(state,exit.from,exit.direction) ||
           !canonicalExit(exit.from,exit.to,exit.direction);
  }),map.exits.end());
  for(auto& room:map.rooms){
    for(int direction=0;direction<12;++direction)
      if(!stableRoomDirection(state,room.id,direction))room.describedExits &= ~(1u<<direction);
  }
}
}
