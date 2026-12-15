#include "../../src/activities/games/textadv/ExplorationMap.h"
#include <cassert>
#include "../../src/activities/games/textadv/DescribedMapExits.h"
int main() {
  using textadv_ui::ExplorationMap;
  ExplorationMap m;
  m.observe(1,"К западу от дома");
  m.observe(2,"К северу от дома",0);
  m.observe(1,"К западу от дома",1);
  assert(m.rooms.size()==2 && m.exits.size()==2 && m.current==1);
  m.observe(1,"К западу от дома",2); // failed move
  assert(m.exits.size()==2);
  m.observe(3,"Лабиринт",3);m.observe(4,"Лабиринт",2);
  assert(m.rooms.size()==4 && m.rooms[2].id!=m.rooms[3].id);
  assert(m.rooms[3].x!=m.rooms[0].x || m.rooms[3].y!=m.rooms[0].y);
  assert(textadv_ui::describedMapExits("Проход ведёт на северо-восток и на запад.")==((1u<<4)|(1u<<2)));
  assert(textadv_ui::describedMapExits("На севере нет прохода.")==0);
  assert(textadv_ui::describedMapExits("> открыть дверь на север\nТакой двери здесь нет.")==0);
  assert(textadv_ui::describedMapExits("Ветер дует с севера.")==0);
  assert(textadv_ui::describedMapExits("Широкий проход ведёт на восток, а ход уходит вверх.")==((1u<<3)|(1u<<8)));
  // Old journals remain readable after adding description hints.
  std::vector<uint8_t> v1={1,0,1,0,1,0,0,0,1,0,0,0,0,0,1,0,'A'};
  ExplorationMap old;assert(old.decode(v1) && old.rooms[0].describedExits==0);
  m.rooms[0].describedExits=(1u<<0)|(1u<<4);
  auto saved=m.encode(); ExplorationMap copy;
  assert(copy.decode(saved) && copy.encode()==saved);
  copy.observe(7,"Подвал"); // non-directional move or restore never invents exit
  assert(copy.exits.size()==m.exits.size());
  for(size_t n=0;n<saved.size();++n) {
    auto bad=saved; bad.resize(n); auto before=copy.encode();
    assert(!copy.decode(bad) && copy.encode()==before);
  }
  auto bad=saved;bad.push_back(0);assert(!copy.decode(bad));
  assert(ExplorationMap::direction("north")==0);
  assert(ExplorationMap::direction("n")==0);
  assert(ExplorationMap::direction("north then east")==-1);
  assert(ExplorationMap::direction("look")==-1);
  for(int i=5;i<300;++i) m.observe(i,"Место",i%12);
  ExplorationMap large;assert(large.decode(m.encode()));
}
