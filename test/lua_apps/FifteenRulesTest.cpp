#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <map>
#include <random>

namespace {
std::string source(){std::ifstream f(FIFTEEN_SOURCE_PATH,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
std::string legacy(const std::array<uint8_t,16>& board,uint32_t moves){
 std::string b(1,1);for(auto v:board)b.push_back(v);for(int i=0;i<4;++i)b.push_back((moves>>(8*i))&255);return b;
}
std::array<uint8_t,16> almostSolved(){return {1,2,3,4,5,6,7,8,9,10,11,12,13,14,0,15};}
uint32_t movesOf(const std::string& s){return uint8_t(s[8])+(uint32_t(uint8_t(s[9]))<<8)+(uint32_t(uint8_t(s[10]))<<16)+(uint32_t(uint8_t(s[11]))<<24);}
void checkBoard(paperio_apps::LuaGameRuntime& vm,const std::array<uint8_t,16>& board,uint32_t moves){
 std::string state,error;ASSERT_TRUE(vm.serialize(state,error))<<error;ASSERT_GE(state.size(),30u);EXPECT_EQ(state.substr(0,4),std::string("FIF\1",4));
 for(size_t i=0;i<board.size();++i)EXPECT_EQ(uint8_t(state[12+i]),board[i]);
 EXPECT_EQ(movesOf(state),moves);
}
}
TEST(FifteenExternalApplication, BothControlModesMatchNativeMovesIncludingBlockedEdgesAndRestore){
 std::mt19937 rng(20261202);const std::array<const char*,4> keys={"up","down","left","right"};
 for(int mode=0;mode<2;++mode){
  std::map<std::string,std::string> storage{{"fifteen",legacy(almostSolved(),10)},{"fifteen-prefs",std::string({1,char(mode)})}};
  paperio_apps::LuaGameRuntime vm;std::string error;
  vm.setStorage([&](const std::string& key){return storage[key];},[&](const std::string& key,const std::string& bytes){storage[key]=bytes;return true;});
  ASSERT_TRUE(vm.load(source(),error))<<error;ASSERT_TRUE(vm.init("",true,error))<<error;
  auto board=almostSolved();int blank=14;uint32_t moves=10;
  for(int step=0;step<500;++step){
   int d=int(rng()%4);const int sign=mode?-1:1;const int dr=d==0?-sign:d==1?sign:0;const int dc=d==2?-sign:d==3?sign:0;
   int row=blank/4+dr,col=blank%4+dc;
   if(row>=0 && row<4 && col>=0 && col<4){int next=row*4+col;std::swap(board[blank],board[next]);blank=next;++moves;}
   ASSERT_TRUE(vm.event(keys[d],error))<<error;checkBoard(vm,board,moves);
   const std::array<uint8_t,16> solved={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,0};
   if(board==solved){ASSERT_TRUE(vm.event("undo",error));std::swap(board[blank],board[blank-dr*4-dc]);blank-=dr*4+dc;--moves;checkBoard(vm,board,moves);}
   if(step%13==0){std::string saved;ASSERT_TRUE(vm.serialize(saved,error));ASSERT_TRUE(vm.init(saved,true,error))<<error;checkBoard(vm,board,moves);}
  }
 }
}
TEST(FifteenExternalApplication, ShuffleAlwaysProducesSolvableUnsolvedPermutationAndUndoRestoresEveryMove){
 for(int game=0;game<48;++game){
  paperio_apps::LuaGameRuntime vm;std::string error;
  vm.setStorage([](const std::string&){return std::string();},[](const std::string&,const std::string&){return true;});
  ASSERT_TRUE(vm.load(source(),error));ASSERT_TRUE(vm.init("",false,error));ASSERT_TRUE(vm.event("confirm",error))<<error;
  std::string initial;ASSERT_TRUE(vm.serialize(initial,error));ASSERT_EQ(initial.size(),30u);EXPECT_EQ(uint8_t(initial[7]),1);EXPECT_EQ(movesOf(initial),0u);
  std::array<bool,16> seen{};int inversions=0,blank=0;
  for(int i=0;i<16;++i){const int v=uint8_t(initial[12+i]);ASSERT_LT(v,16);EXPECT_FALSE(seen[v]);seen[v]=true;if(!v)blank=i;else for(int j=0;j<i;++j)if(uint8_t(initial[12+j])>v)++inversions;}
  EXPECT_EQ((inversions+4-blank/4)%2,1);EXPECT_NE(initial.substr(12,16),std::string("\1\2\3\4\5\6\7\10\11\12\13\14\15\16\17\0",16));
  const char* direction=blank>=4?"up":"down";ASSERT_TRUE(vm.event(direction,error));ASSERT_TRUE(vm.event("undo",error));std::string restored;ASSERT_TRUE(vm.serialize(restored,error));EXPECT_EQ(restored,initial);
 }
}
TEST(FifteenExternalApplication, LegacyBackupAndPreferencesMigrateWithoutReplacingWithNewGame){
 for(const char* suffix:{"","-backup","-temporary"}){
  std::map<std::string,std::string> storage{{std::string("fifteen")+suffix,legacy(almostSolved(),1234)},{std::string("fifteen-prefs")+suffix,std::string({1,1})}};
  paperio_apps::LuaGameRuntime vm;std::string error;vm.setStorage([&](const std::string& key){return storage[key];},[](const std::string&,const std::string&){return true;});
  ASSERT_TRUE(vm.load(source(),error));ASSERT_TRUE(vm.init("bad",true,error))<<error;checkBoard(vm,almostSolved(),1234);std::string state;ASSERT_TRUE(vm.serialize(state,error));EXPECT_EQ(uint8_t(state[4]),1);EXPECT_EQ(uint8_t(state[5]),1);
 }
}
TEST(FifteenExternalApplication, VictoryThenUndoPreservesPartiallySolvedGameAndHistoryAcrossReload){
 std::map<std::string,std::string> storage{{"fifteen",legacy(almostSolved(),42)}};
 paperio_apps::LuaGameRuntime vm;std::string error;vm.setStorage([&](const std::string& k){return storage[k];},[&](const std::string& k,const std::string& b){storage[k]=b;return true;});
 ASSERT_TRUE(vm.load(source(),error));ASSERT_TRUE(vm.init("",true,error));ASSERT_TRUE(vm.event("right",error));std::string state;ASSERT_TRUE(vm.serialize(state,error));EXPECT_EQ(uint8_t(state[5]),4);EXPECT_EQ(uint8_t(state[7]),0);EXPECT_EQ(movesOf(state),43u);
 ASSERT_TRUE(vm.init(state,true,error));ASSERT_TRUE(vm.event("undo",error));checkBoard(vm,almostSolved(),42);EXPECT_EQ(storage["fifteen"],legacy(almostSolved(),42));
}
TEST(FifteenExternalApplication, CorruptUnsolvableBoardIsRejectedAndFailedStorageBlocksExit){
 auto bad=almostSolved();std::swap(bad[0],bad[1]);
 paperio_apps::LuaGameRuntime vm;std::string error;vm.setStorage([&](const std::string& k){return k=="fifteen"?legacy(bad,99):std::string();},[](const std::string&,const std::string&){return false;});
 ASSERT_TRUE(vm.load(source(),error));ASSERT_TRUE(vm.init("",false,error));std::string state;ASSERT_TRUE(vm.serialize(state,error));EXPECT_EQ(uint8_t(state[7]),0);
 ASSERT_TRUE(vm.event("back",error));EXPECT_FALSE(vm.exitRequested());ASSERT_TRUE(vm.render(480,800,error));bool warning=false;for(const auto& c:vm.frame())if(c.text.find("сохранить")!=std::string::npos)warning=true;EXPECT_TRUE(warning);
}
TEST(FifteenExternalApplication, MenuControlsHelpAndConfirmedRestartUseOnlyRealButtons){
 paperio_apps::LuaGameRuntime vm;std::map<std::string,std::string> storage;std::string error;vm.setStorage([&](const std::string& k){return storage[k];},[&](const std::string& k,const std::string& b){storage[k]=b;return true;});
 ASSERT_TRUE(vm.load(source(),error));ASSERT_TRUE(vm.init("",false,error));
 ASSERT_TRUE(vm.event("down",error));ASSERT_TRUE(vm.event("confirm",error));EXPECT_EQ(storage["fifteen-prefs"],std::string({1,1}));
 ASSERT_TRUE(vm.event("down",error));ASSERT_TRUE(vm.event("confirm",error));ASSERT_TRUE(vm.render(480,800,error));ASSERT_TRUE(vm.event("back",error));ASSERT_TRUE(vm.event("up",error));ASSERT_TRUE(vm.event("up",error));ASSERT_TRUE(vm.event("confirm",error));
 std::string initial;ASSERT_TRUE(vm.serialize(initial,error));EXPECT_EQ(uint8_t(initial[5]),1);
 ASSERT_TRUE(vm.event("confirm",error));std::string dialog;ASSERT_TRUE(vm.serialize(dialog,error));EXPECT_EQ(uint8_t(dialog[5]),2);ASSERT_TRUE(vm.event("back",error));ASSERT_TRUE(vm.event("confirm",error));ASSERT_TRUE(vm.event("confirm",error));ASSERT_TRUE(vm.event("confirm",error));std::string after;ASSERT_TRUE(vm.serialize(after,error));EXPECT_EQ(uint8_t(after[5]),1);EXPECT_EQ(movesOf(after),0u);
}
