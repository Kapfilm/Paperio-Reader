#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace game_store::presentation {
// A snapshot of installation metadata. Building or drawing a list never needs
// network access or another scan of package files.
struct State {
  bool installed = false;
  bool update = false;
  std::string version;
};

struct Row {
  enum class Kind { Game, Updates, SD, Catalog };
  static constexpr size_t NoGame = static_cast<size_t>(-1);
  Kind kind = Kind::Catalog;
  size_t gameIndex = NoGame;
};

inline size_t countUpdates(const std::vector<State>& states) {
  return static_cast<size_t>(std::count_if(states.begin(), states.end(),
      [](const State& state) { return state.installed && state.update; }));
}

inline std::vector<Row> buildRows(const std::vector<State>& states, bool updatesOnly) {
  std::vector<Row> rows;
  rows.reserve(states.size() + 2);
  if (!updatesOnly && countUpdates(states)) rows.push_back({Row::Kind::Updates, Row::NoGame});
  for (size_t i = 0; i < states.size(); ++i) {
    if (!updatesOnly || (states[i].installed && states[i].update))
      rows.push_back({Row::Kind::Game, i});
  }
  // The user can refresh the catalog even when the last update has just been
  // installed, the last game was removed, or the cached catalog is empty.
  rows.push_back({Row::Kind::Catalog, Row::NoGame});
  return rows;
}

inline int clampSelection(const std::vector<Row>& rows, int selected) {
  if (rows.empty() || selected < 0) return 0;
  return std::min(selected, static_cast<int>(rows.size() - 1));
}
}  // namespace game_store::presentation
