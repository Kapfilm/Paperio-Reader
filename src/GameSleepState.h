#pragma once
#include <string>

// Only named built-in routes are accepted; this is data, never a saved pointer.
struct GameSleepState {
  std::string activity, path, title, language, payload;
  int option = 0;
  bool valid() const {
    if (payload.size() > 2048 || option < 0 || option > 1) return false;
    if (activity == "TextAdventure" || activity == "LuaGame") {
      const std::string prefix = activity=="LuaGame"?"/games/apps/":"/games/textadv/";
      return path.size() > prefix.size()+4 && path.size() < 160 && path.rfind(prefix,0)==0 &&
             path.find('/',prefix.size())==std::string::npos && path.find("..") == std::string::npos &&
             path.compare(path.size()-4,4,activity=="LuaGame"?".pga":".pgt")==0 && title.size() <= 256 && language.size() <= 16;
    }
    if (!path.empty()) return false;
    for (const auto* name : {"Sudoku","Sokoban","Kakuro","Hangman","Fifteen","PegSolitaire","Delve","Lamplighter","CaseFiles"})
      if (activity == name) return true;
    return false;
  }
};
