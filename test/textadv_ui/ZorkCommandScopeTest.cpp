#include "activities/games/textadv/ZorkCommandScope.h"
#include "activities/games/textadv/ZorkCommandActions.h"
#include "activities/games/textadv/TextAdventureCommands.h"
#include "activities/games/textadv/ZorkCommandVocabulary.h"
#include <ArduinoJson.h>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
using namespace textadv_ui;
struct Game {
  textadv::ZMachine vm;
  std::map<std::string,std::string> labels;
  Game(){
    std::ifstream f(TEXTADV_VOCAB_STORY_PATH,std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(f),{}};assert(vm.load(std::move(bytes)));
    std::ifstream localeFile(TEXTADV_VOCAB_LOCALE_PATH);JsonDocument locale;assert(!deserializeJson(locale,localeFile));
    std::map<uint32_t,std::string> translations;
    for(JsonPairConst p:locale["strings"].as<JsonObjectConst>())translations.emplace(std::stoul(p.key().c_str()),p.value().as<std::string>());
    for(JsonPairConst p:locale["commands"].as<JsonObjectConst>())labels.emplace(p.key().c_str(),p.value().as<std::string>());
    correctZorkCommandLabels(labels);zorkcommands::labels(labels);vm.setTranslations(std::move(translations));vm.setEchoInput(false);settle();
  }
  std::string settle(){unsigned ticks=0;while(vm.run(2000)==textadv::ZMachine::State::Running)assert(++ticks<20000);assert(vm.state()==textadv::ZMachine::State::Input);return vm.takeOutput();}
  std::string run(const std::string& command){assert(vm.submit(command));return settle();}
  zorkscope::Scope scope(){return zorkscope::currentScope(vm);}
  bool has(uint16_t id){for(const auto& w:scope().words)if(w.id==id)return true;return false;}
  zorkscope::Word word(uint16_t id){for(const auto& w:scope().words)if(w.id==id)return w;assert(false);return {};}
};
// Test-only fixture: change HERE and room lighting inside a valid snapshot,
// without adding mutation hooks to the production interpreter. This verifies
// all 110 location tables, independent of a walkthrough's visitation order.
static void inspectEveryRoom(Game& g){
  const auto initial=g.vm.snapshot();
  const auto get=[&](size_t at){return uint32_t(initial[at])<<24|uint32_t(initial[at+1])<<16|uint32_t(initial[at+2])<<8|initial[at+3];};
  size_t pos=56;const auto stack=get(pos);pos+=4+stack*4;const auto frames=get(pos);pos+=4;
  for(unsigned i=0;i<frames;++i){const auto locals=get(pos+16);pos+=20+locals*4;}
  const size_t memory=pos;
  const size_t globals=(size_t(initial[memory+12])<<8)|initial[memory+13];
  const size_t objects=((size_t(initial[memory+10])<<8)|initial[memory+11])+62;
  size_t largest=0;
  for(const auto& room:zork1atlas::Places){
    auto state=initial;
    state[memory+globals]=uint8_t(room.id>>8);state[memory+globals+1]=uint8_t(room.id);
    state[memory+objects+(room.id-1)*9+2]|=0x10; // ONBIT19: light the fixture room.
    uint32_t hash=2166136261u;for(size_t i=0;i<state.size()-4;++i)hash=(hash^state[i])*16777619u;
    for(int i=0;i<4;++i)state[state.size()-4+i]=uint8_t(hash>>(24-i*8));
    assert(g.vm.restore(state));const auto scope=g.scope();assert(scope.lit);
    largest=std::max(largest,scope.words.size());
    for(const auto& word:scope.words){
      if(word.id){
        assert(!g.vm.objectFlag(word.id,zorkscope::Invisible));
        assert(!word.label.empty() && static_cast<unsigned char>(word.label.front())>=0x80);
      } else {
        if(!g.labels.count(word.word))std::cerr<<"Missing pseudo noun "<<room.id<<" "<<word.word<<'\n';
        assert(g.labels.count(word.word));
      }
    }
  }
  assert(g.vm.restore(initial));
  std::cout<<"All 110 location scopes checked; largest initial object list "<<largest<<'\n';
}
int main(){
  // The exact screenshot regression: long object cards need a grammar link.
  Game treasure;
  for(const char* command:{"north","north","up","take egg","down","south","east","open window","in","west","open case"})treasure.run(command);
  assert(treasure.vm.currentRoomId()==75 && treasure.vm.objectParent(105)==44);
  const auto eggState=treasure.vm.snapshot();
  auto egg=treasure.word(105), cabinet=treasure.word(197);
  std::string deposit="put";
  zorkcommands::appendObject(deposit,egg.word);
  assert(deposit=="put birds egg in" && zorkcommands::awaitingObject(deposit));
  zorkcommands::appendObject(deposit,cabinet.word);
  assert(deposit=="put birds egg in trophy case" && !zorkcommands::awaitingObject(deposit));
  treasure.labels.emplace(egg.word,egg.label);treasure.labels.emplace(cabinet.word,cabinet.label);
  std::string russianRoundTrip;
  assert(toStoryCommand(displayCommand(deposit,treasure.labels),treasure.labels,russianRoundTrip));
  assert(russianRoundTrip==deposit);
  const int beforeDeposit=treasure.vm.currentScore();
  treasure.run(deposit);assert(treasure.vm.objectParent(105)==197);
  assert(treasure.vm.currentScore()>beforeDeposit);
  const int awarded=treasure.vm.currentScore();treasure.run("look");assert(treasure.vm.currentScore()==awarded);
  const auto scoreReply=treasure.run("score");
  assert(scoreReply.find("350")!=std::string::npos && scoreReply.find("звание")!=std::string::npos);
  assert(treasure.vm.restore(eggState));treasure.run("put egg in case");assert(treasure.vm.objectParent(105)==197);
  // Every two-object action uses the syntax of this story, regardless of spaces
  // in either card. Explicit links replace suggestions rather than accumulate.
  for(const auto& rule:std::vector<std::pair<std::string,std::string>>{
      {"put","in"},{"give","to"},{"tie","to"},{"attack","with"},{"unlock","with"},
      {"lock","with"},{"turn","with"},{"dig","with"},{"inflate","with"},{"plug","with"},
      {"cut","with"},{"burn","with"},{"break","with"},{"light","with"},{"fill","with"},
      {"turn on","with"},{"throw","at"},{"pour","in"},{"squeeze","on"}}){
    std::string command=rule.first;
    zorkcommands::appendObject(command,"birds egg");
    zorkcommands::appendObject(command,"trophy case");
    assert(command==rule.first+" birds egg "+rule.second+" trophy case");
  }
  for(const char* link:{"in","on","under","behind"}){
    std::string command="put";zorkcommands::appendObject(command,"birds egg");
    zorkcommands::appendObject(command,link);zorkcommands::appendObject(command,"trophy case");
    assert(command==std::string("put birds egg ")+link+" trophy case");
  }
  Game g;inspectEveryRoom(g);
  for(const auto& n:zorkscope::Nouns){std::istringstream in(n.word);std::string word;while(in>>word){if(!g.vm.knowsWord(word))std::cerr<<"Unknown lexeme "<<n.id<<" "<<word<<'\n';assert(g.vm.knowsWord(word));}}
  for(const auto& a:zorkcommands::Actions){std::istringstream in(a.word);std::string word;while(in>>word){if(!g.vm.knowsWord(word))std::cerr<<"Unknown action "<<word<<'\n';assert(g.vm.knowsWord(word));}}
  assert(g.scope().lit && g.has(230) && g.scope().words.size()<10);
  assert(!g.has(55) && !g.has(192) && !g.has(240));
  g.run("open mailbox");const auto opened=g.scope().words.size();assert(opened>4);
  g.run("take leaflet");assert(g.scope().words.size()==opened);
  g.run("north");assert(!g.has(230));
  for(auto cmd:{"east","open window","in"})g.run(cmd);
  assert(g.vm.currentRoomId()==27 && g.has(99) && g.has(138));
  assert(!g.has(14) && !g.has(217)); // Opaque closed sack hides food and garlic.
  g.run("open sack");assert(g.has(14) && g.has(217));
  g.run("close sack");assert(!g.has(14) && !g.has(217));
  g.run("take sack");assert(g.word(99).carried);
  g.run("open sack");assert(g.word(14).carried && g.word(217).carried);
  g.run("west");assert(g.has(55) && !g.has(240)); // NDESCBIT rug is visible; trapdoor is hidden.
  auto rug=g.word(55);g.labels.emplace(rug.word,rug.label);
  std::string translated;assert(toStoryCommand("Сдвинуть "+rug.label,g.labels,translated));g.run(translated);
  assert(g.has(240));
  g.run("take sword");assert(g.has(146) && g.word(227).carried);
  g.run("take lamp");assert(g.word(146).carried && g.word(227).carried && g.has(55));
  auto state=g.vm.snapshot();
  for(auto cmd:{"open trap door","down"})g.run(cmd);
  assert(!g.scope().lit && g.has(146) && !g.has(55));
  // In darkness only possessions are offered, never unseen room contents.
  for(const auto& w:g.scope().words)assert(w.carried);
  g.run("turn on lamp");assert(g.scope().lit);
  g.run("north");assert(g.vm.currentRoomId()==127 && g.has(150));
  auto troll=g.word(150),sword=g.word(227);g.labels.emplace(troll.word,troll.label);g.labels.emplace(sword.word,sword.label);
  assert(toStoryCommand("Ударить "+troll.label+" с помощью "+sword.label,g.labels,translated));
  assert(translated.find("attack ")==0 && translated.find(" with ")!=std::string::npos);
  std::string assembled="attack";
  zorkcommands::appendObject(assembled,troll.word);
  assert(assembled=="attack "+troll.word+" with");
  zorkcommands::appendObject(assembled,sword.word);
  assert(assembled=="attack "+troll.word+" with "+sword.word);
  const auto reply=g.run(assembled);assert(!reply.empty());
  assert(g.vm.restore(state));assert(g.vm.currentRoomId()==75 && !g.has(150) && g.word(227).carried && g.has(240));
  // All grammar links and all 13 directions exist in the actual dictionary.
  for(const auto& l:zorkcommands::Links)assert(g.vm.knowsWord(l.word));
  for(const char* d:{"north","south","west","east","northeast","northwest","southeast","southwest","up","down","in","out","land"})assert(g.vm.knowsWord(d));
  std::cout<<"PASS live scope, closed/open containers, inventory, rug reveal, darkness, restored state, Russian attack+weapon and full command lexemes\n";
}
