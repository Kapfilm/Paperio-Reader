#include "activities/games/textadv/FastTranslationTableReader.h"
#include "activities/games/textadv/engine/ZMachine.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace {
using Table = std::map<uint32_t, std::string>;
bool parse(const std::string& json, Table& table, std::string& error) {
  JsonDocument scratch;
  return textadv::parseTranslations(json.data(), json.size(), scratch,
    [&](uint32_t address, const char* value, size_t size) {
      return table.emplace(address, std::string(value, size)).second;
    }, error);
}
}

TEST(FastTranslationTableReader, ReadsEscapedUnicodeAndDoesNotConfuseQuotedBracesWithStructure) {
  const std::string json = R"({"commands":{"quoted":"\"strings\":{\"12\":\"wrong\"}"},"nested":[{},[null,true,false,-1.2e+3]],"str\u0069ngs":{"1":"Здесь {дом}","\u0032":"\u041c\u0435\u0447 \"и\" \\ \t\n","3":"\ud83d\ude00"},"end":42})";
  Table table; std::string error;
  ASSERT_TRUE(parse(json, table, error)) << error;
  ASSERT_EQ(table.size(), 3u);
  EXPECT_EQ(table.at(1), "Здесь {дом}");
  EXPECT_EQ(table.at(2), "Меч \"и\" \\ \t\n");
  EXPECT_EQ(table.at(3), "😀");
}

TEST(FastTranslationTableReader, RejectsMissingWrongAndDuplicateTables) {
  for (const auto json : {"{}", "[]", "{\"other\":{\"strings\":{}}}", "{\"strings\":[]}",
       "{\"strings\":{},\"strings\":{}}", "{\"strings\":{},\"str\\u0069ngs\":{}}"}) {
    Table table; std::string error;
    EXPECT_FALSE(parse(json, table, error)) << json;
    EXPECT_FALSE(error.empty());
  }
}

TEST(FastTranslationTableReader, RejectsMalformedStructureAndInvalidValues) {
  for (const auto json : {"{\"strings\":{\"1\":\"text\"}", "{\"strings\":{\"1\":\"text\",}}",
       "{\"strings\":{\"1\":\"text\"},}", "{\"strings\":{\"1\":\"text\"}}junk",
       "{\"strings\":{\"1\":2}}", "{\"strings\":{\"1\":null}}", "{\"strings\":{\"1\":{}}}",
       "{\"strings\":{\"1\":\"bad\\x\"}}", "{\"strings\":{\"1\":\"bad\\u12\"}}",
       "{\"strings\":{},\"other\":01}", "{\"strings\":{},\"other\":1.}",
       "{\"strings\":{},\"other\":[1,]}", "{\"strings\":{},\"other\":falseX}"}) {
    Table table; std::string error;
    EXPECT_FALSE(parse(json, table, error)) << json;
    EXPECT_FALSE(error.empty());
  }
}

TEST(FastTranslationTableReader, EnforcesAddressFormatAndDelegatesDuplicateDetectionToSink) {
  for (const auto key : {"", "-1", "abc", "1234567", "1\\u0000"}) {
    Table table; std::string error;
    EXPECT_FALSE(parse(std::string("{\"strings\":{\"") + key + "\":\"text\"}}", table, error));
  }
  Table duplicate; std::string error;
  EXPECT_FALSE(parse("{\"strings\":{\"1\":\"first\",\"01\":\"second\"}}", duplicate, error));
}

TEST(FastTranslationTableReader, SinkCanRejectEmbeddedNulsAndOversizedTranslations) {
  for (const std::string& json : {std::string(R"({"strings":{"1":"a\u0000b"}})"),
       std::string("{\"strings\":{\"1\":\"") + std::string(16385, 'a') + "\"}}"}) {
    JsonDocument scratch; std::string error;
    EXPECT_FALSE(textadv::parseTranslations(json.data(), json.size(), scratch,
      [](uint32_t, const char* value, size_t size) { return size <= 16384 && std::strlen(value) == size; }, error));
    EXPECT_FALSE(error.empty());
  }
}

TEST(FastTranslationTableReader, EnforcesEntryLimit) {
  std::string json = "{\"strings\":{";
  for (unsigned i = 0; i < 8193; ++i) {
    if (i) json += ',';
    json += '"' + std::to_string(i) + "\":\"t\"";
  }
  json += "}}";
  Table table; std::string error;
  EXPECT_FALSE(parse(json, table, error));
  EXPECT_EQ(table.size(), 8192u);
}

