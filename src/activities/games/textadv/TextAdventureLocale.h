#pragma once
#include <ArduinoJson.h>
#include <string>

namespace textadv {
// A const JsonDocument exposes read-only object views. Checking JsonObject
// here always fails, even for valid JSON; use JsonObjectConst throughout.
inline bool validLocaleRoot(const JsonDocument& doc, const std::string& language) {
  return doc.is<JsonObjectConst>() && doc["schema"].as<int>() == 1 &&
         doc["language"].is<const char*>() &&
         language == doc["language"].as<const char*>() &&
         doc["strings"].is<JsonObjectConst>() && doc["commands"].is<JsonObjectConst>();
}
}
