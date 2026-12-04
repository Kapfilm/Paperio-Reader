#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include "activities/games/casefiles/CaseFilesModel.h"
#include "activities/games/casefiles/CaseFilesData.h"
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>
namespace {
using Vm=paperio_apps::LuaGameRuntime;
std::string source(){std::ifstream f(CASEFILES_MODEL_SOURCE_PATH);return {std::istreambuf_iterator<char>(f),{}};}
std::string bytes(const std::vector<uint8_t>& b){return {b.begin(),b.end()};}
std::string trim(std::string s){while(!s.empty()&&s.back()=='.')s.pop_back();return s;}
const char* adapter=R"lua(
local g=M.new();g:open(0,0)
local mode='wire'
function init(saved) if #saved>0 then assert(g:decode(saved))end end
function event(key)
 mode='wire'
 local op,a,b=key:match('([^:]+):?([^:]*):?([^:]*)');a=tonumber(a);b=tonumber(b)
 if op=='open' then assert(g:open(a,b))
 elseif op=='at' then g.table=a;g.cursor=b
 elseif op=='cycle' then g:cycle()
 elseif op=='undo' then g:undo()
 elseif op=='hint' then g:hint()
 elseif op=='reset' then g:reset(a==1)
 elseif op=='strike' then g.struck[a+1]=g.struck[a+1]~1
 elseif op=='fill' then for pi=0,g.pairCount-1 do for c=0,g.puzzle.n*g.puzzle.n-1 do g.marks[pi+1][c+1]=g:belongs(pi,c//g.puzzle.n,c%g.puzzle.n)and 2 or 1 end end;g:noteSolved()
 elseif op=='info' then mode='info'
 elseif op=='inspect' then mode='inspect'
 end
end
function render()end
function serialize()
 if mode=='info' then
  local out={M.bankLine(g.level,g.index)}
  for _,c in ipairs(g.puzzle.clues)do out[#out+1]=M.clueTrue(g.puzzle,c)and '1'or '0'end
  return table.concat(out,'|')
 elseif mode=='inspect' then
  local n=g.puzzle.n;local a,b=g.cursor//n,g.cursor%n
  return table.concat({g:wrongCount(),g:solved()and 1 or 0,g:ruledOut(g.table,a,b)and 1 or 0,g:conflict(g.table,a,b)and 1 or 0,g:completedCount(0),g:completedCount(1),g:completedCount(2)},',')
 end
 return g:encode()
end
)lua";
struct App {
 Vm vm;std::string error;
 App(){EXPECT_TRUE(vm.load(source()+adapter,error))<<error;EXPECT_TRUE(vm.init("",false,error))<<error;}
 void event(const std::string& key){ASSERT_TRUE(vm.event(key,error))<<error<<" key="<<key;}
 std::string state(){std::string b;EXPECT_TRUE(vm.serialize(b,error))<<error;return b;}
 void at(int table,int cell){event("at:"+std::to_string(table)+":"+std::to_string(cell));}
};
std::string status(const casefiles::Model& m){const int n=m.puzzle.n;const int a=m.cursor/n,b=m.cursor%n;return std::to_string(m.wrongCount())+","+std::to_string(m.solved())+","+std::to_string(m.ruledOut(m.table,a,b))+","+std::to_string(m.conflict(m.table,a,b))+","+std::to_string(m.completedCount(0))+","+std::to_string(m.completedCount(1))+","+std::to_string(m.completedCount(2));}
uint32_t hash(const std::string& s,size_t n){uint32_t h=2166136261u;for(size_t i=0;i<n;++i)h=(h^uint8_t(s[i]))*16777619u;return h;}
void reseal(std::string& s){uint32_t h=hash(s,s.size()-4);for(int i=0;i<4;++i)s[s.size()-4+i]=char(h>>(8*i));}
}
TEST(CaseFilesExternalRules, All600DefinitionsSolutionsCluesAndInitialWireMatchNative){
 App a;casefiles::Model native;ASSERT_TRUE(native.open(0,0));
 for(int level=0;level<3;++level)for(int index=0;index<200;++index){
  SCOPED_TRACE("level="+std::to_string(level)+" case="+std::to_string(index));
  ASSERT_TRUE(native.open(level,index));a.event("open:"+std::to_string(level)+":"+std::to_string(index));EXPECT_EQ(a.state(),bytes(native.encode()));
  std::string info=trim(casefiles::bankLine(level,index));
  for(const auto& c:native.puzzle.clues){EXPECT_TRUE(native.puzzle.clueTrue(c));info+='|';info+=native.puzzle.clueTrue(c)?'1':'0';}
  a.event("info");EXPECT_EQ(a.state(),info);a.event("wire");
 }
}
TEST(CaseFilesExternalRules, RandomMarksHintsUndoConflictsAndReloadMatchNative){
 std::mt19937 random(0xCA5E2026);App a;casefiles::Model native;
 for(int puzzle=0;puzzle<24;++puzzle){
  int level=puzzle%3,index=(puzzle*37)%200;ASSERT_TRUE(native.open(level,index));a.event("open:"+std::to_string(level)+":"+std::to_string(index));
  for(int step=0;step<180;++step){
   const int table=int(random()%native.pairCount),cell=int(random()%(native.puzzle.n*native.puzzle.n));native.table=table;native.cursor=cell;a.at(table,cell);
   switch(random()%6){
    case 0:case 1:case 2:native.cycle();a.event("cycle");break;
    case 3:native.hint();a.event("hint");break;
    case 4:native.undo();a.event("undo");break;
    default:{int clue=int(random()%native.puzzle.clues.size());native.struck[clue]^=1;a.event("strike:"+std::to_string(clue));break;}
   }
   ASSERT_EQ(a.state(),bytes(native.encode()))<<"puzzle="<<puzzle<<" step="<<step;
   a.event("inspect");EXPECT_EQ(a.state(),status(native));a.event("wire");
   if(step%31==0){const auto saved=a.state();Vm restored;std::string error,again;ASSERT_TRUE(restored.load(source()+adapter,error));ASSERT_TRUE(restored.init(saved,true,error))<<error;ASSERT_TRUE(restored.serialize(again,error));ASSERT_EQ(saved,again);}
  }
 }
}
TEST(CaseFilesExternalRules, HistoryLimitCompletionAndResetHaveNativeSemantics){
 App a;casefiles::Model native;ASSERT_TRUE(native.open(2,199));a.event("open:2:199");
 for(int i=0;i<501;++i){native.cycle();a.event("cycle");}
 ASSERT_EQ(native.history.size(),400u);EXPECT_EQ(a.state(),bytes(native.encode()));EXPECT_EQ(a.state().size(),1456u);
 for(int i=0;i<410;++i){native.undo();a.event("undo");}EXPECT_EQ(a.state(),bytes(native.encode()));
 for(int pi=0;pi<native.pairCount;++pi)for(int c=0;c<native.puzzle.n*native.puzzle.n;++c)native.marks[pi][c]=native.belongs(pi,c/native.puzzle.n,c%native.puzzle.n)?casefiles::Model::Tick:casefiles::Model::Cross;
 native.noteSolved();a.event("fill");ASSERT_TRUE(native.solved());EXPECT_TRUE(native.isCompleted(2,199));EXPECT_EQ(a.state(),bytes(native.encode()));
 native.undo();a.event("undo");EXPECT_EQ(a.state(),bytes(native.encode()));native.reset(false);a.event("reset:0");EXPECT_EQ(a.state(),bytes(native.encode()));EXPECT_TRUE(native.isCompleted(2,199));
 native.reset(true);a.event("reset:1");EXPECT_EQ(a.state(),bytes(native.encode()));EXPECT_FALSE(native.isCompleted(2,199));
}
TEST(CaseFilesExternalRules, NativeLegacyAndCorruptHistoryDecodeAtomically){
 App a;casefiles::Model native;ASSERT_TRUE(native.open(1,87));native.table=2;native.cursor=7;native.cycle();native.hint();native.positions[2]=199;const auto good=bytes(native.encode());
 ASSERT_TRUE(a.vm.init(good,true,a.error));EXPECT_EQ(a.state(),good);
 const auto rejects=[&](std::string bad){casefiles::Model copy=native;EXPECT_FALSE(copy.decode(std::vector<uint8_t>(bad.begin(),bad.end())));EXPECT_FALSE(a.vm.init(bad,true,a.error));a.event("wire");EXPECT_EQ(a.state(),good);};
 auto bad=good;bad[4]=3;reseal(bad);rejects(bad);bad=good;bad[8]=0xff;reseal(bad);rejects(bad);
 bad=good;bad[86]=2;reseal(bad);rejects(bad);bad=good;bad[98]=4;reseal(bad);rejects(bad);
 bad=good;bad.back()^=1;rejects(bad);bad=good.substr(0,good.size()-1);rejects(bad);
 // Valid checksum cannot make an incorrect protected hint out of a forged undo.
 casefiles::Model x;ASSERT_TRUE(x.open(0,0));int cell=0;while(x.belongs(0,cell/x.puzzle.n,cell%x.puzzle.n))++cell;x.table=0;x.cursor=cell;x.cycle();bad=bytes(x.encode());bad[254]=casefiles::Model::Hint;reseal(bad);rejects(bad);
}

TEST(CaseFilesExternalRules, HintsCompleteEveryCaseAndPreserveAll600CompletionBits){
 App a;casefiles::Model native;
 for(int level=0;level<3;++level)for(int index=0;index<200;++index){
  SCOPED_TRACE("level="+std::to_string(level)+" index="+std::to_string(index));
  ASSERT_TRUE(native.open(level,index));a.event("open:"+std::to_string(level)+":"+std::to_string(index));
  native.table=native.pairCount-1;a.at(native.table,0);
  for(int count=0;!native.solved()&&count<40;++count){ASSERT_TRUE(native.hint());a.event("hint");ASSERT_EQ(a.state(),bytes(native.encode()));}
  ASSERT_TRUE(native.solved());ASSERT_TRUE(native.isCompleted(level,index));EXPECT_EQ(native.completedCount(level),index+1);
  const auto saved=a.state();Vm restored;std::string error,again;ASSERT_TRUE(restored.load(source()+adapter,error));ASSERT_TRUE(restored.init(saved,true,error));ASSERT_TRUE(restored.serialize(again,error));ASSERT_EQ(again,saved);
 }
 for(auto b:native.completed)EXPECT_EQ(b,255u);
}
