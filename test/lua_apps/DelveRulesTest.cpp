#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include "activities/games/delve/DelveModel.h"
#include <fstream>
#include <iterator>
#include <random>
#include <string>

namespace {
std::string source(){std::ifstream f(DELVE_MODEL_SOURCE_PATH);return {std::istreambuf_iterator<char>(f),{}};}
std::string bytes(const std::vector<uint8_t>& b){return {b.begin(),b.end()};}
std::string messages(const delve::Game& g){std::string s;for(auto& m:g.messages)s+=std::to_string(int(m.event))+","+std::to_string(m.value)+","+std::to_string(m.subject)+";";return s;}
const char* adapter=R"lua(
local game=M.new()
local mode=false
function init(saved) if #saved>0 then assert(game:decode(saved))end end
function event(key)
 mode=false
 local op,a,b=key:match('([^:]+):?([^:]*):?([^:]*)')
 a=tonumber(a);b=tonumber(b)
 if op=='start' then game:start(a,b or 0)
 elseif op=='depth' then game:enterLevel(a)
 elseif op=='step' then game:step(a,b)
 elseif op=='wait' then game:wait()
 elseif op=='rest' then game:rest()
 elseif op=='rest-begin' then if game:beginRest()then paper.again()end
 elseif op=='tick' then if game:restTick()then paper.again()end
 elseif op=='rest-cancel' then game:cancelRest()
 elseif op=='descend' then game:descend()
 elseif op=='use' then game:useItem(a)
 elseif op=='drop' then game:dropItem(a)
 elseif op=='giveup' then game:giveUp()
 elseif op=='messages' then mode=true
 end
end
function render()end
function serialize()
 if mode then local s={};for _,m in ipairs(game.messages)do s[#s+1]=m.event..','..m.value..','..m.subject..';'end;return table.concat(s)end
 return game:encode()
end
)lua";
struct App{
 paperio_apps::LuaGameRuntime vm;std::string error;
 App(){EXPECT_TRUE(vm.load(source()+adapter,error))<<error;EXPECT_TRUE(vm.init("",false,error))<<error;}
 void event(const std::string& s){ASSERT_TRUE(vm.event(s,error))<<s<<" "<<error;}
 std::string state(){std::string s;EXPECT_TRUE(vm.serialize(s,error))<<error;return s;}
 void compare(const delve::Game& g){EXPECT_EQ(state(),bytes(g.encode()));}
 void compareMessages(const delve::Game& g){event("messages");EXPECT_EQ(state(),messages(g));event("state");}
};
}
TEST(DelveExternalRules, DeterministicGenerationMatchesNativeAcrossSeedsAndEveryDepth){
 for(uint32_t seed:{0u,1u,2u,3u,42u,1234u,123456789u,2147483646u,4294967295u}){
  App a;delve::Game g;g.start(seed,20261203);a.event("start:"+std::to_string(seed)+":20261203");a.compare(g);a.compareMessages(g);
  for(int depth=2;depth<=10;++depth){g.enterLevel(depth);a.event("depth:"+std::to_string(depth));a.compare(g);}
 }
}
TEST(DelveExternalRules, RandomMovementCombatItemsAndMessagesMatchNative){
 std::mt19937 rng(9123);
 for(uint32_t seed=1;seed<=12;++seed){
  App a;delve::Game g;g.start(seed);a.event("start:"+std::to_string(seed));
  for(int n=0;n<180;++n){int op=rng()%15;
   if(op<8){static constexpr int d[8][2]={{-1,-1},{0,-1},{1,-1},{-1,0},{1,0},{-1,1},{0,1},{1,1}};g.step(d[op][0],d[op][1]);a.event("step:"+std::to_string(d[op][0])+":"+std::to_string(d[op][1]));}
   else if(op==8){g.wait();a.event("wait");}
   else if(op==9){g.rest();a.event("rest");}
   else if(op==10){g.descend();a.event("descend");}
   else if(op==11){g.useItem(0);a.event("use:1");}
   else if(op==12){g.dropItem(0);a.event("drop:1");}
   else if(op==13){g.step(2,0);a.event("step:2:0");}
   else {g.giveUp();a.event("giveup");}
   a.compare(g);a.compareMessages(g);
  }
 }
}
TEST(DelveExternalRules, LegacyWireRoundTripsAndRejectsCorruptionWithoutChangingActiveRun){
 for(uint32_t seed:{1u,7u,456u}){
  delve::Game g;g.start(seed,20261203);for(int n=0;n<10;++n)g.wait();auto data=bytes(g.encode());
  App a;ASSERT_TRUE(a.vm.init(data,true,a.error))<<a.error;a.compare(g);
  delve::Game restored;ASSERT_TRUE(restored.decode(g.encode()));EXPECT_EQ(a.state(),bytes(restored.encode()));
  for(size_t at:{size_t(0),size_t(19),data.size()-1}){auto bad=data;bad[at]^=1;EXPECT_FALSE(a.vm.init(bad,true,a.error));EXPECT_FALSE(a.error.empty());EXPECT_EQ(a.state(),data);}
 }
}

