#include "../../src/activities/games/textadv/Zork2TravelPolicy.h"
#include <array>
#include <cassert>
#include <iostream>
namespace travel=textadv_ui::zork2travel;
struct VM {
  bool supported=true;
  uint16_t room=144;
  std::array<uint16_t,240> globals{};
  bool matchesStory(uint16_t release,const std::string& serial,uint16_t checksum)const{
    return supported && release==63 && serial=="860811" && checksum==17554;
  }
  uint16_t currentRoomId()const{return room;}
  uint16_t storyGlobal(unsigned i)const{return globals.at(i);}
};
int main(){
  VM vm;auto carousel=travel::inspect(vm),marble=carousel;marble.room=30;
  assert(!travel::reliable(carousel,marble,0));
  carousel.carouselStopped=marble.carouselStopped=true;
  assert(travel::reliable(carousel,marble,0));
  assert(!travel::reliable(carousel,marble,3));
  auto inbound=marble;inbound.room=144;
  assert(travel::reliable(marble,inbound,1));
  inbound.carouselStopped=false;marble.carouselStopped=false;
  assert(travel::reliable(marble,inbound,1)); // Incoming passage stays physical.
  auto low=carousel;low.room=187;auto machine=low;machine.room=87;
  assert(!travel::reliable(low,machine,3));
  low.carouselStopped=machine.carouselStopped=false;
  assert(travel::reliable(low,machine,3));
  machine.room=190;assert(travel::reliable(low,machine,6));
  assert(travel::reliable(low,machine,11));
  assert(!travel::reliable(low,machine,0));
  auto ordinary=low;ordinary.room=51;auto target=ordinary;target.room=53;
  assert(travel::reliable(ordinary,target,1));
  for(unsigned spell:{3u,7u}){
    ordinary.spell=spell;assert(!travel::reliable(ordinary,target,1));ordinary.spell=0;
    target.spell=spell;assert(!travel::reliable(ordinary,target,1));target.spell=0;
  }
  ++target.deaths;assert(!travel::reliable(ordinary,target,1));--target.deaths;
  target.dead=true;assert(!travel::reliable(ordinary,target,1));target.dead=false;
  ordinary.balloonLocation=ordinary.room;target.balloonLocation=target.room;
  assert(!travel::reliable(ordinary,target,1));
  ordinary.balloonLocation=target.balloonLocation=0;
  auto maze=ordinary;maze.room=19;target.room=240;
  assert(travel::reliable(maze,target,8));
  target.room=121;assert(!travel::reliable(maze,target,0));
  maze.mazeSolved=target.mazeSolved=true;assert(travel::reliable(maze,target,0));
  target.room=75;assert(!travel::reliable(maze,target,0));
  textadv_ui::ExplorationMap map;
  map.rooms={{144,0,0,"Карусель",4095},{30,0,-1,"Мраморный зал"},{218,1,0,"Сад"}};
  map.current=218;map.exits={{144,30,0},{144,218,0},{30,144,1}};
  travel::prune(map,carousel);assert(map.exits.size()==2);
  carousel.carouselStopped=false;travel::prune(map,carousel);
  assert(map.exits.size()==1 && map.exits[0].from==30);
  assert(map.rooms[0].describedExits==0);
  assert(map.current==218 && map.rooms.size()==3); // Only routes removed.
  VM unsupported;unsupported.supported=false;const auto other=travel::inspect(unsupported);
  assert(travel::reliable(other,other,0));
  std::cout<<"Zork II carousel/magnet/maze/random spells/deaths and old-edge pruning: PASS\n";
}
