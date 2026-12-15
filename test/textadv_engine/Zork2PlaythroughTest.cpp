#include "activities/games/textadv/engine/ZMachine.h"
#include "activities/games/textadv/TextAdventureCommands.h"
#include "activities/games/textadv/Zork2TravelPolicy.h"
#include <ArduinoJson.h>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
using VM=textadv::ZMachine;
static std::map<std::string,std::string> labels;
static unsigned rejectedCarouselMoves=0;
static void settle(VM& vm) {
  for(unsigned i=0;i<2000;++i) {
    if(vm.run(2000)!=VM::State::Running) {
      if(vm.state()!=VM::State::Input) std::cerr<<vm.error()<<"\n"<<vm.takeOutput();
      assert(vm.state()==VM::State::Input);return;
    }
  }
  assert(false && "story did not reach prompt");
}
static std::string command(VM& vm,const std::string& input) {
  const auto displayed=textadv_ui::displayCommand(input,labels);
  std::string actual;
  assert(textadv_ui::toStoryCommand(displayed,labels,actual));
  if(actual!=input) std::cerr<<"Command roundtrip: "<<input<<" -> "<<displayed<<" -> "<<actual<<"\n";
  actual=textadv_ui::quotedSpeech(std::move(actual));
  const auto before=textadv_ui::zork2travel::inspect(vm);
  const int direction=textadv_ui::ExplorationMap::direction(actual);
  assert(vm.submit(actual));settle(vm);auto out=vm.takeOutput();
  const auto after=textadv_ui::zork2travel::inspect(vm);
  if(direction>=0 && before.room==144 && !before.carouselStopped){
    assert(!textadv_ui::zork2travel::reliable(before,after,direction));
    ++rejectedCarouselMoves;
  }
  std::cerr<<"> "<<input<<" ["<<vm.statusLeft()<<"]\n";
  assert(out.find("FATAL")==std::string::npos);
  assert(out.find("Unsupported opcode")==std::string::npos);
  return out;
}
static uint16_t roomId(const std::string& name) {
  static const std::map<std::string,uint16_t> ids={{"Inside the Barrow",51},{"Gazebo",16},
    {"Shallow Ford",53},{"Path Near Stream",212},{"Carousel Room",144},{"Riddle Room",238},
    {"Circular Room",119},{"Top of Well",8},{"Tea Room",190},{"Posts Room",122},
    {"Pool Room",82},{"Low Room",187},{"Machine Room",87},{"Dingy Closet",54},{"Cage",106}};
  return ids.at(name);
}
static void room(VM& vm,const std::string& name) {
  if(vm.currentRoomId()!=roomId(name)) std::cerr<<"Expected "<<name<<", got "<<vm.statusLeft()<<"\n";
  assert(vm.currentRoomId()==roomId(name));
}
static unsigned moves(const VM& vm) {
  const auto s=vm.statusRight();return unsigned(std::stoul(s.substr(s.find("Moves:")+6)));
}
int main(int argc,char**argv) {
  assert(argc==2 || argc==3);std::ifstream file(argv[1],std::ios::binary);
  std::vector<uint8_t> story{std::istreambuf_iterator<char>(file),{}};
  VM vm;assert(vm.load(story));
  if(argc==3) {
    std::ifstream localeFile(argv[2]);assert(localeFile);
    JsonDocument locale;assert(!deserializeJson(locale,localeFile));
    std::map<uint32_t,std::string> translations;
    for(JsonPairConst entry:locale["strings"].as<JsonObjectConst>())
      translations.emplace(std::stoul(entry.key().c_str()),entry.value().as<std::string>());
    assert(translations.size()>1000);vm.setTranslations(std::move(translations));
    for(JsonPairConst entry:locale["commands"].as<JsonObjectConst>())
      labels.emplace(entry.key().c_str(),entry.value().as<std::string>());
    assert(labels.size()>100);
  }
  settle(vm);const auto introduction=vm.takeOutput();
  if(argc==3) {
    assert(introduction.find("Зорк")!=std::string::npos || introduction.find("ЗОРК")!=std::string::npos);
    assert(introduction.find("You are inside an ancient barrow")==std::string::npos);
    assert(introduction.find("The Wizard of Frobozz")==std::string::npos);
  }
  room(vm,"Inside the Barrow");
  const auto initial=vm.snapshot();assert(vm.currentScore()==0);
  command(vm,"take lamp");command(vm,"turn on lamp");
  for(auto c:{"south","south","south","southwest","south","southeast","in"})command(vm,c);
  room(vm,"Gazebo");command(vm,"take teapot");
  for(auto c:{"out","north","northeast"})command(vm,c);
  room(vm,"Shallow Ford");command(vm,"fill teapot with water");
  command(vm,"south");command(vm,"southwest");
  room(vm,"Path Near Stream");command(vm,"southwest");
  // The carousel intentionally randomizes exits. Return by the corresponding
  // physical connection instead of editing story globals or its random state.
  const std::map<uint16_t,std::string> back={{30,"south"},{212,"southwest"},
    {218,"west"},{159,"north"},{206,"northeast"},{207,"east"},{172,"southeast"}};
  for(unsigned tries=0;vm.currentRoomId()!=238 && tries<64;++tries) {
    room(vm,"Carousel Room");command(vm,"southeast");
    if(vm.currentRoomId()==238)break;
    auto it=back.find(vm.currentRoomId());assert(it!=back.end());command(vm,it->second);
  }
  room(vm,"Riddle Room");command(vm,"answer well");command(vm,"east");command(vm,"east");room(vm,"Circular Room");
  command(vm,"enter bucket");command(vm,"pour water into bucket");room(vm,"Top of Well");
  command(vm,"exit");command(vm,"east");room(vm,"Tea Room");
  const auto tea=vm.snapshot();const auto teaMoves=moves(vm);
  command(vm,"take red cake");command(vm,"take blue cake");command(vm,"eat green cake");
  room(vm,"Posts Room");command(vm,"east");room(vm,"Pool Room");
  command(vm,"throw red cake into pool");command(vm,"take candy");
  assert(vm.objectParent(131)==40);
  command(vm,"west");command(vm,"eat blue cake");room(vm,"Tea Room");
  // Restore through the supported save interface: inventory, room, parser and
  // native move count must all return to the same playable checkpoint.
  assert(vm.restore(tea));room(vm,"Tea Room");assert(moves(vm)==teaMoves);
  command(vm,"northwest");room(vm,"Low Room");
  command(vm,"robot, east");assert(vm.objectParent(98)==87);
  command(vm,"east");room(vm,"Machine Room");
  command(vm,"robot, push triangular button");command(vm,"robot, south");
  assert(vm.objectParent(98)==54);
  command(vm,"south");room(vm,"Dingy Closet");
  command(vm,"take sphere");room(vm,"Cage");
  command(vm,"robot, lift cage");room(vm,"Dingy Closet");
  command(vm,"take sphere");
  command(vm,"inventory");assert(vm.objectParent(29)==40);
  const auto rescued=vm.snapshot();const auto rescuedMoves=moves(vm);
  command(vm,"north");room(vm,"Machine Room");
  assert(vm.restore(rescued));room(vm,"Dingy Closet");assert(moves(vm)==rescuedMoves);
  command(vm,"inventory");assert(vm.objectParent(29)==40);
  assert(vm.restore(initial));room(vm,"Inside the Barrow");assert(moves(vm)==0);
  command(vm,"take sphere");assert(vm.objectParent(29)==54);
  assert(rejectedCarouselMoves>0);
  std::cout<<"PASS: native Zork II route, random carousel moves excluded from map, riddle, well, tea checkpoint, robot actor grammar, cage rescue, inventory scope and save restoration\n";
}
