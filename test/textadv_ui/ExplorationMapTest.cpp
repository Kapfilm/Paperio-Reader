#include "../../src/activities/games/textadv/ExplorationMap.h"
#include <cassert>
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
