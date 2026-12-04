#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include "activities/games/sokoban/SokobanBoard.h"
#include "activities/games/sokoban/SokobanSleepSnapshot.h"
#include "activities/games/sokoban/levels_data.h"
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <queue>
#include <set>
namespace {
std::string source(){std::ifstream file(SOKOBAN_SOURCE_PATH);std::string s{std::istreambuf_iterator<char>(file),{}};return s+R"lua(
local normal_event=event
function event(key)
 local n=key:match('^test%-level%-(%d+)$');if n then setLevel(tonumber(n));return end
 local dir=key:match('^test%-move%-(%a+)$');if dir then S.screen='playing'
  if dir=='up' then move(-1,0) elseif dir=='down' then move(1,0) elseif dir=='left' then move(0,-1) else move(0,1) end;if solved() then S.screen="won" end;return
 end
 normal_event(key);if S.screen=="playing" and solved() then S.screen="won" end
end
)lua";}
std::vector<size_t> offsets(){std::vector<size_t> out;size_t at=0;while(at<kLevelsBinSize){out.push_back(at);at+=2+kLevelsBin[at]*kLevelsBin[at+1];}return out;}
SokobanBoard nativeBoard(int level){auto at=offsets().at(level);SokobanBoard b;b.rows=kLevelsBin[at++];b.cols=kLevelsBin[at++];for(int r=0;r<b.rows;++r)for(int c=0;c<b.cols;++c){b.cells[r][c]=static_cast<SokobanBoard::Cell>(kLevelsBin[at++]);if(b.cells[r][c]==6||b.cells[r][c]==7){b.playerR=r;b.playerC=c;}}return b;}
std::string cells(const SokobanBoard& b){std::string s;for(int r=0;r<b.rows;++r)for(int c=0;c<b.cols;++c)s.push_back(char(b.cells[r][c]));return s;}
uint32_t get32(const std::string&s,size_t at){uint32_t n=0;for(int i=0;i<4;++i)n|=uint32_t(uint8_t(s[at+i]))<<(i*8);return n;}
void compare(paperio_apps::LuaGameRuntime& vm,const SokobanBoard& b,int level,int moves){std::string s,error;ASSERT_TRUE(vm.serialize(s,error))<<error;ASSERT_GE(s.size(),18u);EXPECT_EQ(s.substr(0,4),"SOK1");EXPECT_EQ(uint8_t(s[4])+256*uint8_t(s[5]),level);EXPECT_EQ(get32(s,6),unsigned(moves));EXPECT_EQ(get32(s,10),unsigned(b.pushes));EXPECT_EQ(s.substr(18,b.rows*b.cols),cells(b));}
struct Game {paperio_apps::LuaGameRuntime vm;std::map<std::string,std::string> saves;std::string error;bool fail=false;int writes=0;
 Game(){vm.setStorage([this](const std::string&key){return saves[key];},[this](const std::string&key,const std::string&data){++writes;if(fail)return false;saves[key]=data;return true;});EXPECT_TRUE(vm.load(source(),error))<<error;}
 void init(std::string s="",bool resume=false){ASSERT_TRUE(vm.init(s,resume,error))<<error;}
 void event(std::string key){ASSERT_TRUE(vm.event(key,error))<<key<<": "<<error;}
 std::string state(){std::string s;EXPECT_TRUE(vm.serialize(s,error))<<error;return s;}
};
}
TEST(SokobanExternal, EntireBankAndRandomMovementUndoAndReloadMatchNative){
 ASSERT_EQ(offsets().size(),155u);Game g;g.init();std::mt19937 random(48291);
 const char*names[]={"up","down","left","right"};const int dr[]={-1,1,0,0},dc[]={0,0,-1,1};
 for(int level=0;level<155;++level){SCOPED_TRACE(level);g.event("test-level-"+std::to_string(level));auto b=nativeBoard(level);int moves=0;compare(g.vm,b,level,moves);
  for(int step=0;step<120;++step){int key=random()%5;if(key==4){bool can=b.canUndo();b.undo();if(can)--moves;g.event("undo");}else{if(b.movePlayer(dr[key],dc[key]))++moves;g.event(std::string("test-move-")+names[key]);}compare(g.vm,b,level,moves);
   if(step%23==0){auto saved=g.state();g.init(saved,true);EXPECT_EQ(g.state(),saved);compare(g.vm,b,level,moves);}
  }
 }
}
TEST(SokobanExternal, TenStepUndoHistoryIsBoundedAndSurvivesFullVmReload){
 Game g;g.init();auto b=nativeBoard(154);g.event("test-level-154");int moves=0;std::mt19937 random(1234);const char*names[]={"up","down","left","right"};int dr[]={-1,1,0,0},dc[]={0,0,-1,1};
 for(int i=0;i<300;++i){int key=random()%4;if(b.movePlayer(dr[key],dc[key]))++moves;g.event(std::string("test-move-")+names[key]);}
 auto saved=g.state();EXPECT_LE(uint8_t(saved[17]),10);ASSERT_TRUE(g.vm.load(source(),g.error));g.init(saved,true);
 for(int i=0;i<15;++i){bool can=b.canUndo();b.undo();if(can)--moves;g.event("undo");compare(g.vm,b,154,moves);}
}
TEST(SokobanExternal, LegacyLevelFallbackAndOldQuickSleepBoardMigrateWithoutLosingCurrentSession){
 Game g;g.saves["sokoban"]=std::string(5,'\0');g.saves["sokoban-backup"]=std::string("\1\x20\0\0\0",5);g.init();compare(g.vm,nativeBoard(32),32,0);
 auto b=nativeBoard(0);int moves=0;for(auto key:std::vector<std::pair<int,int>>{{-1,0},{0,1},{0,1},{1,0},{-1,0}})if(b.movePlayer(key.first,key.second))++moves;
 g.saves["sokoban-sleep"]=sokoban_sleep::encode(b,0,moves);g.init("",true);compare(g.vm,b,0,moves);EXPECT_TRUE(g.saves["sokoban-sleep"].empty());ASSERT_FALSE(g.saves["session"].empty());
 auto saved=g.state();g.saves["sokoban-sleep"]=sokoban_sleep::encode(nativeBoard(2),2,0);g.init(saved,true);compare(g.vm,b,0,moves);
}
TEST(SokobanExternal, CorruptTerrainHistoryPlayersOrCountersNeverBecomeActiveState){
 Game g;g.init();auto original=g.state();
 for(int kind=0;kind<5;++kind){auto damaged=original;if(kind==0)damaged[18]=0;else if(kind==1)damaged[18]=6;else if(kind==2)damaged[4]=char(255);else if(kind==3)damaged[14]=2;else damaged[10]=1;g.init(damaged,true);compare(g.vm,nativeBoard(0),0,0);}
 g.event("test-move-up");auto state=g.state();if(uint8_t(state[17])){state.back()=char(7);g.init(state,true);compare(g.vm,nativeBoard(0),0,0);}
}
TEST(SokobanExternal, RealButtonsSelectLevelsSaveOnceAndRefuseExitOrReplacementWhenStorageFails){
 Game g;g.init();g.event("right");auto current=g.state();EXPECT_EQ(g.writes,0);g.event("confirm");g.event("down");g.fail=true;g.event("confirm");EXPECT_EQ(uint8_t(g.state()[4]),0);g.event("back");g.event("long_back");EXPECT_FALSE(g.vm.exitRequested());
 g.fail=false;g.event("confirm");g.event("down");g.event("confirm");compare(g.vm,nativeBoard(1),1,0);g.event("long_back");EXPECT_TRUE(g.vm.exitRequested());
}
TEST(SokobanExternal, SolvedLevelShowsVictoryAndNextButtonPreservesProgress){
 struct Node{SokobanBoard board;std::string path;};std::queue<Node> queue;std::set<std::string> seen;auto b=nativeBoard(0);queue.push({b,""});seen.insert(cells(b));std::string solution;
 const char keys[]={'u','d','l','r'};const int dr[]={-1,1,0,0},dc[]={0,0,-1,1};
 while(!queue.empty()&&seen.size()<20000){auto current=queue.front();queue.pop();if(current.board.isWin()){solution=current.path;break;}for(int i=0;i<4;++i){auto next=current.board;if(next.movePlayer(dr[i],dc[i])&&seen.insert(cells(next)).second)queue.push({next,current.path+keys[i]});}}
 ASSERT_FALSE(solution.empty());Game g;g.init();for(char c:solution)g.event(c=='u'?"up":c=='d'?"down":c=='l'?"left":"right");EXPECT_EQ(uint8_t(g.state()[14]),2);g.event("confirm");compare(g.vm,nativeBoard(1),1,0);EXPECT_EQ(g.saves["sokoban"],std::string("\1\1\0\0\0",5));
}
