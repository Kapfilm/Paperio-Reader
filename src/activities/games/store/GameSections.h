#pragma once
#include "GameStoreModel.h"
#include <algorithm>


namespace game_store {
enum class Section { Text, Puzzle, Other, Tools };
inline Section sectionFor(const Game& game) {
  if (game.runtime=="zmachine") return Section::Text;
  for (const char* id : {"yoga","fifteen","kakuro","sudoku","sokoban","lamplighter","casefiles","witness"})
    if (game.id==id) return Section::Puzzle;
  return Section::Other;
}
inline const char* sectionName(Section section) {
  switch (section) {
    case Section::Text: return "ТЕКСТОВЫЕ ПРИКЛЮЧЕНИЯ";
    case Section::Puzzle: return "ГОЛОВОЛОМКИ";
    case Section::Other: return "ДРУГИЕ ИГРЫ";
    default: return "УПРАВЛЕНИЕ";
  }
}
inline int gameRank(const Game& game) {
  if (game.id=="planetfall-ru") return 0;
  if (game.id=="zork1-ru") return 1;
  if (game.id=="zork2-ru") return 2;
  if (game.id=="zork3-ru") return 3;
  return 4+static_cast<int>(sectionFor(game));
}
inline void prepareTitles(std::vector<Game>& games) {
  for (auto& game : games) {
    if(game.id=="zork1-ru") game.title="Zork I: Великая подземная империя";
    if(game.id=="zork3-ru") game.title="Zork III: Хозяин Подземелья";
    if(game.id=="zork2-ru") game.title="Zork II: Волшебник Фробозза";
  }
}
// Repeat a heading on page boundaries without introducing selectable rows.
template<class SectionAt>
inline int headingCount(int start,int end,SectionAt at) {
  int count=0;
  for(int i=start;i<end;++i) if(i==start || at(i)!=at(i-1)) ++count;
  return count;
}
template<class SectionAt>
inline int pageCapacity(int height,int row,int heading,int size,SectionAt at) {
  for(int n=5;n>1;--n){
    bool fits=true;
    for(int start=0;start<size;start+=n){
      const int end=std::min(start+n,size);
      if((end-start)*row+headingCount(start,end,at)*heading>height){fits=false;break;}
    }
    if(fits)return n;
  }
  return 1;
}
} // namespace game_store
