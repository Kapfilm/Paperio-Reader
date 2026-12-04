#include "../../src/activities/games/textadv/ZorkRewards.h"
#include <cstdlib>
#include <iostream>
#include "../../src/activities/games/textadv/TextAdventureCommands.h"
#include "../../src/activities/games/textadv/CommandButtonPress.h"
#include "../../src/activities/games/textadv/ZorkCommandVocabulary.h"

int main() {
  using namespace textadv_ui::zorkrewards;
  for(int i=0;i<7;++i){
    const int thresholds[]={25,50,100,200,300,330,349};
    if(rank(thresholds[i])!=i || rank(thresholds[i]+1)!=i+1)return 1;
  }
  if(rank(-10)!=0 || !earned(20,20).empty() || !earned(20,10).empty())return 1;
  if(earned(20,30).find("Новое звание")==std::string::npos)return 1;
  if(earned(30,35).find("Новое звание")!=std::string::npos)return 1;
  const std::map<std::string,std::string> labels{{"open","открыть"},{"mailbox","почтовый ящик"},{"box","ящик"},{"look","осмотреться"},{"take","взять"},{"lamp","фонарь"}};
  std::string out;
  auto check = [](bool value) { if (!value) { std::cerr << "FAIL\n"; std::exit(1); } };
  check(textadv_ui::toStoryCommand("ОТКРЫТЬ ПОЧТОВЫЙ ЯЩИК", labels, out) && out == "open mailbox");
  check(textadv_ui::toStoryCommand("Взять фонарь", labels, out) && out == "take lamp");
  check(textadv_ui::toStoryCommand("open mailbox", labels, out) && out == "open mailbox");
  check(textadv_ui::toStoryCommand("открыть mailbox", labels, out) && out == "open mailbox");
  check(!textadv_ui::toStoryCommand("открыть неведомое", labels, out) && out.empty());
  check(textadv_ui::lower("ЁЛКА Ёж АБВ ZORK") == "ёлка ёж абв zork");
  check(textadv_ui::containsPhrase("здесь почтовый ящик.", "почтовый ящик"));
  check(!textadv_ui::containsPhrase("здесь ящики", "ящик"));
  check(!textadv_ui::containsPhrase("предящик", "ящик"));
  check(textadv_ui::toStoryCommand("mailbox, open it", labels, out) && out == "mailbox, open it");
  check(textadv_ui::displayCommand("open mailbox", labels) == "открыть почтовый ящик");
  check(textadv_ui::displayCommand("Открыть ящик", labels) == "Открыть ящик");
  using Hold = textadv_ui::CommandButtonPress;
  using A = Hold::Action;
  Hold hold;
  check(hold.update(true,true,true,false,100)==A::None);
  check(hold.update(true,false,false,true,180)==A::Short);
  check(hold.update(true,true,true,false,300)==A::None);
  check(hold.update(true,false,true,false,1299)==A::None);
  check(hold.update(true,false,true,false,1300)==A::Long);
  check(hold.update(false,false,true,false,1350)==A::None);
  check(hold.update(false,false,false,true,1400)==A::IgnoreRelease);
  check(hold.update(true,true,false,true,1500)==A::Short);
  Hold wrapped;
  check(wrapped.update(true,true,true,false,0xfffffff0u)==A::None);
  check(wrapped.update(true,false,true,false,984)==A::Long);
  check(wrapped.update(false,false,false,false,1000)==A::IgnoreRelease);
  Hold back;
  check(back.update(true,true,true,false,10)==A::None);
  check(back.update(true,false,true,false,1010)==A::Long);
  check(back.update(true,false,false,true,1020)==A::IgnoreRelease);
  check(back.update(true,true,false,true,1100)==A::Short);
  back.consumeLong(); // Main's timestamped event can precede the activity loop.
  check(back.longHandled());
  check(back.update(true,false,false,true,2200)==A::IgnoreRelease);
  check(!back.longHandled());

  auto zorkLabels = labels;
  zorkLabels["off"] = "выключить"; zorkLabels["on"] = "включить";
  zorkLabels["with"] = "с"; zorkLabels["table"] = "стол";
  zorkLabels["kill"] = "убить"; zorkLabels["troll"] = "тролль"; zorkLabels["sword"] = "меч";
  zorkLabels["put"] = "положить";
  zorkLabels["throw"] = "бросить";
  textadv_ui::correctZorkCommandLabels(zorkLabels);
  check(zorkLabels.at("on") == "на" && zorkLabels.at("in") == "в");
  check(zorkLabels.at("inventory") == "инвентарь" && !zorkLabels.count("use"));
  check(textadv_ui::toStoryCommand("включить фонарь", zorkLabels, out) && out == "turn on lamp");
  check(textadv_ui::toStoryCommand("положить фонарь на стол", zorkLabels, out) && out == "put lamp on table");
  check(textadv_ui::toStoryCommand("оставить фонарь", zorkLabels, out) && out == "drop lamp");
  check(textadv_ui::toStoryCommand("бросить фонарь", zorkLabels, out) && out == "throw lamp");
  check(textadv_ui::toStoryCommand("убить тролль с меч", zorkLabels, out) && out == "kill troll with sword");
  check(textadv_ui::displayCommand("in", zorkLabels) == "внутрь");
  std::string draft = "take mailbox ";
  textadv_ui::eraseLastCommandWord(draft, zorkLabels); check(draft == "take");
  textadv_ui::eraseLastCommandWord(draft, zorkLabels); check(draft.empty());
  draft = "turn on";
  textadv_ui::eraseLastCommandWord(draft, zorkLabels); check(draft.empty());
  draft = "turn off lamp";
  textadv_ui::eraseLastCommandWord(draft, zorkLabels); check(draft == "turn off");
  draft = "открыть почтовый ящик";
  textadv_ui::eraseLastCommandWord(draft, zorkLabels); check(draft == "открыть почтовый");
  std::cout << "PASS Russian aliases, longest phrases, ASCII passthrough, Cyrillic folding, unknown input and word boundaries\n";
}
