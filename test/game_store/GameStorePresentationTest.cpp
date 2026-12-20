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

#include "activities/games/store/GameSections.h"

TEST(GameStorePresentation, ZorkTitlesKeepRussianStoryNamesAndCatalogIndices) {
  std::vector<game_store::Game> games(3);
  games[0].id = "zork2-ru";
  games[0].title = "Зорк II: Волшебник Фробозза";
  games[1].id = "planetfall-ru";
  games[1].title = "Planetfall";
  games[2].id = "zork1-ru";
  games[2].title = "Зорк I";
  games[2].sdFile = "/games/install/zork1-ru.pgt";
  for (int pass = 0; pass < 2; ++pass) {
    game_store::prepareTitles(games);
    ASSERT_EQ(games.size(), 3u);
    EXPECT_EQ(games[0].id, "zork2-ru");
    EXPECT_EQ(games[0].title, "Zork II: Волшебник Фробозза");
    EXPECT_EQ(games[1].title, "Planetfall");
    EXPECT_EQ(games[2].id, "zork1-ru");
    EXPECT_EQ(games[2].title, "Zork I: Великая подземная империя");
    EXPECT_EQ(games[2].sdFile, "/games/install/zork1-ru.pgt");
  }
}

TEST(GameStorePresentation, AdventuresPrecedePuzzlesAndOtherGames) {
  const auto rank = [](const char* id, const char* runtime) {
    game_store::Game game;
    game.id = id;
    game.runtime = runtime;
    return game_store::gameRank(game);
  };
  EXPECT_LT(rank("planetfall-ru", "zmachine"), rank("zork1-ru", "zmachine"));
  EXPECT_LT(rank("zork1-ru", "zmachine"), rank("zork2-ru", "zmachine"));
  EXPECT_LT(rank("zork2-ru", "zmachine"), rank("zork3-ru", "zmachine"));
  EXPECT_LT(rank("zork3-ru", "zmachine"), rank("another-story", "zmachine"));
  for (const auto* id : {"yoga", "fifteen", "kakuro", "sudoku", "sokoban", "casefiles", "lamplighter", "witness"}) {
    SCOPED_TRACE(id);
    EXPECT_LT(rank("another-story", "zmachine"), rank(id, "lua"));
    EXPECT_LT(rank(id, "lua"), rank("hangman", "lua"));
    EXPECT_LT(rank(id, "lua"), rank("delve", "lua"));
  }
}

TEST(GameStorePresentation, FiveGamesAndRepeatedHeadingsFitClassic) {
  const auto at=[](int i){return i<3?0:i<11?1:i<13?2:3;};
  EXPECT_EQ(game_store::pageCapacity(639,106,28,15,at),5);
  EXPECT_EQ(game_store::pageCapacity(649,112,28,15,at),5);
  EXPECT_EQ(game_store::headingCount(0,5,at),2);
  EXPECT_EQ(game_store::headingCount(5,10,at),1);
  EXPECT_EQ(game_store::headingCount(10,15,at),3);
  EXPECT_LT(game_store::pageCapacity(500,106,28,15,at),5);
}

TEST(GameStorePresentation, ClassicCenteredDividers) {
  using namespace game_store;
  EXPECT_STREQ(sectionName(Section::Text),"ТЕКСТОВЫЕ ПРИКЛЮЧЕНИЯ");
  EXPECT_STREQ(sectionName(Section::Puzzle),"ГОЛОВОЛОМКИ");
  EXPECT_STREQ(sectionName(Section::Other),"ДРУГИЕ ИГРЫ");
  const auto at=[](int i){return i<3?0:i<11?1:i<13?2:3;};
  EXPECT_EQ(pageCapacity(639,106,34,15,at),5);
  EXPECT_EQ(pageCapacity(649,106,34,15,at),5);
}