TEST(FastTranslationTableReader, RealZorkPackageMatchesEveryTranslationFromTheOldParser) {
  std::ifstream input(ZORK_FAST_TRANSLATION_PACKAGE_PATH, std::ios::binary);
  ASSERT_TRUE(input);
  const std::vector<uint8_t> package{std::istreambuf_iterator<char>(input), {}};
  ASSERT_GT(package.size(), 12u);
  const auto word = [&](size_t at) { return uint32_t(package[at]) | uint32_t(package[at + 1]) << 8 |
      uint32_t(package[at + 2]) << 16 | uint32_t(package[at + 3]) << 24; };
  const size_t story = word(4), size = word(8);
  ASSERT_EQ(package.size(), 12u + story + size);
  const std::string json(reinterpret_cast<const char*>(package.data() + 12 + story), size);
  Table actual; std::string error;
  ASSERT_TRUE(parse(json, actual, error)) << error;
  JsonDocument previous;
  ASSERT_FALSE(deserializeJson(previous, json, DeserializationOption::NestingLimit(10)));
  const auto expected = previous["strings"].as<JsonObjectConst>();
  ASSERT_EQ(actual.size(), expected.size());
  for (const auto item : expected) {
    const JsonString text = item.value().as<JsonString>();
    EXPECT_EQ(actual.at(std::stoul(item.key().c_str())), std::string(text.c_str(), text.size()));
  }
  EXPECT_NE(actual.at(71364).find("Противопаводковая плотина №3"), std::string::npos);
}

TEST(FastTranslationTableReader, FilteredMetadataAndOwnedSortedLookupSurviveInputReleaseInTheRealVm) {
  std::ifstream input(ZORK_FAST_TRANSLATION_PACKAGE_PATH, std::ios::binary);
  ASSERT_TRUE(input);
  std::vector<uint8_t> package{std::istreambuf_iterator<char>(input), {}};
  const auto word = [&](size_t at) { return uint32_t(package[at]) | uint32_t(package[at + 1]) << 8 |
      uint32_t(package[at + 2]) << 16 | uint32_t(package[at + 3]) << 24; };
  const size_t storySize = word(4), localeSize = word(8);
  ASSERT_EQ(package.size(), 12u + storySize + localeSize);
  std::vector<uint8_t> story(package.begin() + 12, package.begin() + 12 + storySize);
  std::string json(reinterpret_cast<const char*>(package.data() + 12 + storySize), localeSize);
  JsonDocument previous, metadata, filter, scratch;
  ASSERT_FALSE(deserializeJson(previous, json, DeserializationOption::NestingLimit(10)));
  for (const char* key : {"schema", "language", "commands", "app_data"}) filter[key] = true;
  ASSERT_FALSE(deserializeJson(metadata, json, DeserializationOption::Filter(filter), DeserializationOption::NestingLimit(10)));
  EXPECT_EQ(metadata["schema"].as<int>(), 1);
  EXPECT_EQ(metadata["language"].as<std::string>(), "ru");
  EXPECT_EQ(metadata["commands"].size(), previous["commands"].size());
  EXPECT_EQ(metadata["app_data"].size(), previous["app_data"].size());
  EXPECT_FALSE(metadata["strings"].is<JsonObjectConst>());
  struct Entry { uint32_t address, offset; };
  std::vector<Entry> entries;
  std::vector<char> blob;
  std::string error;
  ASSERT_TRUE(textadv::parseTranslations(json.data(), json.size(), scratch,
    [&](uint32_t address, const char* text, size_t size) {
      if (address >= storySize || size > 16384 || std::strlen(text) != size) return false;
      entries.push_back({address, static_cast<uint32_t>(blob.size())});
      blob.insert(blob.end(), text, text + size); blob.push_back('\0');
      return true;
    }, error)) << error;
  std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.address < b.address; });
  for (size_t i = 1; i < entries.size(); ++i) ASSERT_NE(entries[i - 1].address, entries[i].address);
  const auto lookup = [&](uint32_t address) -> const char* {
    const auto found = std::lower_bound(entries.begin(), entries.end(), address,
      [](const Entry& entry, uint32_t key) { return entry.address < key; });
    return found != entries.end() && found->address == address ? blob.data() + found->offset : nullptr;
  };
  Table oldTable;
  for (const auto pair : previous["strings"].as<JsonObjectConst>())
    oldTable.emplace(std::stoul(pair.key().c_str()), pair.value().as<std::string>());
  json.clear(); json.shrink_to_fit(); package.clear(); package.shrink_to_fit(); scratch.clear(); previous.clear();
  for (const auto& [address, text] : oldTable) {
    ASSERT_NE(lookup(address), nullptr);
    EXPECT_EQ(std::string(lookup(address)), text);
  }
  EXPECT_EQ(lookup(0xFFFFFFFF), nullptr);
  textadv::ZMachine oldVm, newVm;
  ASSERT_TRUE(oldVm.load(story));
  ASSERT_TRUE(newVm.load(story));
  oldVm.setTranslations(oldTable);
  newVm.setTranslationLookup(lookup);
  oldVm.setEchoInput(false); newVm.setEchoInput(false);
  const auto settle = [](textadv::ZMachine& vm) {
    for (unsigned i = 0; i < 10000 && vm.run(2000) == textadv::ZMachine::State::Running; ++i) {}
    EXPECT_EQ(vm.state(), textadv::ZMachine::State::Input) << vm.error();
    return vm.takeOutput();
  };
  const auto opening = settle(newVm);
  EXPECT_NE(opening.find("Вы стоите"), std::string::npos);
  EXPECT_EQ(opening, settle(oldVm));
  for (const char* command : {"north", "east", "open window", "enter", "west", "take lamp", "take sword", "look", "inventory"}) {
    ASSERT_TRUE(oldVm.submit(command)); ASSERT_TRUE(newVm.submit(command));
    EXPECT_EQ(settle(newVm), settle(oldVm)) << command;
  }
}
