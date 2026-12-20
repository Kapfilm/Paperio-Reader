#pragma once
#include "GameMenuIcons.h"
#include <string>

inline int gameMenuIconForId(const std::string& id) {
  if(id=="sudoku")return 0;
  if(id=="sokoban")return 1;
  if(id=="kakuro")return 2;
  if(id=="hangman")return 3;
  if(id=="fifteen")return 4;
  if(id=="yoga")return 5;
  if(id=="delve")return 6;
  if(id=="lamplighter")return 7;
  if(id=="casefiles")return 8;
  if(id=="zork1" || id=="zork1-ru")return GAME_ICON_ZORK;
  if(id=="zork2-ru")return GAME_ICON_ZORK2;
  if(id=="zork3-ru")return GAME_ICON_ZORK3;
  if(id=="witness")return GAME_ICON_WITNESS;
  return -1;
}
