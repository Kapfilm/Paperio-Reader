#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include <fstream>
#include <iterator>
#include <map>
#include <regex>
namespace {
std::string source(){std::ifstream f(HANGMAN_SOURCE_PATH);std::string s{std::istreambuf_iterator<char>(f),{}};s+=R"lua(
local normalEvent=event
function event(key)
 if key:sub(1,5)=='test:' then
  local command=key:sub(6)
  if command=='all' then
   local out={};for lang=0,1 do for diff=0,1 do for cat=0,2 do for _,item in ipairs(bank(lang,cat,diff)) do out[#out+1]=item[1]..'\t'..item[2] end end end end;S.testResult=table.concat(out,'\n')
  elseif command=='win' then for i=0,#alphabet(S.lang)-1 do if contains(i) then guess(i) end end
  elseif command=='lose' then for i=0,#alphabet(S.lang)-1 do if not contains(i) then guess(i) end end
  elseif command=='hint' then hint()
  elseif command=='custom' then S.entry='СЛОВО';P.lang=1;start(S.entry)
  elseif command=='corrupt' then S.mask=0
  end;return
 end
 normalEvent(key)
end
local normalSerialize=serialize
function serialize() if S.testResult then return S.testResult end;return normalSerialize() end
)lua";return s;}
struct Game {
 paperio_apps::LuaGameRuntime vm;std::map<std::string,std::string> saves;std::string error;bool write=true;int writes=0;
 void load(std::string saved="",bool resume=false){vm.setStorage([&](const std::string& key){return saves[key];},[&](const std::string& key,const std::string& value){++writes;if(!write)return false;saves[key]=value;return true;});ASSERT_TRUE(vm.load(source(),error))<<error;ASSERT_TRUE(vm.init(saved,resume,error))<<error;}
 void event(const std::string& key){ASSERT_TRUE(vm.event(key,error))<<error;}
 std::string state(){std::string s;EXPECT_TRUE(vm.serialize(s,error))<<error;return s;}
};
std::string legacy(int lang=0,int cat=0,int diff=0,int index=0){std::string s;for(int n:{2,lang,cat,diff,index,0,0,0})s+=char(n);s+=std::string(8,'\0');return s;}
uint32_t little32(const std::string&s,size_t at){return uint8_t(s[at])+(uint32_t(uint8_t(s[at+1]))<<8)+(uint32_t(uint8_t(s[at+2]))<<16)+(uint32_t(uint8_t(s[at+3]))<<24);}
}
TEST(HangmanExternal, EveryNativeWordAndHintIsPreserved){
 std::ifstream f(HANGMAN_NATIVE_WORDS_PATH);std::string native{std::istreambuf_iterator<char>(f),{}};
 std::regex pair("\\{\\\"([^\\\"]+)\\\",\\s*\\\"([^\\\"]+)\\\"\\}");std::map<std::string,std::string> expected;
 for(std::sregex_iterator i(native.begin(),native.end(),pair),end;i!=end;++i)expected[(*i)[1]]=(*i)[2];
 ASSERT_EQ(expected.size(),84u);
 Game g;g.load();g.event("test:all");std::string all=g.state();for(const auto& p:expected)EXPECT_NE(all.find(p.first+"\t"+p.second),std::string::npos)<<p.first;
}
TEST(HangmanExternal, EveryWordCanBeWonAndLostWithNativeLimitsAndStatsExactlyOnce){
 for(int lang=0;lang<2;++lang)for(int cat=0;cat<3;++cat)for(int diff=0;diff<2;++diff)for(int word=0;word<(diff?8:6);++word){
  Game win;win.saves["hangman"]=legacy(lang,cat,diff,word);win.load("",true);win.event("test:win");auto s=win.state();ASSERT_EQ(uint8_t(s[4]),2);EXPECT_EQ(little32(s,20),1u);win.event("test:win");EXPECT_EQ(little32(win.state(),20),1u);
  Game lose;lose.saves["hangman"]=legacy(lang,cat,diff,word);lose.load("",true);lose.event("test:lose");s=lose.state();ASSERT_EQ(uint8_t(s[4]),3);EXPECT_EQ(uint8_t(s[9]),diff?5:6);EXPECT_EQ(little32(s,24),1u);
 }
}
TEST(HangmanExternal, LegacyVersionsFallbackPreferencesStatisticsAndSessionRestore){
 Game g;g.saves["hangman"]="bad";g.saves["hangman-backup"]=legacy(1,2,1,7);g.saves["hangman-prefs"]=std::string({2,1,2,1});g.saves["hangman-stats"]=std::string({1,9,0,0,0,4,0,0,0});g.load("",true);
 auto before=g.state();EXPECT_EQ(uint8_t(before[5]),1);EXPECT_EQ(uint8_t(before[6]),2);EXPECT_EQ(uint8_t(before[7]),1);EXPECT_EQ(uint8_t(before[8]),7);EXPECT_EQ(little32(before,20),9u);EXPECT_EQ(little32(before,24),4u);
 g.event("right");g.event("confirm");auto saved=g.state();g.load(saved,true);EXPECT_EQ(g.state(),saved);
 auto v1=legacy();v1[0]=1;v1.erase(3,1);Game old;old.saves["hangman"]=v1;old.load("",true);EXPECT_EQ(uint8_t(old.state()[4]),1);
}
TEST(HangmanExternal, HintIsOnceAndUnavailableOnHardAndCustomWords){
 Game easy;easy.saves["hangman"]=legacy();easy.load("",true);easy.event("test:hint");auto s=easy.state();EXPECT_EQ(uint8_t(s[11]),1);easy.event("test:hint");EXPECT_EQ(easy.state(),s);
 Game hard;hard.saves["hangman"]=legacy(0,0,1);hard.load("",true);s=hard.state();hard.event("test:hint");EXPECT_EQ(hard.state(),s);
 easy.event("test:custom");s=easy.state();easy.event("test:hint");EXPECT_EQ(easy.state(),s);
}
TEST(HangmanExternal, CustomWordIsSavedHiddenUntilSecondPlayerAndDoesNotChangeSinglePlayerStats){
 Game g;g.saves["hangman"]=legacy();g.load("",true);g.event("test:custom");auto s=g.state();g.load(s,true);EXPECT_EQ(g.state(),s);g.event("test:win");s=g.state();EXPECT_EQ(little32(s,20),0u);EXPECT_EQ(little32(s,24),0u);g.event("back");EXPECT_EQ(uint8_t(g.state()[4]),0);EXPECT_EQ(uint8_t(g.state()[28]),1);
}
TEST(HangmanExternal, CorruptSessionFallsBackAndNavigationAvoidsLegacyWritesAndSdFailureBlocksExit){
 Game g;g.saves["hangman"]=legacy();g.load("HNG1invalid",true);EXPECT_EQ(uint8_t(g.state()[4]),1);int writes=g.writes;for(int i=0;i<100;++i)g.event("right");EXPECT_EQ(g.writes,writes);
 g.write=false;g.event("long_back");EXPECT_FALSE(g.vm.exitRequested());g.write=true;g.event("long_back");EXPECT_TRUE(g.vm.exitRequested());
}
TEST(HangmanExternal, TwoPlayerEntryUsesRealButtonsAndHidesWordUntilPassedToPlayer){
 Game g;g.load();g.event("down");g.event("confirm");ASSERT_EQ(uint8_t(g.state()[4]),5);
 g.event("confirm");g.event("right");g.event("confirm");g.event("right");g.event("confirm");
 for(int i=0;i<25;++i)g.event("right");
 g.event("confirm");
 ASSERT_EQ(uint8_t(g.state()[4]),6);
 ASSERT_TRUE(g.vm.render(480,800,g.error));for(const auto& command:g.vm.frame())EXPECT_EQ(command.text.find("ABC"),std::string::npos);
 auto ready=g.state();g.load(ready,true);ASSERT_EQ(uint8_t(g.state()[4]),6);g.event("confirm");EXPECT_EQ(uint8_t(g.state()[4]),1);
 auto custom=g.state();EXPECT_NE(custom.find("ABC"),std::string::npos);g.event("test:win");EXPECT_EQ(little32(g.state(),20),0u);
}
TEST(HangmanExternal, StructurallyInvalidSessionFallsBackWithoutImportingItsStats){
 Game g;g.saves["hangman"]=legacy(1,2,1,3);g.load("",true);auto correct=g.state();
 for(size_t offset:{size_t(5),size_t(6),size_t(7),size_t(11),size_t(28)}){
  auto damaged=correct;damaged[offset]=char(255);g.load(damaged,true);auto s=g.state();EXPECT_EQ(uint8_t(s[5]),1);EXPECT_EQ(uint8_t(s[6]),2);EXPECT_EQ(uint8_t(s[7]),1);EXPECT_EQ(uint8_t(s[8]),3);EXPECT_EQ(little32(s,20),0u);
 }
 auto invalid=correct;invalid[10]=char(33);g.load(invalid,true);EXPECT_EQ(uint8_t(g.state()[10]),0);
}
