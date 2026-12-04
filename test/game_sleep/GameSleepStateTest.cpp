#include "GameSleepState.h"
#include "activities/games/sokoban/SokobanSleepSnapshot.h"
#include <cassert>
#include <iostream>
int main(){
  GameSleepState state;
  assert(!state.valid());
  for(const auto* name:{"Sudoku","Sokoban","Kakuro","Hangman","Fifteen","PegSolitaire","Delve","Lamplighter","CaseFiles"}){
    state={};state.activity=name;assert(state.valid());
  }
  state.activity="Home";assert(!state.valid());state.activity="GameStore";assert(!state.valid());
  state={"TextAdventure","/games/textadv/zork1-ru.pgt","Зорк I","ru","",0};assert(state.valid());
  state.path="/games/textadv/../../bad.pgt";assert(!state.valid());
  state.path="/games/textadv/zork1-ru.save";assert(!state.valid());
  state.path="/games/textadv/zork1-ru.pgt";state.option=2;assert(!state.valid());state.option=0;
  state.payload=std::string(2049,'x');assert(!state.valid());
  state={"LuaGame","/games/apps/yoga.pga","Йога","ru","",0};assert(state.valid());
  state.path="/games/apps/../yoga.pga";assert(!state.valid());
  state.path="/games/textadv/yoga.pga";assert(!state.valid());
  state.path="/games/apps/yoga.pgt";assert(!state.valid());
  const char* level[]={"######","#@ $.#","#    #","######"};
  SokobanBoard original,board;
  assert(original.loadFromStrings(level,4));assert(board.loadFromStrings(level,4));
  assert(board.movePlayer(0,1));assert(board.movePlayer(0,1));
  const auto data=sokoban_sleep::encode(board,12,2);
  int moves=0;assert(sokoban_sleep::restore(data,12,original,moves));
  assert(moves==2 && original.pushes==1 && original.playerC==3 && original.isWin());
  for(int r=0;r<board.rows;++r)for(int c=0;c<board.cols;++c)assert(original.cells[r][c]==board.cells[r][c]);
  assert(!sokoban_sleep::restore(data,11,original,moves));
  assert(!sokoban_sleep::restore(data.substr(0,data.size()-1),12,original,moves));
  auto corrupted=data;corrupted.back()='7';assert(!sokoban_sleep::restore(corrupted,12,original,moves));
  assert(!sokoban_sleep::restore("-1,1,1,1,1,20,40:bad",12,original,moves));
  std::cout<<"PASS 10 game routes, invalid route/path/payload, Sokoban board/player/moves/pushes resume and corruption rejection\n";
}
