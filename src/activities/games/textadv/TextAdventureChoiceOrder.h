#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace textadv_ui::choiceorder {
// Common commands sort ahead of other actions. Only the first three are
// pinned to every page; unranked commands retain their package order.
inline constexpr std::array<std::string_view, 9> CommonActions{
    "take", "drop", "put", "open", "close", "examine", "look", "inventory", "read"};

inline int actionPriority(std::string_view word) {
  const auto found = std::find(CommonActions.begin(), CommonActions.end(), word);
  return static_cast<int>(found - CommonActions.begin());
}
inline constexpr std::array<std::string_view, 3> PinnedActions{"take", "drop", "put"};
inline bool commonAction(std::string_view word) {
  return actionPriority(word) < static_cast<int>(PinnedActions.size());
}
inline int wordPriority(uint16_t id, bool carried, unsigned priorityObject = 197) {
  if (priorityObject && id == priorityObject) return 0;  // Trophy case, only when it is already in scope.
  return carried ? 1 : 2;
}

template<class Item, class Word>
void sortActions(std::vector<Item>& items, Word wordOf) {
  std::stable_sort(items.begin(), items.end(), [&](const Item& a, const Item& b) {
    return actionPriority(wordOf(a)) < actionPriority(wordOf(b));
  });
}

template<class Item, class Id, class Carried>
void sortWords(std::vector<Item>& items, Id id, Carried carried) {
  std::stable_sort(items.begin(), items.end(), [&](const Item& a, const Item& b) {
    return wordPriority(id(a), carried(a)) < wordPriority(id(b), carried(b));
  });
}

// A page repeats common commands but never duplicates one within that page.
// It only selects actions supplied by the installed package.
template<class Item, class Word, class Page>
std::vector<Item> actionsForPage(const std::vector<Item>& actions, int page, Word wordOf, Page itemPage) {
  std::vector<Item> result;
  for (const auto& item : actions)
    if (commonAction(wordOf(item)) || itemPage(item) == page) result.push_back(item);
  sortActions(result, wordOf);
  return result;
}
}  // namespace textadv_ui::choiceorder
