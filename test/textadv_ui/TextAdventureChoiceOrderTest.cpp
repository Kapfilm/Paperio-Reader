#include <gtest/gtest.h>
#include "activities/games/textadv/TextAdventureChoiceOrder.h"
#include "activities/games/textadv/ZorkCommandActions.h"
#include "activities/games/textadv/ZorkCommandScope.h"
#include <fstream>
#include <iterator>
#include <set>

namespace {
using namespace textadv_ui;
void loadPackage() {
  std::ifstream file(ZORK_ORDER_DATA_PATH);
  JsonDocument doc;
  ASSERT_FALSE(deserializeJson(doc, file));
  std::string error;
  ASSERT_TRUE(zorkpackage::load(doc.as<JsonVariantConst>(), error)) << error;
}
struct Game {
  textadv::ZMachine vm;
  Game() {
    std::ifstream file(ZORK_ORDER_STORY_PATH, std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    EXPECT_TRUE(vm.load(std::move(bytes)));
    settle();
  }
  void settle() {
    for (int i = 0; i < 20000; ++i)
      if (vm.run(2000) != textadv::ZMachine::State::Running) {
        EXPECT_EQ(vm.state(), textadv::ZMachine::State::Input);
        vm.takeOutput();
        return;
      }
    FAIL() << "VM did not reach input";
  }
  void command(const char* value) { ASSERT_TRUE(vm.submit(value)); settle(); }
  std::vector<zorkscope::Word> words() {
    auto result = zorkscope::currentScope(vm).words;
    choiceorder::sortWords(result, [](const auto& item) { return item.id; },
                         [](const auto& item) { return item.carried; });
    return result;
  }
};
}

TEST(TextAdventureChoiceOrder, EveryPackageActionRemainsReachableAndPagesStartWithCommonCommands) {
  loadPackage();
  const auto& actions = zorkpackage::data().actions;
  ASSERT_EQ(actions.size(), 78u);
  const auto word = [](const auto& item) { return std::string_view(item.word); };
  const auto pageOf = [](const auto& item) { return item.page; };
  std::set<std::string> all;
  for (int page = 0; page < 3; ++page) {
    const auto items = choiceorder::actionsForPage(actions, page, word, pageOf);
    ASSERT_GE(items.size(), choiceorder::PinnedActions.size());
    std::set<std::string> unique;
    for (size_t i = 0; i < choiceorder::PinnedActions.size(); ++i)
      EXPECT_EQ(word(items[i]), choiceorder::PinnedActions[i]);
    for (const auto& item : items) {
      EXPECT_TRUE(unique.insert(item.word).second);
      all.insert(item.word);
      EXPECT_TRUE(choiceorder::commonAction(word(item)) || item.page == page);
    }
    // Unranked cards keep the original order on their original page.
    std::vector<std::string> before, after;
    for (const auto& item : actions)
      if (item.page == page && choiceorder::actionPriority(word(item)) == int(choiceorder::CommonActions.size())) before.emplace_back(item.word);
    for (const auto& item : items)
      if (choiceorder::actionPriority(word(item)) == int(choiceorder::CommonActions.size())) after.emplace_back(item.word);
    EXPECT_EQ(before, after);
  }
  EXPECT_EQ(all.size(), actions.size());
}

TEST(TextAdventureChoiceOrder, RankingOnlyReordersExistingWordsAndRetainsStableGroups) {
  struct Item { uint16_t id; bool carried; };
  std::vector<Item> items{{230, false}, {227, true}, {197, false}, {146, true}, {55, false}};
  choiceorder::sortWords(items, [](const auto& item) { return item.id; },
                        [](const auto& item) { return item.carried; });
  std::vector<uint16_t> ids;
  for (const auto& item : items) ids.push_back(item.id);
  EXPECT_EQ(ids, (std::vector<uint16_t>{197, 227, 146, 230, 55}));
}

TEST(TextAdventureChoiceOrder, LiveScopeNeverGainsRemoteOrHiddenItemsWhenPrioritized) {
  loadPackage();
  Game game;
  auto words = game.words();
  EXPECT_TRUE(std::none_of(words.begin(), words.end(), [](const auto& w) { return w.id == 197; }));
  for (const char* command : {"north", "east", "open window", "in"}) game.command(command);
  words = game.words();
  EXPECT_TRUE(std::none_of(words.begin(), words.end(), [](const auto& w) { return w.id == 14 || w.id == 217 || w.id == 197; }));
  game.command("open sack");
  words = game.words();
  EXPECT_TRUE(std::any_of(words.begin(), words.end(), [](const auto& w) { return w.id == 217; }));
  game.command("close sack");
  game.command("west");
  game.command("take lamp");
  auto before = zorkscope::currentScope(game.vm).words;
  words = game.words();
  ASSERT_FALSE(words.empty());
  EXPECT_EQ(words.front().id, 197);
  ASSERT_GE(words.size(), 2u);
  EXPECT_EQ(words[1].id, 146);
  std::multiset<uint16_t> originalIds, sortedIds;
  for (const auto& w : before) originalIds.insert(w.id);
  for (const auto& w : words) sortedIds.insert(w.id);
  EXPECT_EQ(originalIds, sortedIds);
  EXPECT_TRUE(std::none_of(words.begin(), words.end(), [](const auto& w) { return w.id == 217; }));
}
