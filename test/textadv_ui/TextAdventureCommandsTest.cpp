#include <cstdlib>
#include <iostream>
#include "../../src/activities/games/textadv/TextAdventureCommands.h"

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
  std::cout << "PASS Russian aliases, longest phrases, ASCII passthrough, Cyrillic folding, unknown input and word boundaries\n";
}
