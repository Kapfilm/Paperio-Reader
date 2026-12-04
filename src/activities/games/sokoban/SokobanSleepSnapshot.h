#pragma once
#include <cstdio>
#include <string>
#include "SokobanBoard.h"
namespace sokoban_sleep {
inline std::string encode(const SokobanBoard& board,int level,int moves) {
  std::string data=std::to_string(level)+","+std::to_string(moves)+","+std::to_string(board.pushes)+","+
                   std::to_string(board.playerR)+","+std::to_string(board.playerC)+","+
                   std::to_string(board.rows)+","+std::to_string(board.cols)+":";
  for(int r=0;r<board.rows;++r)for(int c=0;c<board.cols;++c)data+=char('0'+board.cells[r][c]);
  return data;
}
// Validate the whole payload against the immutable level before changing it.
inline bool restore(const std::string& data,int level,SokobanBoard& board,int& moves) {
  if(data.empty() || data.size()>2048)return false;
  int savedLevel=0,savedMoves=0,pushes=0,row=0,col=0,rows=0,cols=0,start=0;
  if(std::sscanf(data.c_str(),"%d,%d,%d,%d,%d,%d,%d:%n",&savedLevel,&savedMoves,&pushes,&row,&col,&rows,&cols,&start)!=7 ||
     start<=0 || savedLevel!=level || rows!=board.rows || cols!=board.cols || row<0 || row>=rows || col<0 || col>=cols ||
     savedMoves<0 || pushes<0 || data.size()!=size_t(start+rows*cols))return false;
  int players=0,boxes=0,originalBoxes=0;
  auto terrain=[](SokobanBoard::Cell cell) {
    if(cell==SokobanBoard::BOX || cell==SokobanBoard::PLAYER)return SokobanBoard::FLOOR;
    if(cell==SokobanBoard::BOX_ON_TARGET || cell==SokobanBoard::PLAYER_ON_TARGET)return SokobanBoard::TARGET;
    return cell;
  };
  for(int r=0;r<rows;++r)for(int c=0;c<cols;++c) {
    const int value=data[start+r*cols+c]-'0';
    if(value<0 || value>SokobanBoard::PLAYER_ON_TARGET || terrain(static_cast<SokobanBoard::Cell>(value))!=terrain(board.cells[r][c]))return false;
    if(value==SokobanBoard::PLAYER || value==SokobanBoard::PLAYER_ON_TARGET){++players;if(r!=row || c!=col)return false;}
    if(value==SokobanBoard::BOX || value==SokobanBoard::BOX_ON_TARGET)++boxes;
    if(board.cells[r][c]==SokobanBoard::BOX || board.cells[r][c]==SokobanBoard::BOX_ON_TARGET)++originalBoxes;
  }
  if(players!=1 || boxes!=originalBoxes)return false;
  for(int r=0;r<rows;++r)for(int c=0;c<cols;++c)board.cells[r][c]=static_cast<SokobanBoard::Cell>(data[start+r*cols+c]-'0');
  board.playerR=row;board.playerC=col;board.pushes=pushes;moves=savedMoves;
  return true;
}
}
