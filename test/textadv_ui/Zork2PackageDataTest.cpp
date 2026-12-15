#include <gtest/gtest.h>
#include <fstream>
#include <iterator>
#include "activities/games/textadv/ZorkCommandScope.h"
#include "activities/games/textadv/ZorkCommandActions.h"
#include "activities/games/textadv/TextAdventureCommands.h"
namespace {
JsonDocument document(const char* name) {
 std::ifstream file(std::string(ZORK2_ROOT)+name); std::string bytes{std::istreambuf_iterator<char>(file),{}};
 JsonDocument doc; EXPECT_FALSE(deserializeJson(doc,bytes)); return doc;
}
void settle(textadv::ZMachine& vm) {for(int i=0;i<2000;++i)if(vm.run(2000)!=textadv::ZMachine::State::Running)return;FAIL()<<"No prompt";}
}
TEST(Zork2PackageData, OwnProfileBindsNounsFlagsActionsAndRussianCommands) {
 auto doc=document("/game-store/apps/zork2-ru/data.json");std::string error;
 ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error))<<error;
 const auto& data=textadv_ui::zorkpackage::data();
 EXPECT_TRUE(data.dynamicMap);EXPECT_TRUE(data.referenceMap);EXPECT_EQ(data.priorityObject,0u);EXPECT_EQ(data.rewards.maxScore,400);
 EXPECT_EQ(data.scope.player,40u);EXPECT_EQ(data.scope.maxObject,251u);EXPECT_EQ(data.scope.invisible,9u);
 EXPECT_EQ(data.places.size(),86u);EXPECT_EQ(data.nouns.size(),160u);ASSERT_GT(data.extraWords.size(),3u);
 EXPECT_EQ(data.roomShape(144),1);EXPECT_EQ(data.roomShape(16),1);EXPECT_EQ(data.roomShape(8),1);
 EXPECT_EQ(data.roomShape(65535),-1);EXPECT_EQ(data.roomShape(0),-1);
 const auto carousel=std::find_if(data.places.begin(),data.places.end(),[](const auto& p){return p.id==144;});
 ASSERT_NE(carousel,data.places.end());EXPECT_EQ(carousel->x,0);EXPECT_EQ(carousel->y,0);
 EXPECT_EQ(data.extraWords[0].room,238);EXPECT_STREQ(data.extraWords[0].word,"well");
 std::ifstream file(std::string(ZORK2_ROOT)+"/game-store/packages/zork2.z3",std::ios::binary);
 std::vector<uint8_t> story{std::istreambuf_iterator<char>(file),{}};textadv::ZMachine vm;ASSERT_TRUE(vm.load(story));settle(vm);
 ASSERT_TRUE(textadv_ui::zorkscope::supported(vm));
 for(const auto& noun:data.nouns){std::string phrase=noun.word;size_t at=0;while(at<phrase.size()){
  auto end=phrase.find(' ',at);auto token=phrase.substr(at,end==std::string::npos?end:end-at);
  EXPECT_TRUE(vm.knowsWord(token))<<noun.id<<" "<<noun.word;if(end==std::string::npos)break;at=end+1;
 }}
 const auto scope=textadv_ui::zorkscope::currentScope(vm);
 EXPECT_TRUE(std::any_of(scope.words.begin(),scope.words.end(),[](const auto& w){return w.word.find("lamp")!=std::string::npos || w.word.find("lantern")!=std::string::npos;}));
 EXPECT_FALSE(std::any_of(scope.words.begin(),scope.words.end(),[](const auto& w){return w.word.find("robot")!=std::string::npos;}));
 std::string draft="robot, push";textadv_ui::zorkcommands::appendObject(draft,"triangular button");EXPECT_EQ(draft,"robot, push triangular button");
 draft="robot, give";textadv_ui::zorkcommands::appendObject(draft,"red sphere");EXPECT_EQ(draft,"robot, give red sphere to");
 textadv_ui::zorkcommands::appendObject(draft,"me");EXPECT_EQ(draft,"robot, give red sphere to me");
 auto old=document("/game-store/apps/zork1-ru/data.json");ASSERT_TRUE(textadv_ui::zorkpackage::load(old.as<JsonVariantConst>(),error));
 EXPECT_FALSE(textadv_ui::zorkscope::supported(vm));EXPECT_EQ(textadv_ui::zorkpackage::data().priorityObject,197u);
 EXPECT_FALSE(textadv_ui::zorkpackage::data().dynamicMap);EXPECT_TRUE(textadv_ui::zorkpackage::data().extraWords.empty());
 EXPECT_FALSE(textadv_ui::zorkpackage::data().referenceMap);
}
TEST(Zork2PackageData, ReferenceLayoutRejectsAmbiguousPositionsAndKeepsOldPackagesCompatible) {
 auto doc=document("/game-store/apps/zork2-ru/data.json");std::string error;
 ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
 auto before=textadv_ui::zorkpackage::snapshot();
 doc["atlas"]["places"][1][1]=doc["atlas"]["places"][0][1].as<int>();
 doc["atlas"]["places"][1][2]=doc["atlas"]["places"][0][2].as<int>();
 EXPECT_FALSE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
 EXPECT_EQ(textadv_ui::zorkpackage::snapshot(),before);
 doc=document("/game-store/apps/zork2-ru/data.json");doc["atlas"].remove("reference");doc["atlas"].remove("shapes");
 ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
 EXPECT_FALSE(textadv_ui::zorkpackage::data().referenceMap);
 doc["atlas"]["reference"]="yes";
 EXPECT_FALSE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
}
TEST(Zork2PackageData, ReferenceShapesRejectUnknownRoomsAndOutOfRangeKinds) {
 auto doc=document("/game-store/apps/zork2-ru/data.json");std::string error;
 ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
 auto before=textadv_ui::zorkpackage::snapshot();
 doc["atlas"]["shapes"][0][1]=3;
 EXPECT_FALSE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
 EXPECT_EQ(textadv_ui::zorkpackage::snapshot(),before);
 doc=document("/game-store/apps/zork2-ru/data.json");doc["atlas"]["shapes"][0][0]=65535;
 EXPECT_FALSE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
 doc=document("/game-store/apps/zork2-ru/data.json");doc["atlas"]["places"][0][1]=257;
 EXPECT_FALSE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
}
TEST(Zork2PackageData, InvalidExtraWordsNeverReplaceWorkingProfile) {
 auto doc=document("/game-store/apps/zork2-ru/data.json");std::string error;ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
 auto before=textadv_ui::zorkpackage::snapshot();doc["scope"]["extraWords"][0][0]=256;
 EXPECT_FALSE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));EXPECT_EQ(textadv_ui::zorkpackage::snapshot(),before);
}
