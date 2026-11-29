#include <cstdlib>
#include <iostream>
#include "../../src/activities/games/textadv/TextAdventureCommands.h"
#include "../../src/activities/games/textadv/CommandConfirmPress.h"

int main() {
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
  using Hold = textadv_ui::CommandConfirmPress;
  using A = Hold::Action;
  Hold hold;
  check(hold.update(true,true,true,false,100)==A::None);
  check(hold.update(true,false,false,true,180)==A::Choose);
  check(hold.update(true,true,true,false,300)==A::None);
  check(hold.update(true,false,true,false,1299)==A::None);
  check(hold.update(true,false,true,false,1300)==A::Send);
  check(hold.update(false,false,true,false,1350)==A::None);
  check(hold.update(false,false,false,true,1400)==A::IgnoreRelease);
  check(hold.update(true,true,false,true,1500)==A::Choose);
  Hold wrapped;
  check(wrapped.update(true,true,true,false,0xfffffff0u)==A::None);
  check(wrapped.update(true,false,true,false,984)==A::Send);
  check(wrapped.update(false,false,false,false,1000)==A::IgnoreRelease);
  std::cout << "PASS Russian aliases, longest phrases, ASCII passthrough, Cyrillic folding, unknown input and word boundaries\n";
}
