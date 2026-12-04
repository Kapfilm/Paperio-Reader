#include "activities/games/textadv/TextAdventureVocabulary.h"
#include "activities/games/textadv/TextAdventureCommands.h"
#include "activities/games/textadv/ZorkCommandVocabulary.h"
#include "activities/games/textadv/engine/ZMachine.h"
#include <ArduinoJson.h>
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

using Words=std::vector<std::string>;
using Labels=std::map<std::string,std::string>;
using textadv_ui::observedWords;
static bool has(const Words& words,const Labels& labels,const std::string& label) {
  for(const auto& word:words){const auto found=labels.find(word);if(found!=labels.end() && textadv_ui::lower(found->second)==textadv_ui::lower(label))return true;}
  return false;
}
static void synthetic() {
  const Labels labels{{"lamp","фонарь"},{"lanter","фонарь"},{"lantern","фонарь"},
    {"sword","меч"},{"rope","верёвка"},{"diamond","алмаз"},{"mailbox","почтовый ящик"}};
  const auto knows=[&](const std::string& word){return labels.count(word)!=0;};
  auto words=observedWords("Здесь лежат фонарь, меч и верёвка.",labels,{},knows);
  assert(has(words,labels,"фонарь") && has(words,labels,"меч") && has(words,labels,"верёвка"));
  assert(std::count(words.begin(),words.end(),"lantern")==1);
  assert(!has(words,labels,"алмаз"));
  const auto initial=words;
  words=observedWords("Взято.",labels,words,knows);
  assert(words==initial); // A terse reply must not erase the other room objects.
  words=observedWords("взять фонарь\nВзято.",labels,words,knows);
  assert(has(words,labels,"меч") && has(words,labels,"верёвка"));
  assert(labels.at(words.front())=="фонарь");
  words=observedWords("На полу верёвка.",labels,words,knows);
  assert(labels.at(words.front())=="верёвка" && has(words,labels,"меч"));
  words=observedWords("Почтовый ящик закрыт.",labels,words,knows);
  assert(has(words,labels,"почтовый ящик") && has(words,labels,"меч"));

  Words old;
  for(int i=0;i<90;++i)old.push_back("object"+std::string(1,char('a'+i/26))+char('a'+i%26));
  const auto ascii=[](const std::string& word){return !word.empty() && word.front()>='a' && word.front()<='z';};
  const auto bounded=observedWords("freshly",{},old,ascii);
  assert(bounded.size()==70 && bounded.front()=="freshly");
  assert(std::find(bounded.begin(),bounded.end(),old.front())!=bounded.end());
  assert(std::find(bounded.begin(),bounded.end(),old.back())==bounded.end());
  assert(observedWords("freshly",{},old,ascii,0).empty());
  std::string history;
  for(const auto& token:old)history+="\n> look\n"+token;
  history+="\n> look\nnewest";
  const auto rebuilt=textadv_ui::rebuildObservedWords(history,{},ascii);
  assert(rebuilt.size()==70 && rebuilt[0]=="look" && rebuilt[1]=="newest");
  assert(std::find(rebuilt.begin(),rebuilt.end(),old.back())!=rebuilt.end());
  assert(std::find(rebuilt.begin(),rebuilt.end(),old.front())==rebuilt.end());
}

struct Story {
  textadv::ZMachine machine;
  Labels labels;
  Words words;
  std::string transcript;
  Story() {
    std::ifstream story(TEXTADV_VOCAB_STORY_PATH,std::ios::binary);assert(story);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(story),{}};
    assert(machine.load(std::move(bytes)));
    std::ifstream file(TEXTADV_VOCAB_LOCALE_PATH);assert(file);
    JsonDocument locale;assert(!deserializeJson(locale,file));
    std::map<uint32_t,std::string> translations;
    for(JsonPairConst pair:locale["strings"].as<JsonObjectConst>())
      translations.emplace(std::stoul(pair.key().c_str()),pair.value().as<std::string>());
    for(JsonPairConst pair:locale["commands"].as<JsonObjectConst>())
      labels.emplace(pair.key().c_str(),pair.value().as<std::string>());
    textadv_ui::correctZorkCommandLabels(labels);
    machine.setTranslations(std::move(translations));machine.setEchoInput(false);
    accept(settle());
  }
  std::string settle() {
    unsigned slices=0;
    while(machine.run(2000)==textadv::ZMachine::State::Running)assert(++slices<20000);
    assert(machine.state()==textadv::ZMachine::State::Input);
    return machine.takeOutput();
  }
  Words extract(const std::string& text,const Words& previous) {
    return observedWords(text,labels,previous,[&](const std::string& word){return machine.knowsWord(word);});
  }
  void accept(const std::string& reply) {transcript+=reply;words=extract(reply,words);}
  std::string command(const std::string& command) {
    assert(machine.submit(command));auto reply=settle();
    const auto displayed="\n> "+textadv_ui::displayCommand(command,labels)+"\n"+reply;
    accept(displayed);return displayed;
  }
};
static void realStory() {
  Story story;
  for(const auto* command:{"north","east","open window","in","west"})story.command(command);
  assert(story.machine.currentRoomId()==75); // Living Room, actual shipped release119.
  assert(has(story.words,story.labels,"фонарь") && has(story.words,story.labels,"меч"));
  const auto reply=story.command("take lamp");
  const auto freshOnly=story.extract(reply,{});
  // Reproduces the original bug: the latest "Taken" reply lacks the other item.
  assert(!has(freshOnly,story.labels,"меч"));
  assert(has(story.words,story.labels,"меч"));
  const auto next=story.command("take sword");
  assert(next.find("Взято")!=std::string::npos || next.find("взято")!=std::string::npos);
  story.command("inventory");
  assert(has(story.words,story.labels,"фонарь") && has(story.words,story.labels,"меч"));
  // Rebuild after reopening a saved game from retained transcript, without
  // issuing another LOOK command or modifying the Z-machine state.
  auto restored=textadv_ui::rebuildObservedWords(story.transcript,story.labels,[&](const std::string& word){return story.machine.knowsWord(word);});
  assert(has(restored,story.labels,"фонарь") && has(restored,story.labels,"меч"));
}
int main(){synthetic();realStory();std::cout<<"PASS: observed noun retention, bounded recent history, aliases and real Russian Zork lamp/sword sequence\n";}
