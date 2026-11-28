#include "activities/games/textadv/TextAdventureLocale.h"
#include <cassert>
#include <fstream>
#include <iostream>

int main() {
  std::ifstream file(TEXTADV_LOCALE_PATH, std::ios::binary);
  assert(file);
  JsonDocument document;
  assert(!deserializeJson(document, file, DeserializationOption::NestingLimit(6)));
  // This exact const-reference check rejected every valid installed package.
  const JsonDocument& view = document;
  assert(textadv::validLocaleRoot(view, "ru"));
  assert(view["strings"].size() > 2000);
  assert(view["commands"].size() > 800);
  assert(!textadv::validLocaleRoot(view, "en"));
  document["schema"] = 2;
  assert(!textadv::validLocaleRoot(view, "ru"));
  document["schema"] = 1;
  document["commands"].to<JsonArray>();
  assert(!textadv::validLocaleRoot(view, "ru"));
  document.clear();
  assert(!textadv::validLocaleRoot(document, "ru"));
  std::cout << "PASS: real Russian locale, const root, wrong language/schema/shape\n";
}