namespace {
delve::Game arena(){
 delve::Game g;g.start(811);g.run.map.fill(delve::Tile::Rock);g.run.seen.fill(0);g.run.monsters.clear();g.run.items.clear();g.run.bag.clear();
 for(int y=1;y<delve::Height-1;++y)for(int x=1;x<delve::Width-1;++x)g.run.map[delve::Game::index(x,y)]=delve::Tile::Floor;
 g.run.x=7;g.run.y=9;g.run.hp=160;g.run.maxHp=200;g.run.weapon=4;g.run.armour=4;g.run.rng=19623;g.updateSight();return g;
}
void load(App& a,const delve::Game& g){ASSERT_TRUE(a.vm.init(bytes(g.encode()),true,a.error))<<a.error;}
}
TEST(DelveExternalRules, EveryMonsterCombatAndAwarenessTraitMatchesNative){
 for(int kind=0;kind<9;++kind)for(int awake=0;awake<2;++awake){
  auto g=arena();g.run.monsters.push_back({8,9,static_cast<delve::Kind>(kind),static_cast<int16_t>(delve::Game::rule(static_cast<delve::Kind>(kind)).hp),static_cast<uint8_t>(awake),0,0});g.run.gold=80;g.updateSight();App a;load(a,g);
  for(int n=0;n<24;++n){if(n%3==0){g.wait();a.event("wait");}else{g.step(1,0);a.event("step:1:0");}a.compare(g);a.compareMessages(g);}
 }
}
TEST(DelveExternalRules, AllConsumableTypesEquipmentDroppingAndRestMatchNative){
 for(int kind=0;kind<4;++kind)for(int typ=0;typ<(kind==1?6:5);++typ){
  auto g=arena();g.run.hp=17;g.run.maxHp=30;g.run.bag.push_back({static_cast<delve::ItemKind>(kind),static_cast<uint8_t>(typ),2,0,0,0});
  g.run.monsters.push_back({10,9,delve::Kind::Goblin,9,1,0,0});g.updateSight();App a;load(a,g);g.useItem(0);a.event("use:1");a.compare(g);a.compareMessages(g);
 }
 {auto g=arena();g.run.bag.push_back({delve::ItemKind::Potion,2});App a;load(a,g);g.dropItem(0);a.event("drop:1");a.compare(g);a.compareMessages(g);g.wait();a.event("wait");a.compare(g);a.compareMessages(g);}
 {auto g=arena();g.run.hp=1;App a;load(a,g);g.rest();a.event("rest");a.compare(g);a.compareMessages(g);}
 {auto g=arena();g.run.monsters.push_back({8,9,delve::Kind::Dragon,60,1});g.updateSight();App a;load(a,g);g.rest();a.event("rest");a.compare(g);a.compareMessages(g);}
 {auto g=arena();g.run.map[delve::Game::index(g.run.x,g.run.y)]=delve::Tile::Stairs;App a;load(a,g);g.descend();a.event("descend");a.compare(g);a.compareMessages(g);}
}
TEST(DelveExternalRules, PickupDoorTorchDeathAndVictoryMatchNative){
 for(int kind=0;kind<=6;++kind){
  auto g=arena();g.run.items.push_back({static_cast<delve::ItemKind>(kind),0,0,7,9,42});App a;load(a,g);g.wait();a.event("wait");a.compare(g);a.compareMessages(g);
 }
 {auto g=arena();g.run.map[delve::Game::index(8,9)]=delve::Tile::Door;App a;load(a,g);g.step(1,0);a.event("step:1:0");a.compare(g);a.compareMessages(g);g.step(1,0);a.event("step:1:0");a.compare(g);}
 for(int torch:{0,1,100,101}){auto g=arena();g.run.torch=torch;g.updateSight();App a;load(a,g);g.wait();a.event("wait");a.compare(g);a.compareMessages(g);}
 {auto g=arena();g.run.hp=1;g.run.bag.push_back({delve::ItemKind::Potion,4});App a;load(a,g);g.useItem(0);a.event("use:1");a.compare(g);a.compareMessages(g);}
}

TEST(DelveExternalRules, BoundedWireRejectsMalformedFieldsEvenWithValidChecksumAtomically){
 auto g=arena();const auto initial=bytes(g.encode());App a;load(a,g);
 const auto set32=[](std::string& b,size_t p,uint32_t v){for(unsigned n=0;n<4;++n)b[p+n]=char(v>>(n*8));};
 for(const auto& mutation:std::vector<std::pair<size_t,uint32_t>>{{4,0},{8,2147483647u},{28,0},{32,0},{44,601},{48,0},{52,15},{56,19},{60,0},{68,5},{72,51},{84,2}}){
  auto bad=initial;set32(bad,mutation.first,mutation.second);uint32_t hash=2166136261u;for(size_t i=0;i<bad.size()-4;++i)hash=(hash^uint8_t(bad[i]))*16777619u;set32(bad,bad.size()-4,hash);
  delve::Game reference;EXPECT_FALSE(reference.decode(std::vector<uint8_t>(bad.begin(),bad.end())));
  EXPECT_FALSE(a.vm.init(bad,true,a.error));EXPECT_EQ(a.state(),initial);
 }
}

TEST(DelveExternalRules, CooperativeRestCompletesWithinCallbackBudgetAndMatchesNative){
 for(bool monster:{false,true}){
  auto g=arena();g.run.hp=1;g.run.torch=0;
  if(monster)g.run.monsters.push_back({1,1,delve::Kind::Wraith,20,1,0,0});
  g.updateSight();ASSERT_EQ(g.visibleEnemies(),0);App a;load(a,g);
  g.rest();a.event("rest-begin");int ticks=0;while(a.vm.wantsTick()){ASSERT_LT(ticks++,41);a.event("tick");}
  a.compare(g);a.compareMessages(g);
 }
 auto g=arena();g.run.hp=1;App a;load(a,g);a.event("rest-begin");a.event("tick");a.event("rest-cancel");EXPECT_FALSE(a.vm.wantsTick());
 g.wait();a.compare(g);
}
