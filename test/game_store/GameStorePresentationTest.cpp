#include "activities/games/store/GameStorePresentation.h"

#include <gtest/gtest.h>
#include <climits>
#include <vector>

namespace {
using namespace game_store::presentation;

std::vector<size_t> gamesIn(const std::vector<Row>& rows) {
  std::vector<size_t> result;
  for (const auto& row : rows) if (row.kind == Row::Kind::Game) result.push_back(row.gameIndex);
  return result;
}
}

TEST(GameStorePresentation, EmptyCatalogStillOffersCatalogRefresh) {
  for (bool updatesOnly : {false, true}) {
    const auto rows = buildRows({}, updatesOnly);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows.front().kind, Row::Kind::Catalog);
    EXPECT_EQ(rows.front().gameIndex, Row::NoGame);
  }
  EXPECT_EQ(countUpdates({}), 0u);
}

TEST(GameStorePresentation, UpdatesSectionAppearsOnlyForInstalledUpdates) {
  std::vector<State> states{{false, true, ""}, {true, false, "1.0.0"}, {false, false, ""}};
  auto rows = buildRows(states, false);
  ASSERT_EQ(rows.size(), 4u);
  EXPECT_EQ(rows.front().kind, Row::Kind::Game);
  EXPECT_EQ(countUpdates(states), 0u);
  EXPECT_EQ(gamesIn(buildRows(states, true)), (std::vector<size_t>{}));

  states[1].update = true;
  rows = buildRows(states, false);
  ASSERT_EQ(rows.size(), 5u);
  EXPECT_EQ(rows.front().kind, Row::Kind::Updates);
  EXPECT_EQ(rows.front().gameIndex, Row::NoGame);
  EXPECT_EQ(countUpdates(states), 1u);
  EXPECT_EQ(gamesIn(buildRows(states, true)), (std::vector<size_t>{1}));
}

TEST(GameStorePresentation, FilterKeepsCatalogOrderAndOriginalGameIndices) {
  const std::vector<State> states{{true, true, "1"}, {false, true, ""}, {true, false, "2"},
                                {true, true, "3"}, {false, false, ""}, {true, true, "4"}};
  const auto all = buildRows(states, false);
  EXPECT_EQ(gamesIn(all), (std::vector<size_t>{0, 1, 2, 3, 4, 5}));
  EXPECT_EQ(all.front().kind, Row::Kind::Updates);
  EXPECT_EQ(all.back().kind, Row::Kind::Catalog);
  const auto updates = buildRows(states, true);
  EXPECT_EQ(gamesIn(updates), (std::vector<size_t>{0, 3, 5}));
  ASSERT_EQ(updates.size(), 4u);
  EXPECT_EQ(updates.front().kind, Row::Kind::Game);
  EXPECT_EQ(updates.back().kind, Row::Kind::Catalog);
  EXPECT_EQ(countUpdates(states), 3u);
}

TEST(GameStorePresentation, CompletingOrRemovingUpdatesShrinksFilterWithoutLosingRefresh) {
  std::vector<State> states{{true, true, "1.0.0"}, {true, true, "1.0.0"}};
  auto rows = buildRows(states, true);
  ASSERT_EQ(gamesIn(rows), (std::vector<size_t>{0, 1}));
  states[0] = {true, false, "1.0.1"};
  rows = buildRows(states, true);
  EXPECT_EQ(gamesIn(rows), (std::vector<size_t>{1}));
  states[1].installed = false;
  rows = buildRows(states, true);
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0].kind, Row::Kind::Catalog);
  EXPECT_EQ(countUpdates(states), 0u);
  EXPECT_EQ(gamesIn(buildRows(states, false)), (std::vector<size_t>{0, 1}));
}

TEST(GameStorePresentation, SelectionRemainsValidWhenRowsChange) {
  auto rows = buildRows({{true, true, "1"}, {true, true, "1"}}, false);
  EXPECT_EQ(clampSelection(rows, INT_MIN), 0);
  EXPECT_EQ(clampSelection(rows, 2), 2);
  EXPECT_EQ(clampSelection(rows, INT_MAX), 3);
  rows = buildRows({{true, false, "2"}, {true, false, "2"}}, true);
  EXPECT_EQ(clampSelection(rows, 2), 0);
  EXPECT_EQ(clampSelection({}, 1), 0);
}

TEST(GameStorePresentation, EveryInstallationCombinationProducesConsistentLists) {
  for (unsigned mask = 0; mask < 256; ++mask) {
    std::vector<State> states;
    std::vector<size_t> expected;
    for (unsigned i = 0; i < 4; ++i) {
      const bool installed = (mask & (1u << (2 * i))) != 0;
      const bool update = (mask & (1u << (2 * i + 1))) != 0;
      states.push_back({installed, update, "1.0.0"});
      if (installed && update) expected.push_back(i);
    }
    EXPECT_EQ(countUpdates(states), expected.size());
    EXPECT_EQ(gamesIn(buildRows(states, true)), expected);
    const auto all = buildRows(states, false);
    EXPECT_EQ(gamesIn(all), (std::vector<size_t>{0, 1, 2, 3}));
    EXPECT_EQ(all.size(), expected.empty() ? 5u : 6u);
  }
}

#include "images/GameMenuIconLookup.h"

TEST(GameStorePresentation, SharedGameIconsIncludeBothZorkStories) {
  EXPECT_EQ(gameMenuIconForId("zork1-ru"),GAME_ICON_ZORK);
  EXPECT_EQ(gameMenuIconForId("zork2-ru"),GAME_ICON_ZORK2);
  EXPECT_NE(GAME_ICON_ZORK,GAME_ICON_ZORK2);
  EXPECT_EQ(gameMenuIconForId("witness"),GAME_ICON_WITNESS);
  for(const auto* id:{"sudoku","sokoban","kakuro","hangman","fifteen","yoga","delve","lamplighter","casefiles","zork1-ru","zork2-ru","witness"}) {
    const int icon=gameMenuIconForId(id);EXPECT_GE(icon,0);EXPECT_LT(icon,GAME_ICON_COUNT);
  }
  EXPECT_EQ(gameMenuIconForId("unknown"),-1);
}
