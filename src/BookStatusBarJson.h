#pragma once
#include "BookStatusBarSettings.h"

// Shared by the device's recent-books persistence and native roundtrip tests.
namespace book_status_bar_json {
template <typename JsonObject> void save(JsonObject object, const BookStatusBarSettings& settings) {
#define SAVE_STATUS_FIELD(name, maxValue) object[#name] = settings.name;
  BOOK_STATUS_BAR_FIELDS(SAVE_STATUS_FIELD)
#undef SAVE_STATUS_FIELD
}
template <typename JsonObject> BookStatusBarSettings load(JsonObject object) {
  BookStatusBarSettings settings;
#define LOAD_STATUS_FIELD(name, maxValue) \
  { const int value = object[#name] | -1; settings.name = value >= 0 && value <= maxValue ? value : 255; }
  BOOK_STATUS_BAR_FIELDS(LOAD_STATUS_FIELD)
#undef LOAD_STATUS_FIELD
  return settings;
}
}  // namespace book_status_bar_json
