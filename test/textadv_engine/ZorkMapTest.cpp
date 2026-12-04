#include "activities/games/textadv/ExplorationMap.h"
#include "activities/games/textadv/Zork1Atlas.h"
#include "activities/games/textadv/engine/ZMachine.h"
#include <ArduinoJson.h>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using textadv::ZMachine;
using textadv_ui::ExplorationMap;

struct Journey {
  ZMachine machine;
  ExplorationMap map;
  uint32_t budget;
  uint32_t observedRestartGeneration = 0;
  explicit Journey(uint32_t slice) : budget(slice) {
    std::ifstream story(TEXTADV_MAP_STORY_PATH, std::ios::binary);
    assert(story);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(story), {}};
    // The atlas is bound to the precise shipped story, not another release's
    // object numbers. Check its complete room set against the V3 object table.
    const size_t objects=((size_t(bytes[10])<<8)|bytes[11])+62;
    size_t roomCount=0;
    for(uint16_t id=1;id<=255;++id){
      const size_t at=objects+9*(id-1)+4;
      assert(at<bytes.size());
      if(bytes[at]==39){assert(textadv_ui::zork1atlas::find(id));++roomCount;}
    }
    assert(roomCount==textadv_ui::zork1atlas::PlaceCount);
    assert(machine.load(std::move(bytes)));
    assert(machine.matchesStory(textadv_ui::zork1atlas::StoryRelease,textadv_ui::zork1atlas::StorySerial,textadv_ui::zork1atlas::StoryChecksum));
    assert(!machine.matchesStory(88,"840726",textadv_ui::zork1atlas::StoryChecksum));
    std::ifstream localeFile(TEXTADV_MAP_LOCALE_PATH);
    JsonDocument locale;
    assert(!deserializeJson(locale, localeFile));
    std::map<uint32_t, std::string> translations;
    for (JsonPairConst pair : locale["strings"].as<JsonObjectConst>()) {
      translations.emplace(std::stoul(pair.key().c_str()), pair.value().as<std::string>());
    }
    assert(translations.size() > 2000);
    machine.setTranslations(std::move(translations));
    machine.setEchoInput(false);
    settle();
    observe();
  }
  void settle() {
    unsigned slices = 0;
    while (machine.run(budget) == ZMachine::State::Running) assert(++slices < 500000);
    if (machine.state() == ZMachine::State::Error) std::cerr << machine.error() << '\n';
    assert(machine.state() == ZMachine::State::Input);
    machine.takeOutput();
  }
  void observe(int direction = -1) {
    if (observedRestartGeneration != machine.restartGeneration()) {
      map = {};
      direction = -1;
      observedRestartGeneration = machine.restartGeneration();
    }
    map.observe(machine.currentRoomId(), machine.statusLeft(), direction);
  }
  void command(const std::string& text) {
    assert(machine.submit(text));
    settle();
    observe(ExplorationMap::direction(text));
  }
};

static std::vector<uint8_t> explore(uint32_t budget) {
  Journey journey(budget);
  auto& map = journey.map;
  const auto home = journey.machine.currentRoomId();
  assert(home && journey.machine.statusLeft() == "К западу от дома");
  assert(map.rooms.size() == 1 && map.exits.empty());
  const auto initialState = journey.machine.snapshot();
  const auto initialMap = map.encode();

  journey.command("n");
  const auto north = map.current;
  assert(north != home && map.rooms.size() == 2 && map.exits.size() == 1);
  assert(map.exits[0].from == home && map.exits[0].to == north && map.exits[0].direction == 0);
  // Going south from North of House is blocked by the wall, rather than the
  // inverse of the move just made. Never infer an untraversed reverse exit.
  journey.command("s");
  assert(map.current == north && map.rooms.size() == 2 && map.exits.size() == 1);
  journey.command("look");
  assert(map.current == north && map.exits.size() == 1);
  journey.command("n");
  journey.command("n");
  journey.command("e");
  const auto forest1 = map.current;
  const auto forestName = journey.machine.statusLeft();
  journey.command("e");
  const auto forest2 = map.current;
  assert(forest1 != forest2 && journey.machine.statusLeft() == forestName);
  assert(map.index(forest1) >= 0 && map.index(forest2) >= 0);
  journey.command("w");
  assert(map.current == forest1);
  journey.command("s");
  journey.command("w");
  assert(map.rooms.size() >= 7);
  for (const auto& room : map.rooms) {
    // Actual translated object names, not English labels or a pre-revealed map.
    assert(!room.name.empty() && static_cast<unsigned char>(room.name.front()) >= 0x80);
  }
  const auto explored = map.encode();
  ExplorationMap restoredMap;
  assert(restoredMap.decode(explored) && restoredMap.encode() == explored);

  // Restoring a matching VM/map pair rolls exploration back atomically. Observe
  // with no direction: restoration is not a newly discovered physical passage.
  assert(journey.machine.restore(initialState));
  assert(map.decode(initialMap));
  journey.observe();
  assert(map.current == home && map.encode() == initialMap);
  journey.command("n");
  assert(map.current == north && map.rooms.size() == 2 && map.exits.size() == 1);

  // Legacy saves may lack map data. Retaining an existing journal must likewise
  // never connect its last room to the restored position.
  assert(map.decode(explored));
  const auto exitsBeforeRestore = map.exits.size();
  assert(journey.machine.restore(initialState));
  journey.observe();
  assert(map.current == home && map.exits.size() == exitsBeforeRestore);

  // An in-story restart executes a VM opcode, bypassing the firmware menu.
  // Its epoch must change only after confirmation, then clear old exploration
  // at the next stable input prompt and retain only the initial Russian room.
  const auto epoch = journey.machine.restartGeneration();
  journey.command("restart");
  assert(journey.machine.restartGeneration() == epoch);
  assert(map.exits.size() == exitsBeforeRestore);
  journey.command("yes");
  assert(journey.machine.restartGeneration() > epoch);
  assert(map.current == home && map.encode() == initialMap);
  return explored;
}

int main() {
  // Slice boundaries must not become fictitious rooms/edges: one instruction
  // per run and normal 2000-instruction slices produce identical Russian maps.
  assert(explore(1) == explore(2000));
  std::cout << "PASS: real Russian Zork rooms, directed/blocked exits, duplicate names, save/restore, confirmed restart and run slicing\n";
}
