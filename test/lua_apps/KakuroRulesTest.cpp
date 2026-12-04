#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include "activities/games/kakuro/KakuroBoard.h"
#include "activities/games/kakuro/KakuroCodec.h"
#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <sstream>

namespace {
std::string appSource(){std::ifstream f(KAKURO_SOURCE_PATH,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
std::string instrumentedSource(){return appSource()+R"lua(
local real_event=event
local function probe()
 local out={string.char(S.level,S.variant,S.size,S.cursor)}
 for _,array in ipairs({S.solution,S.playable,S.right,S.down,S.user,S.hinted}) do
  for i=1,64 do out[#out+1]=string.char(array[i]==true and 1 or array[i]==false and 0 or array[i] or 0) end
 end
 for i=1,64 do out[#out+1]=string.char(hasError(i) and 1 or 0) end
 paper.save('probe',table.concat(out))
end
function event(key)
 local a,b=key:match('^test%-build:(%d+):(%d+)$')
 if a then build(tonumber(a),tonumber(b));S.screen='playing';probe();return end
 a,b=key:match('^test%-place:(%d+):(%d+)$')
 if a then place(tonumber(a),tonumber(b));probe();return end
 a=key:match('^test%-hint:(%d+)$')
 if a then S.cursor=tonumber(a);hint();probe();return end
 a,b=key:match('^test%-start:(%d+):(%d+)$')
 if a then start(tonumber(a),tonumber(b));return end
 if key=='test-one-away' then for i=1,64 do S.user[i]=S.solution[i];S.hinted[i]=0 end;S.user[S.cursor]=0;S.palette=false;S.screen='playing';return end
 if key=='test-pick-solution' then S.paletteIndex=S.solution[S.cursor]-1;return end
 if key=='test-stats' then paper.save('probe-stats',statsBytes());return end
 if key=='test-meta' then paper.save('probe-meta',string.char(screens[S.screen],S.palette and 1 or 0)..u16(S.elapsed));return end
 if key=='test-undo' then undo();probe();return end
 if key=='test-probe' then probe();return end
 a,b=key:match('^test%-combos:(%d+):(%d+)$')
 if a then paper.save('probe-combos',table.concat(combos(tonumber(a),tonumber(b)),','));return end
 a,b=key:match('^test%-run:(%d+):(%d+)$')
 if a then
  local i=tonumber(a)-1;local r=run(i//8,i%8,tonumber(b)==1)
  local out={string.char(r.count,r.sum)};for _,v in ipairs(r.cells) do out[#out+1]=string.char(v) end
  paper.save('probe-run',table.concat(out));return
 end
 real_event(key)
end
)lua";}
struct App {
 paperio_apps::LuaGameRuntime vm;std::map<std::string,std::string> saves;std::map<std::string,unsigned> writes;std::string error;uint64_t now=100;
 bool writable=true;
 App(){vm.setStorage([&](const std::string& key){return saves[key];},[&](const std::string& key,const std::string& value){if(!writable)return false;saves[key]=value;++writes[key];return true;});vm.setClock([&]{return now;});}
 void start(bool resume=false,const std::string& saved=""){ASSERT_TRUE(vm.load(instrumentedSource(),error))<<error;ASSERT_TRUE(vm.init(saved,resume,error))<<error;}
 void event(const std::string& key){ASSERT_TRUE(vm.event(key,error))<<key<<": "<<error;}
 std::string state(){std::string bytes;EXPECT_TRUE(vm.serialize(bytes,error))<<error;return bytes;}
 void check(const KakuroBoard& b){event("test-probe");const auto& p=saves["probe"];ASSERT_EQ(p.size(),452u);
  EXPECT_EQ(uint8_t(p[2]),b.rows);
  const uint8_t* arrays[]={b.solution,b.playable,b.clueRight,b.clueDown,b.user,b.hinted};
  for(int a=0;a<6;++a)for(int i=0;i<64;++i)EXPECT_EQ(uint8_t(p[4+a*64+i]),arrays[a][i])<<"array="<<a<<" cell="<<i;
  for(int i=0;i<64;++i)EXPECT_EQ(uint8_t(p[388+i]),b.hasError(i/8,i%8))<<"error cell="<<i;
 }
};
std::string legacy(const KakuroSaveSlot& s){kakuro_codec::Bytes b{'K',2,uint8_t(s.difficulty),s.variant};kakuro_codec::u16(b,s.elapsedSec);b.push_back(s.cursorRow);b.push_back(s.cursorColumn);b.insert(b.end(),s.board.user,s.board.user+64);b.insert(b.end(),s.board.hinted,s.board.hinted+64);kakuro_codec::seal(b);return {b.begin(),b.end()};}
}
TEST(KakuroExternalApplication, EveryOneOfSixHundredPuzzlesMatchesNativeBankAndRuns){
 App app;app.start();
 for(int level=0;level<3;++level)for(int variant=0;variant<200;++variant){
  SCOPED_TRACE("level="+std::to_string(level)+" variant="+std::to_string(variant));
  KakuroBoard board;ASSERT_TRUE(board.build(static_cast<KakuroBoard::Difficulty>(level),variant));
  app.event("test-build:"+std::to_string(level)+":"+std::to_string(variant));app.check(board);
  for(int cell=0;cell<64;++cell)if(board.playable[cell])for(bool across:{true,false}){
   app.event("test-run:"+std::to_string(cell+1)+":"+(across?"1":"0"));const auto& bytes=app.saves["probe-run"];
   const auto run=board.runFor(cell/8,cell%8,across);ASSERT_EQ(bytes.size(),size_t(2+run.count));EXPECT_EQ(uint8_t(bytes[0]),run.count);EXPECT_EQ(uint8_t(bytes[1]),run.sum);
   for(int i=0;i<run.count;++i)EXPECT_EQ(uint8_t(bytes[2+i]),run.cells[i]+1);
  }
 }
}
TEST(KakuroExternalApplication, EveryDigitCombinationMatchesNativeNoRepeatRule){
 App app;app.start();for(int n=1;n<=9;++n)for(int sum=1;sum<=45;++sum){app.event("test-combos:"+std::to_string(n)+":"+std::to_string(sum));auto combos=KakuroBoard::combinations(n,sum);std::string expected;for(const auto& c:combos){if(!expected.empty())expected+=',';expected+=c;}EXPECT_EQ(app.saves["probe-combos"],expected)<<n<<":"<<sum;}
}
TEST(KakuroExternalApplication, InputErrorsHintsUndoAndReloadMatchNativeRules){
 App app;app.start();std::mt19937 rng(20261202);
 for(int level=0;level<3;++level){
  KakuroBoard board;ASSERT_TRUE(board.build(static_cast<KakuroBoard::Difficulty>(level),17));app.event("test-build:"+std::to_string(level)+":17");
  for(int step=0;step<180;++step){int cell=int(rng()%64),digit=int(rng()%10);
   if(step%17==0){board.hint(cell/8,cell%8);app.event("test-hint:"+std::to_string(cell+1));}
   else if(step%7==0){board.undo();app.event("test-undo");}
   else {board.place(cell/8,cell%8,digit);app.event("test-place:"+std::to_string(cell+1)+":"+std::to_string(digit));}
   app.check(board);
   if(step%19==0){auto state=app.state();ASSERT_TRUE(app.vm.init(state,true,app.error))<<app.error;app.check(board);}
  }
 }
}
TEST(KakuroExternalApplication, LegacyPrimaryBackupAndTemporaryProgressRemainCompatible){
 for(const char* suffix:{"","-backup","-temporary"}){
  KakuroSaveSlot slot;slot.difficulty=KakuroBoard::Difficulty::Hard;slot.variant=153;slot.elapsedSec=1234;ASSERT_TRUE(slot.board.build(slot.difficulty,slot.variant));
  for(int i=0;i<64;++i)if(slot.board.playable[i]){slot.cursorRow=i/8;slot.cursorColumn=i%8;slot.board.place(i/8,i%8,slot.board.solution[i]);break;}
  slot.board.hint(slot.cursorRow,slot.cursorColumn);
  App app;app.saves[std::string("kakuro-v2")+suffix]=legacy(slot);app.start(true);app.check(slot.board);
  auto saved=app.state();ASSERT_TRUE(app.vm.init(saved,true,app.error));app.check(slot.board);
 }
}

TEST(KakuroExternalApplication, RealButtonsPauseTimerAndRecordCompletedPuzzleExactlyOnce){
 App app;app.start();app.event("test-start:1:199");app.now+=17;app.event("back");
 app.now+=3600;app.event("back");app.now+=3;app.event("back");app.event("test-meta");
 const auto meta=app.saves["probe-meta"];ASSERT_EQ(meta.size(),4u);EXPECT_EQ(uint8_t(meta[0]),2);EXPECT_EQ(uint8_t(meta[2])+(unsigned(uint8_t(meta[3]))<<8),20u);
 app.event("back");app.event("test-one-away");app.event("confirm");app.event("test-pick-solution");app.event("confirm");app.event("test-meta");
 ASSERT_EQ(app.saves["probe-meta"].size(),4u);EXPECT_EQ(uint8_t(app.saves["probe-meta"][0]),7);
 app.event("test-stats");const auto stats=app.saves["probe-stats"];ASSERT_EQ(stats.size(),102u);
 const auto get=[&](size_t i){return uint8_t(stats[i])+(unsigned(uint8_t(stats[i+1]))<<8);};
 EXPECT_EQ(get(4),20u);EXPECT_EQ(get(10),1u);EXPECT_EQ(get(16),1u);EXPECT_EQ(uint8_t(stats[23+25+24]),128);
 auto state=app.state();ASSERT_TRUE(app.vm.init(state,true,app.error));app.event("test-stats");EXPECT_EQ(app.saves["probe-stats"],stats);
 app.event("back");app.event("confirm");app.event("test-stats");EXPECT_EQ(app.saves["probe-stats"],stats);
}
TEST(KakuroExternalApplication, DamagedPrimaryFallsBackAndStorageFailureDoesNotExit){
 KakuroSaveSlot slot;ASSERT_TRUE(slot.board.build(slot.difficulty,0));
 for(int i=0;i<64;++i)if(slot.board.playable[i]){slot.cursorRow=i/8;slot.cursorColumn=i%8;break;}
 App app;app.saves["kakuro-v2"]=std::string(140,'x');app.saves["kakuro-v2-backup"]=legacy(slot);app.start(true);app.check(slot.board);
 app.writable=false;app.event("long_back");EXPECT_FALSE(app.vm.exitRequested());app.writable=true;app.event("long_back");EXPECT_TRUE(app.vm.exitRequested());
}

TEST(KakuroExternalApplication, CorruptCursorCannotAliasAnotherPlayableCell){
 KakuroSaveSlot slot;slot.difficulty=KakuroBoard::Difficulty::Hard;ASSERT_TRUE(slot.board.build(slot.difficulty,0));
 int cell=-1;for(int i=8;i<64;++i)if(slot.board.playable[i]){cell=i;break;}ASSERT_GE(cell,8);
 slot.cursorRow=cell/8;slot.cursorColumn=cell%8;
 auto bytes=legacy(slot);kakuro_codec::Bytes bad(bytes.begin(),bytes.end()-4);bad[6]=slot.cursorRow-1;bad[7]=slot.cursorColumn+8;kakuro_codec::seal(bad);
 App app;app.saves["kakuro-v2"]={bad.begin(),bad.end()};app.start(true);
 auto state=app.state();ASSERT_GE(state.size(),254u);EXPECT_EQ(uint8_t(state[8]),0)<<"invalid cursor must not be accepted as a resumed game";
 App fallback;fallback.saves["kakuro-v2"]={bad.begin(),bad.end()};fallback.saves["kakuro-v2-backup"]=bytes;fallback.start(true);fallback.check(slot.board);
}
TEST(KakuroExternalApplication, NavigationDoesNotRewriteLegacyBoardOrStatistics){
 App app;app.start();app.event("confirm");const auto boardWrites=app.writes["kakuro-v2"],statsWrites=app.writes["kakuro-v2-stats"];
 ASSERT_GT(boardWrites,0u);ASSERT_GT(statsWrites,0u);
 for(int i=0;i<50;++i){++app.now;app.event(i%2?"right":"down");}
 app.event("confirm");for(int i=0;i<23;++i)app.event("right");app.event("back");app.event("back");
 for(int i=0;i<20;++i)app.event("down");
 EXPECT_EQ(app.writes["kakuro-v2"],boardWrites);EXPECT_EQ(app.writes["kakuro-v2-stats"],statsWrites);
 app.event("back");app.event("confirm");app.event("confirm");
 EXPECT_EQ(app.writes["kakuro-v2"],boardWrites+1);EXPECT_EQ(app.writes["kakuro-v2-stats"],statsWrites);
}
