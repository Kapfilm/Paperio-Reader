#include <gtest/gtest.h>
#include "BookStatusBarSettings.h"

namespace {
BookStatusBarSettings defaults() {
  BookStatusBarSettings result;
#define SET_DEFAULT(name, maxValue) result.name = maxValue;
  BOOK_STATUS_BAR_FIELDS(SET_DEFAULT)
#undef SET_DEFAULT
  return result;
}
}
TEST(BookStatusBarSettings, OldBooksInheritEveryGlobalField) {
  const auto global = defaults();
  EXPECT_EQ(BookStatusBarSettings{}.resolved(global), global);
}
TEST(BookStatusBarSettings, EditingOneBookDoesNotChangeDefaultsOrAnotherBook) {
  auto global = defaults();
  const auto original = global;
  auto hotel = BookStatusBarSettings{}.resolved(global);
  hotel.statusBarTitle = 0;
  hotel.statusBarBattery = 0;
  hotel.statusBarFontSize = 0;
  EXPECT_EQ(global, original);
  EXPECT_EQ(BookStatusBarSettings{}.resolved(global), original);
  EXPECT_EQ(hotel.resolved(global).statusBarBattery, 0);
  EXPECT_NE(hotel.resolved(global), original);
}
TEST(BookStatusBarSettings, CorruptOverridesInheritDefaults) {
  auto global = defaults();
  BookStatusBarSettings book;
#define CORRUPT(name, maxValue) book.name = maxValue + 1;
  BOOK_STATUS_BAR_FIELDS(CORRUPT)
#undef CORRUPT
  EXPECT_EQ(book.resolved(global), global);
}
TEST(BookStatusBarSettings, SystemEditorCanApplyAllStatusFields) {
  auto global = defaults();
  auto edited = global;
#define EDIT(name, maxValue) edited.name = 0;
  BOOK_STATUS_BAR_FIELDS(EDIT)
#undef EDIT
  edited.applyTo(global);
  EXPECT_EQ(global, edited);
}

#include <ArduinoJson.h>
#include "BookStatusBarJson.h"

TEST(BookStatusBarPersistence, TwoBooksRoundTripWithoutSharingTheirConfiguration) {
  BookStatusBarSettings hotel;
  hotel.statusBarFontSize = 1;
  hotel.statusBarTitle = 2;
  hotel.statusBarBatteryPosition = 3;
  BookStatusBarSettings conclave;
  conclave.statusBarFontSize = 0;
  conclave.statusBarTitle = 1;
  conclave.statusBarBatteryPosition = 6;
  JsonDocument document;
  auto books = document["books"].to<JsonArray>();
  auto first = books.add<JsonObject>();
  first["path"] = "/Hotel.epub";
  book_status_bar_json::save(first["statusBarSettings"].to<JsonObject>(), hotel);
  auto second = books.add<JsonObject>();
  second["path"] = "/Conclave.epub";
  book_status_bar_json::save(second["statusBarSettings"].to<JsonObject>(), conclave);
  auto third = books.add<JsonObject>();
  third["path"] = "/OldBook.epub";
  std::string json;
  serializeJson(document, json);
  JsonDocument restored;
  ASSERT_FALSE(deserializeJson(restored, json));
  EXPECT_EQ(book_status_bar_json::load(restored["books"][0]["statusBarSettings"].as<JsonObjectConst>()), hotel);
  EXPECT_EQ(book_status_bar_json::load(restored["books"][1]["statusBarSettings"].as<JsonObjectConst>()), conclave);
  EXPECT_EQ(book_status_bar_json::load(restored["books"][2]["statusBarSettings"].as<JsonObjectConst>()), BookStatusBarSettings{});
  // Editing one restored book must leave the other entry byte-for-byte equivalent.
  auto changed = hotel;
  changed.statusBarTitle = 0;
  book_status_bar_json::save(restored["books"][0]["statusBarSettings"].as<JsonObject>(), changed);
  EXPECT_EQ(book_status_bar_json::load(restored["books"][1]["statusBarSettings"].as<JsonObjectConst>()), conclave);
}
TEST(BookStatusBarPersistence, InvalidOrMissingFieldsFallBackToInheritance) {
  JsonDocument document;
  document["statusBarFontSize"] = 900;
  document["statusBarBatteryPosition"] = -20;
  document["statusBarTitle"] = 2;
  const auto settings = book_status_bar_json::load(document.as<JsonObjectConst>());
  EXPECT_EQ(settings.statusBarFontSize, 255);
  EXPECT_EQ(settings.statusBarBatteryPosition, 255);
  EXPECT_EQ(settings.statusBarTitle, 2);
  EXPECT_EQ(settings.statusBarBookTitle, 255);
}

#include "ReaderStatusBarSettings.h"
CrossPointSettings CrossPointSettings::instance;

TEST(BookStatusBarContext, LeavingBookRestoresSystemValuesWithoutMutatingThem) {
  reader_status_bar::activeBook = nullptr;
  reader_status_bar::activePath.clear();
  const auto system = reader_status_bar::effective();
  BookStatusBarSettings hotel;
  hotel.statusBarFontSize = system.statusBarFontSize == 0 ? 1 : 0;
  reader_status_bar::activate(hotel, "/Hotel.epub");
  EXPECT_EQ(reader_status_bar::effective().statusBarFontSize, hotel.statusBarFontSize);
  EXPECT_EQ(BookStatusBarSettings{}.resolved(SETTINGS), system);
  reader_status_bar::deactivate(hotel);
  EXPECT_EQ(reader_status_bar::activeBook, nullptr);
  EXPECT_TRUE(reader_status_bar::activePath.empty());
  EXPECT_EQ(reader_status_bar::effective(), system);
}
TEST(BookStatusBarContext, ClosingAnOldBookCannotClearTheNewBooksConfiguration) {
  BookStatusBarSettings hotel, conclave;
  hotel.statusBarTitle = 0;
  conclave.statusBarTitle = 2;
  reader_status_bar::activate(hotel, "/Hotel.epub");
  reader_status_bar::activate(conclave, "/Conclave.epub");
  reader_status_bar::deactivate(hotel);
  EXPECT_EQ(reader_status_bar::activeBook, &conclave);
  EXPECT_EQ(reader_status_bar::activePath, "/Conclave.epub");
  EXPECT_EQ(reader_status_bar::effective().statusBarTitle, 2);
  reader_status_bar::deactivate(conclave);
  EXPECT_EQ(reader_status_bar::activeBook, nullptr);
}
