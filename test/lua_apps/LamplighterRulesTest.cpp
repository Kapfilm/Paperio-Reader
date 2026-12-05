#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include "activities/games/lamplighter/LamplighterModel.h"
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>
namespace {
using Vm=paperio_apps::LuaGameRuntime;
std::string source(){std::ifstream f(LAMPLIGHTER_MODEL_SOURCE_PATH);return {std::istreambuf_iterator<char>(f),{}};}
std::string bytes(const std::vector<uint8_t>& b){return {b.begin(),b.end()};}
const char* adapter=R"lua(
local g=M.new();local mode='wire'
function init(saved)if #saved>0 then assert(g:decode(saved))end end
function event(key)
 mode='wire';local op,a,b=key:match('([^:]+):?([^:]*):?([^:]*)');a=tonumber(a);b=tonumber(b)
 if op=='open'then g:open(a,b)
 elseif op=='rotate'then g:rotate(a)
 elseif op=='lock'then g:toggleLock(a)
 elseif op=='undo'then g:undo()
 elseif op=='hint'then g:hint()
 elseif op=='restart'then g:restart()
 elseif op=='solve'then for i=0,g:cells()-1 do g.tiles[i+1]=g:solution(i)end;g:recordWin()
 elseif op=='info'then mode='info'
 elseif op=='inspect'then mode='inspect'
 end
end
function render()end
function serialize()
 if mode=='info'then
  local out={string.char(g:size(),g:source())}
  for i=0,g:cells()-1 do out[#out+1]=string.char(g:solution(i),g:initial(i))end
  return table.concat(out)
 elseif mode=='inspect'then
  local out={g:solved()and '1'or '0',g:lampCount(false),g:lampCount(true),g:completedCount(0),g:completedCount(1),g:completedCount(2)}
  local result=table.concat(out,',')..'|';local on=g:lit();for i=1,81 do result=result..(on[i]and '1'or '0')end;return result
 end;return g:encode()
end
)lua";
struct App {
 Vm vm;std::string error;
 App(){EXPECT_TRUE(vm.load(source()+adapter,error))<<error;EXPECT_TRUE(vm.init("",false,error))<<error;}
 void event(const std::string& key){ASSERT_TRUE(vm.event(key,error))<<key<<": "<<error;}
 std::string state(){std::string b;EXPECT_TRUE(vm.serialize(b,error))<<error;return b;}
};
std::string status(const lamplighter::Model& m){
 std::string s=std::to_string(m.solved())+","+std::to_string(m.lampCount(false))+","+std::to_string(m.lampCount(true))+","+std::to_string(m.completedCount(0))+","+std::to_string(m.completedCount(1))+","+std::to_string(m.completedCount(2))+"|";
 for(bool on:m.lit())s+=on?'1':'0';
 return s;
}
void reseal(std::string& s){uint32_t h=2166136261u;for(size_t i=0;i<s.size()-4;++i)h=(h^uint8_t(s[i]))*16777619u;for(int i=0;i<4;++i)s[s.size()-4+i]=char(h>>(8*i));}
}
TEST(LamplighterExternalRules, All600NetworksSolutionsAndInitialWireMatchNative){
 App a;lamplighter::Model native;
 for(int level=0;level<3;++level)for(int index=0;index<200;++index){
  SCOPED_TRACE("level="+std::to_string(level)+" index="+std::to_string(index));
  native.open(level,index);a.event("open:"+std::to_string(level)+":"+std::to_string(index));ASSERT_EQ(a.state(),bytes(native.encode()));
  std::string info;info+=char(native.size());info+=char(native.source());
  for(int i=0;i<native.cells();++i){info+=char(native.solution(i));info+=char(native.initial(i));}
  a.event("info");EXPECT_EQ(a.state(),info);a.event("wire");
  a.event("inspect");EXPECT_EQ(a.state(),status(native));a.event("wire");
 }
}
TEST(LamplighterExternalRules, RandomRotationsLocksHintsUndoAndReloadMatchNative){
 App a;lamplighter::Model native;std::mt19937 random(0x1A4F2026);
 for(int puzzle=0;puzzle<24;++puzzle){
  native.open(puzzle%3,(puzzle*37)%200);a.event("open:"+std::to_string(native.level)+":"+std::to_string(native.puzzle));
  for(int step=0;step<180;++step){
   SCOPED_TRACE("puzzle="+std::to_string(puzzle)+" step="+std::to_string(step));
   const int cell=int(random()%native.cells());
   switch(random()%7){
    case 0:case 1:case 2:native.rotate(cell);a.event("rotate:"+std::to_string(cell));break;
    case 3:native.toggleLock(cell);a.event("lock:"+std::to_string(cell));break;
    case 4:native.undo();a.event("undo");break;
    case 5:native.hint();a.event("hint");break;
    default:native.restart();a.event("restart");break;
   }
   ASSERT_EQ(a.state(),bytes(native.encode()));a.event("inspect");EXPECT_EQ(a.state(),status(native));a.event("wire");
   if(step%31==0){const auto saved=a.state();Vm restored;std::string error,again;ASSERT_TRUE(restored.load(source()+adapter,error));ASSERT_TRUE(restored.init(saved,true,error))<<error;ASSERT_TRUE(restored.serialize(again,error));ASSERT_EQ(saved,again);}
  }
 }
}
TEST(LamplighterExternalRules, Full500UndoHistoryLimitsLocksCompletionAndRestartMatchNative){
 App a;lamplighter::Model native;native.open(2,199);a.event("open:2:199");
 int cell=0;while(lamplighter::Model::rotateMask(native.tiles[cell])==native.tiles[cell])++cell;
 for(int turn=0;turn<611;++turn){native.rotate(cell);a.event("rotate:"+std::to_string(cell));}
 ASSERT_EQ(native.history.size(),500u);EXPECT_EQ(a.state(),bytes(native.encode()));EXPECT_EQ(a.state().size(),1270u);
 const auto saved=a.state();Vm restored;std::string error,again;ASSERT_TRUE(restored.load(source()+adapter,error));ASSERT_TRUE(restored.init(saved,true,error))<<error;ASSERT_TRUE(restored.serialize(again,error));EXPECT_EQ(again,saved);
 for(int turn=0;turn<511;++turn){native.undo();a.event("undo");}EXPECT_EQ(a.state(),bytes(native.encode()));
 for(int i=0;i<native.cells();++i)native.tiles[i]=native.solution(i);
 native.recordWin();
 a.event("solve");
 ASSERT_TRUE(native.solved());
 EXPECT_TRUE(native.wasCompleted(2,199));
 EXPECT_EQ(a.state(),bytes(native.encode()));
 native.rotate(cell);a.event("rotate:"+std::to_string(cell));native.undo();a.event("undo");native.toggleLock(cell);a.event("lock:"+std::to_string(cell));native.hint();a.event("hint");EXPECT_EQ(a.state(),bytes(native.encode()));
 native.restart();a.event("restart");EXPECT_TRUE(native.wasCompleted(2,199));EXPECT_EQ(a.state(),bytes(native.encode()));
}
TEST(LamplighterExternalRules, LegacyAndCorruptSavesDecodeAtomically){
 App a;lamplighter::Model native;native.open(1,87);native.rotate(3);native.hint();native.last[2]=199;const auto good=bytes(native.encode());ASSERT_TRUE(a.vm.init(good,true,a.error))<<a.error;EXPECT_EQ(a.state(),good);
 const auto rejects=[&](std::string bad){auto copy=native;EXPECT_FALSE(copy.decode(std::vector<uint8_t>(bad.begin(),bad.end())));EXPECT_FALSE(a.vm.init(bad,true,a.error));a.event("wire");EXPECT_EQ(a.state(),good);};
 auto bad=good;bad[4]=3;reseal(bad);rejects(bad);bad=good;bad[5]=char(255);reseal(bad);rejects(bad);
 bad=good;bad[100]=0;reseal(bad);rejects(bad);bad=good;bad[149]=3;reseal(bad);rejects(bad);
 bad=good;bad.back()^=1;rejects(bad);rejects(good.substr(0,good.size()-1));
 bad=good;bad[bad.size()-5]=char(255);reseal(bad);rejects(bad);
}
TEST(LamplighterExternalRules, HintsSolveEveryNetworkAndPreserveAll600CompletionBits){
 App a;lamplighter::Model native;
 for(int level=0;level<3;++level)for(int index=0;index<200;++index){
  SCOPED_TRACE("level="+std::to_string(level)+" index="+std::to_string(index));
  native.open(level,index);a.event("open:"+std::to_string(level)+":"+std::to_string(index));
  for(int hint=0;!native.solved()&&hint<81;++hint){ASSERT_GE(native.hint(),0);a.event("hint");ASSERT_EQ(a.state(),bytes(native.encode()));}
  ASSERT_TRUE(native.solved());ASSERT_TRUE(native.wasCompleted(level,index));EXPECT_EQ(native.completedCount(level),index+1);
 }
 for(auto b:native.completed)EXPECT_EQ(b,255u);
}
