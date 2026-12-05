#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include "activities/games/sudoku/SudokuBoard.h"
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <array>
#include <algorithm>
namespace {
std::string source(){std::ifstream f(SUDOKU_SOURCE_PATH);return {std::istreambuf_iterator<char>(f),{}};}
std::string tested(){return source()+R"lua(
local normal_event=event
function event(key)
 local a,b=key:match('^test%-place:(%d+):(%d+)$')
 if a then place(tonumber(a),tonumber(b));return end
 a=key:match('^test%-new:(%d+)$');if a then newGame(tonumber(a));return end
 if key=='test-notes' then S.notesMode=not S.notesMode;return end
 if key=='test-hint' then hint();return end
 if key=='test-undo' then undo();return end
 if key=='test-probe' then paper.save('probe',boardBytes());return end
 if key=='test-stats' then paper.save('probe-stats',statsBytes());return end
 if key=='test-one-away' then for i=1,81 do if S.fixed[i]==0 then S.user[i]=S.solution[i];S.notes[i]=0 end end;for i=1,81 do if S.fixed[i]==0 then S.cursor=i;S.user[i]=0;break end end;S.screen='playing';S.recorded=false;return end
 if key=='test-finish' then place(S.cursor,S.solution[S.cursor]);return end
 normal_event(key)
end
)lua";}
struct App {
 paperio_apps::LuaGameRuntime vm;std::map<std::string,std::string> disk;std::string error;uint64_t time=100;bool failed=false;
 App(){vm.setClock([this]{return time;});vm.setStorage([this](const std::string& key){return disk[key];},[this](const std::string& key,const std::string& bytes){if(failed)return false;disk[key]=bytes;return true;});EXPECT_TRUE(vm.load(tested(),error))<<error;}
 void init(const std::string& saved="",bool resume=false){ASSERT_TRUE(vm.init(saved,resume,error))<<error;}
 void event(const std::string& key){ASSERT_TRUE(vm.event(key,error))<<key<<": "<<error;}
 void pump(){for(int i=0;i<20000&&vm.wantsTick();++i){ASSERT_TRUE(vm.event("tick",error))<<error;}ASSERT_FALSE(vm.wantsTick())<<"generation did not finish";}
 std::string state(){std::string s;EXPECT_TRUE(vm.serialize(s,error))<<error;return s;}
 std::string board(){event("test-probe");return disk["probe"];}
};
std::array<int,81> cells(const std::string& b,int offset){std::array<int,81>a{};for(int i=0;i<81;++i)a[i]=uint8_t(b[offset+i]);return a;}
int solutions(std::array<int,81>& b,int limit=2){
 int best=-1,mask=0,count=10;
 for(int i=0;i<81;++i)if(!b[i]){int used=0,r=i/9,c=i%9;for(int n=0;n<9;++n){used|=1<<b[r*9+n];used|=1<<b[n*9+c];used|=1<<b[(r/3*3+n/3)*9+c/3*3+n%3];}int bits=1022&~used,n=0;for(int j=1;j<10;++j)n+=(bits>>j)&1;if(!n)return 0;if(n<count){best=i;mask=bits;count=n;}if(n==1)break;}
 if(best<0)return 1;
 int total=0;
 for(int n=1;n<=9&&total<limit;++n)if(mask&(1<<n)){b[best]=n;
 total+=solutions(b,limit-total);
 b[best]=0;
 }
 return total;
}
std::string legacy(){
 const std::string puzzle="530070000600195000098000060800060003400803001700020006060000280000419005000080079";
 const std::string answer="534678912672195348198342567859761423426853791713924856961537284287419635345286179";
 std::string b;for(int n:{1,1,17,0,4,4,0,0,3})b.push_back(n);for(char c:puzzle)b.push_back(c-'0');b.append(81,0);b.append(162,0);for(char c:answer)b.push_back(c-'0');return b;
}
uint16_t le16(const std::string&s,size_t p){return uint8_t(s[p])+(uint16_t(uint8_t(s[p+1]))<<8);}
}
TEST(SudokuExternal, RealIncrementalGeneratorProducesUniqueVariedBoardsForEveryDifficulty){
 App a;a.init();std::map<std::string,bool> seen;
 for(int difficulty=0;difficulty<3;++difficulty)for(int n=0;n<8;++n){a.event("test-new:"+std::to_string(difficulty));ASSERT_TRUE(a.vm.wantsTick());a.pump();auto b=a.board();ASSERT_EQ(b.size(),414u);EXPECT_EQ(uint8_t(b[1]),difficulty);auto puzzle=cells(b,9);int holes=std::count(puzzle.begin(),puzzle.end(),0);EXPECT_LE(holes,(std::array<int,3>{38,46,52})[difficulty]);EXPECT_GE(holes,difficulty==0?38:difficulty==1?42:45);EXPECT_EQ(solutions(puzzle),1);auto answer=cells(b,333);EXPECT_EQ(solutions(answer),1);EXPECT_FALSE(seen[b.substr(9,81)]);seen[b.substr(9,81)]=true;}
}
TEST(SudokuExternal, NativeBoardEntryNotesUndoAndReloadRemainIdentical){
 App a;a.disk["sudoku"]=legacy();a.init("",true);auto raw=a.board();SudokuBoard board;
 for(int i=0;i<81;++i){board.fixed[i]=uint8_t(raw[9+i]);board.user[i]=0;board.notes[i]=0;board.solution[i]=uint8_t(raw[333+i]);}
 std::mt19937 rng(0x53444b);for(int n=0;n<300;++n){int i=rng()%81,d=rng()%10;auto before=a.state();a.event("test-place:"+std::to_string(i+1)+":"+std::to_string(d));board.placeDigit(i/9,i%9,d);auto b=a.board();for(int j=0;j<81;++j)EXPECT_EQ(uint8_t(b[90+j]),board.user[j]);if(n%25==0){auto saved=a.state();ASSERT_TRUE(a.vm.init(saved,true,a.error))<<a.error;EXPECT_EQ(a.state(),saved);}}
 a.event("test-notes");for(int i=0;i<81;++i)if(!board.fixed[i]){a.event("test-place:"+std::to_string(i+1)+":0");board.erase(i/9,i%9);a.event("test-place:"+std::to_string(i+1)+":3");board.toggleNote(i/9,i%9,3);auto b=a.board();EXPECT_EQ(le16(b,171+i*2),board.notes[i]);a.event("test-undo");b=a.board();EXPECT_EQ(le16(b,171+i*2),0);break;}
}
TEST(SudokuExternal, LegacyFallbackValidatesCursorNotesAndSolution){
 for(const auto& suffix:{"","-backup","-temporary"}){App a;auto bad=legacy();bad[5]=9;a.disk["sudoku"]=bad;a.disk["sudoku"+std::string(suffix)]=legacy();a.init("",true);EXPECT_EQ(a.board(),legacy());}
 for(int index:{4,5,413}){App a;auto bad=legacy();bad[index]=char(255);a.disk["sudoku"]=bad;a.init();auto s=a.state();EXPECT_EQ(uint8_t(s[442]),0);}
}
TEST(SudokuExternal, TimerPausesInMenuGenerationAndSleepAndStatisticsCountOnce){
 App a;a.disk["sudoku"]=legacy();a.init("",true);a.time+=10;a.event("left");EXPECT_EQ(le16(a.board(),2),27);a.event("back");a.time+=100;a.event("right");EXPECT_EQ(le16(a.board(),2),27);a.event("back");a.time+=5;auto saved=a.state();a.time+=10000;a.init(saved,true);EXPECT_EQ(le16(a.board(),2),32);
 a.event("test-one-away");a.time+=3;a.event("test-finish");a.event("test-stats");auto stats=a.disk["probe-stats"];EXPECT_EQ(le16(stats,9),1);auto win=a.state();a.init(win,true);a.event("test-finish");a.event("test-stats");EXPECT_EQ(a.disk["probe-stats"],stats);
}
TEST(SudokuExternal, GenerationCanBeCancelledAndPersistsOnlyPreviousValidGame){
 App a;a.disk["sudoku"]=legacy();a.init("",true);auto before=a.state();a.event("test-new:2");ASSERT_TRUE(a.vm.wantsTick());EXPECT_EQ(a.state(),before);for(int n=0;n<3;++n)a.event("tick");a.event("back");EXPECT_FALSE(a.vm.wantsTick());EXPECT_EQ(a.board(),legacy());
}
TEST(SudokuExternal, HintsAreLimitedAndSaveFailureBlocksExitOrNewGame){
 App a;a.disk["sudoku"]=legacy();a.init("",true);for(int n=0;n<4;++n)a.event("test-hint");EXPECT_EQ(uint8_t(a.board()[8]),0);auto before=a.state();a.failed=true;a.event("long_back");EXPECT_FALSE(a.vm.exitRequested());a.event("test-new:0");EXPECT_FALSE(a.vm.wantsTick());EXPECT_EQ(a.state(),before);
}
TEST(SudokuExternal, NavigationDoesNotRewriteLegacyBoardOrStatistics){
 App a;a.disk["sudoku"]=legacy();a.init("",true);const auto board=a.disk["sudoku"];for(int n=0;n<50;++n)a.event("right");EXPECT_EQ(a.disk["sudoku"],board);EXPECT_EQ(a.disk["sudoku-stats"],"");
}
