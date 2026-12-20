#pragma once
#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <string_view>
#include <vector>

namespace textadv_ui::planetfall {
using Word = std::string_view;

// Release 37. The ship sequence uses WAIT, ENTER and STAND. Doors, Floyd
// and machinery recur throughout the story. Keep the picker page sizes.
inline constexpr Word frequent[] = {
    "take", "drop", "open", "wait", "look", "inventory", "examine", "push",
    "enter", "stand", "exit", "read", "put", "close", "insert", "eat", "drink",
    "floyd,", "turn on", "turn off", "time", "score", "sleep", "unlock", "give",
    "slide", "set", "type", "turn", "ask", "tell", "show"};
inline auto rank(Word token) {
  return std::find(std::begin(frequent), std::end(frequent), token) - std::begin(frequent);
}

template <typename Action>
std::vector<Action> actionsForPage(const std::vector<Action>& actions, int page) {
  std::vector<Action> result;
  for (const auto& action : actions) {
    const Word token = action.word;
    int target = action.page;
    if (token == "stand" || token == "insert" || token == "push") target = 0;
    if (token == "time" || token == "score" || token == "sleep") target = 1;
    // A smaller custom package might not include a second page.
    if (target == 1 && action.page == 0 &&
        std::none_of(actions.begin(), actions.end(), [](const auto& a) { return a.page == 1; }))
      target = 0;
    if (target == page)
      result.push_back(action);
  }
  std::stable_sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
    return rank(a.word) < rank(b.word);
  });
  return result;
}

inline bool among(Word word, std::initializer_list<Word> list) {
  return std::find(list.begin(), list.end(), word) != list.end();
}

// Rank visible objects only. Inventory matters for DROP, but it must not
// bury the room's door, safety web or controls when they're needed.
inline int wordPriority(Word word, bool carried, Word draft) {
  const auto comma = draft.find(',');
  if (comma != Word::npos) draft.remove_prefix(comma + 1);
  while (!draft.empty() && draft.front() == ' ') draft.remove_prefix(1);
  const auto head = draft.substr(0, draft.find(' '));
  const auto tail = draft.substr(draft.rfind(' ') + 1);
  const auto noun = word.substr(word.rfind(' ') + 1);
  const bool door = among(noun, {"door", "bulkhead", "padloc"});
  const bool target = among(tail, {"in","into","through","on","to","at","with"});
  if (target) {
    if (tail == "to" && word == "floyd") return 0;
    if (tail == "with" && carried) return 0;
    if (among(noun, {"slot","reader","hole","crack","panel","box","kit"})) return 1;
  } else {
    if (among(head, {"open","close","unlock","lock"}) && door) return 0;
    if (among(head, {"enter","sit","lie"}) && among(noun,{"web","car","bunk","booth","pod"})) return 0;
    if (head == "push" && noun == "button") return 0;
    if (head == "pull" && noun == "lever") return 0;
    if (among(head, {"ask","tell","follow","hello"}) && word == "floyd") return 0;
    if (among(head, {"slide","insert"}) && carried && noun == "card") return 0;
    if (head == "read" && among(noun, {"paper","memo","brochu","spool","plaque","card"})) return 0;
    if (head == "drink" && among(noun, {"cantee","liquid","bottle"})) return 0;
    if (head == "eat" && among(noun, {"celery","goo","liquid"})) return 0;
    if (head == "take" && carried) return 90;
    if (among(head, {"drop","put","give","show","insert","wear","throw"}) && !carried) return 80;
  }
  if (word == "floyd") return 2;
  if (among(noun, {"kit","card","key","web","button","ladder","cantee","laser"})) return 3;
  if (door) return 4;
  if (among(noun, {"me","all","floor"})) return 70;
  return carried ? 5 : 6;
}
}  // namespace textadv_ui::planetfall
