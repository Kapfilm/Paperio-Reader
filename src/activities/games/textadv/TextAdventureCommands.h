#pragma once
#include "TextAdventureLabels.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace textadv_ui {
// ASCII and Cyrillic case folding suffices for the bundled Russian vocabulary.
inline std::string lower(std::string text) {
  std::string result;
  for (size_t i = 0; i < text.size();) {
    const unsigned char lead = text[i++];
    uint32_t cp = lead;
    if (lead >= 0xc0 && lead < 0xe0 && i < text.size()) cp = ((lead & 31u) << 6) | (static_cast<unsigned char>(text[i++]) & 63u);
    else if (lead >= 0xe0 && lead < 0xf0 && i + 1 < text.size()) {
      cp = (lead & 15u) << 12;
      cp |= (static_cast<unsigned char>(text[i++]) & 63u) << 6;
      cp |= static_cast<unsigned char>(text[i++]) & 63u;
    }
    if (cp >= 'A' && cp <= 'Z') cp += 32;
    if (cp >= 0x410 && cp <= 0x42f) cp += 32;
    if (cp == 0x401) cp = 0x451;
    if (cp < 128) result += static_cast<char>(cp);
    else if (cp < 2048) { result += static_cast<char>(0xc0 | (cp >> 6)); result += static_cast<char>(0x80 | (cp & 63)); }
    else { result += static_cast<char>(0xe0 | (cp >> 12)); result += static_cast<char>(0x80 | ((cp >> 6) & 63)); result += static_cast<char>(0x80 | (cp & 63)); }
  }
  return result;
}
inline bool boundary(char c) { return c == ' ' || c == '\t' || c == ',' || c == '.' || c == '!' || c == '?' || c == '\n' || c == '"'; }
inline bool containsPhrase(const std::string& text, const std::string& phrase) {
  if (phrase.empty()) return false;
  size_t p = 0;
  while ((p = text.find(phrase, p)) != std::string::npos) {
    if ((p == 0 || boundary(text[p - 1])) && (p + phrase.size() == text.size() || boundary(text[p + phrase.size()]))) return true;
    ++p;
  }
  return false;
}
// Longest phrases win: "почтовый ящик" is one dictionary object, not two
// independently translated tokens. Unknown Cyrillic input is reported, never
// silently stripped or sent as bytes to an English Z-machine dictionary.
inline int commandPriority(const std::string& token) {
  for (const auto* preferred : {"in", "on", "with", "from", "to", "all", "look", "examine", "inventory",
                                 "take", "drop", "put", "give", "say", "hit", "kill", "attack", "read", "open", "close",
                                 "wait", "yes", "no", "turn on", "turn off", "pump up"})
    if (token == preferred) return 20;
  return token.size() > 6 ? 1 : 0;
}
inline bool toStoryCommand(const std::string& input, const textadv_ui::CommandLabels& labels,
                           std::string& output) {
  std::vector<std::pair<std::string,std::string>> aliases;
  for (const auto& entry : labels) aliases.emplace_back(lower(entry.second), entry.first);
  aliases.emplace_back("внутрь", "in");
  std::stable_sort(aliases.begin(), aliases.end(), [](const auto& a, const auto& b) {
    if (a.first.size() != b.first.size()) return a.first.size() > b.first.size();
    return commandPriority(a.second) > commandPriority(b.second);
  });
  const auto text = lower(input);
  output.clear();
  size_t i = 0;
  while (i < text.size()) {
    bool matched = false;
    if (i == 0 || boundary(text[i - 1])) for (const auto& alias : aliases) {
      if (!alias.first.empty() && text.compare(i, alias.first.size(), alias.first) == 0 &&
          (i + alias.first.size() == text.size() || boundary(text[i + alias.first.size()]))) {
        output += alias.second; i += alias.first.size(); matched = true; break;
      }
    }
    if (matched) continue;
    if (static_cast<unsigned char>(text[i]) >= 128) { output.clear(); return false; }
    output += text[i++];
  }
  return true;
}
// Zork II treats speech as a quoted continuation of SAY/ANSWER. The picker
// supplies words, so add quotation marks after translation, including actor speech.
inline std::string quotedSpeech(std::string command) {
  const auto comma=command.find(',');
  size_t start=comma==std::string::npos?0:comma+1;
  while(start<command.size() && command[start]==' ')++start;
  for(const auto* verb:{"say ","answer "}) {
    const std::string prefix=verb;
    if(command.compare(start,prefix.size(),prefix)==0) {
      const auto argument=start+prefix.size();
      if(argument<command.size() && command[argument]!='"')
        return command.substr(0,argument)+"\""+command.substr(argument)+"\"";
    }
  }
  return command;
}
inline std::string displayCommand(const std::string& input, const textadv_ui::CommandLabels& labels) {
  if (input == "in") return "внутрь";
  std::vector<std::pair<std::string,std::string>> phrases(labels.begin(), labels.end());
  std::stable_sort(phrases.begin(), phrases.end(), [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
  std::string output;
  for (size_t i = 0; i < input.size();) {
    bool matched = false;
    if (i == 0 || boundary(input[i - 1])) for (const auto& phrase : phrases) {
      if (!phrase.first.empty() && input.compare(i, phrase.first.size(), phrase.first) == 0 &&
          (i + phrase.first.size() == input.size() || boundary(input[i + phrase.first.size()]))) {
        output += phrase.second; i += phrase.first.size(); matched = true; break;
      }
    }
    if (!matched) output += input[i++];
  }
  return output;
}

inline void eraseLastCommandWord(std::string& command, const textadv_ui::CommandLabels& labels) {
  while (!command.empty() && command.back() == ' ') command.pop_back();
  if (command.empty()) return;
  // A displayed action such as "включить" is the two-token phrase "turn on".
  // Delete that card as a whole rather than leave a different action, "turn".
  size_t removeAt = command.find_last_of(' ');
  removeAt = removeAt == std::string::npos ? 0 : removeAt + 1;
  for (const auto& entry : labels) {
    const auto& token = entry.first;
    if (token.find(' ') == std::string::npos || token.size() > command.size()) continue;
    const size_t at = command.size() - token.size();
    if (at <= removeAt && (at == 0 || command[at - 1] == ' ') && command.compare(at, token.size(), token) == 0)
      removeAt = at;
  }
  command.resize(removeAt);
  while (!command.empty() && command.back() == ' ') command.pop_back();
}

}
