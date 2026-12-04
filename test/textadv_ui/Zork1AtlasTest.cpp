#include "../../src/activities/games/textadv/ZorkMapNavigation.h"
#include "../../src/activities/games/textadv/Zork1Atlas.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <set>

int main() {
  using namespace textadv_ui::zork1atlas;
  static_assert(PlaceCount == 110, "All rooms of the shipped story need atlas anchors");
  std::set<uint16_t> ids;
  unsigned counts[4]{};
  for (const auto& room : Places) {
    assert(room.id && ids.insert(room.id).second);
    assert(room.area < 4 && room.label && room.label[0]);
    // All labels are Russian; a missing translation must not quietly fall back
    // to the English source spelling in this hand-curated atlas.
    assert(static_cast<unsigned char>(room.label[0]) >= 0xc0);
    assert(find(room.id) == &room);
    const auto box = bounds(room.area);
    assert(room.x > box.left && room.x < box.right && room.y > box.top && room.y < box.bottom);
    ++counts[room.area];
    for (const auto& other : Places) {
      if (other.id <= room.id || other.area != room.area) continue;
      const int dx = room.x - other.x, dy = room.y - other.y;
      // PDF room centres must remain distinct and farther apart than a source
      // marker's diameter. Labels are collision-managed by the viewport.
      assert(dx * dx + dy * dy > 30 * 30);
    }
  }
  assert(counts[Surface] == 20 && counts[Underground] == 58 && counts[Maze] == 19 && counts[CoalMine] == 13);
  assert(!find(0) && !find(65535));

  const auto west = find(64), north = find(137), south = find(209), east = find(85);
  assert(west->area == Surface && north->area == Surface && south->area == Surface && east->area == Surface);
  assert(north->y < west->y && south->y > west->y && west->x < east->x);
  for (uint16_t inside : {uint16_t(27), uint16_t(187), uint16_t(75)}) {
    const auto room = find(inside);
    assert(room->x > HouseBounds.left && room->x < HouseBounds.right);
    assert(room->y > HouseBounds.top && room->y < HouseBounds.bottom);
  }
  assert(west->x < HouseBounds.left && east->x > HouseBounds.right);
  assert(north->y < HouseBounds.top && south->y > HouseBounds.bottom);
  // Repeated room names have stable, explicitly distinct positions.
  assert(find(87)->x == 157 && find(32)->x == 677 && find(167)->x == 805 && find(221)->y == 745);
  assert(find(104)->area == Maze && find(193)->area == Maze && find(170)->area == Maze);
  assert(find(173)->area == CoalMine && find(90)->y < find(173)->y);
  assert(find(16)->y < find(72)->y && find(72)->y < find(156)->y);
  // Even a fully explored journal cannot select the opposite physical layer.
  textadv_ui::ExplorationMap journal;
  for(const auto& place:Places)journal.rooms.push_back({place.id,place.x,place.y,place.label});
  for(const auto& here:Places){
    journal.current=here.id;
    int selected=journal.index(here.id);
    const auto order=textadv_ui::zorkmapnav::selectionOrder(journal);
    assert(!order.empty());
    for(int i:order)assert((find(journal.rooms[i].id)->area==Surface)==(here.area==Surface));
    for(int delta:{-1,1}){
      for(size_t step=0;step<journal.rooms.size()*2;++step){
        selected=textadv_ui::zorkmapnav::nextSelection(journal,selected,delta);
        assert(textadv_ui::zorkmapnav::sameLayer(journal.current,journal.rooms[selected].id));
        const int area=textadv_ui::zorkmapnav::nextArea(journal,selected,delta);
        assert(area>=0 && textadv_ui::zorkmapnav::sameLayer(journal.current,journal.rooms[area].id));
        assert(journal.current==here.id); // browsing never moves the player
      }
    }
  }
  // Only real movement back upstairs changes the layer visible to the picker.
  journal.current=33;assert(!textadv_ui::zorkmapnav::sameLayer(journal.current,75));
  const auto remembered=journal.rooms.size();
  journal.current=75;assert(textadv_ui::zorkmapnav::sameLayer(journal.current,238));
  assert(!textadv_ui::zorkmapnav::sameLayer(journal.current,33));
  assert(journal.rooms.size()==remembered);
  assert(StoryRelease == 119 && StoryChecksum == 48964 && std::strcmp(StorySerial, "880429") == 0);
}
