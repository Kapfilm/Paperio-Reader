#include <gtest/gtest.h>
#include "activities/games/textadv/ZorkPackageData.h"
#include "activities/games/textadv/Zork1Atlas.h"
#include "activities/games/textadv/ZorkCommandActions.h"
#include <fstream>
#include <iterator>
namespace {
JsonDocument document(){
 std::ifstream file(ZORK_APP_DATA_PATH);std::string bytes{std::istreambuf_iterator<char>(file),{}};
 JsonDocument doc;EXPECT_FALSE(deserializeJson(doc,bytes));return doc;
}
}
TEST(ZorkPackageData, LoadsEntireAtlasVocabularyGrammarScopeAndRewards){
 auto doc=document();std::string error;ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error))<<error;
 const auto& data=textadv_ui::zorkpackage::data();EXPECT_TRUE(textadv_ui::zorkpackage::loaded());
 EXPECT_EQ(data.places.size(),110u);EXPECT_GT(data.nouns.size(),100u);EXPECT_EQ(data.actions.size(),78u);EXPECT_EQ(data.links.size(),12u);
 EXPECT_EQ(data.routes.size(),4u);EXPECT_EQ(data.scope.player,44u);EXPECT_EQ(data.scope.maxObject,250u);
 EXPECT_EQ(data.rewards.maxScore,350);EXPECT_EQ(data.rewards.ranks.size(),8u);
 EXPECT_EQ(data.rewards.ranks.back().minimum,350);EXPECT_STREQ(data.rewards.ranks.back().title,"Мастер приключений");
 EXPECT_EQ(textadv_ui::zork1atlas::PlaceCount,110u);EXPECT_STREQ(textadv_ui::zork1atlas::find(64)->label,"Западнее дома");
 std::string draft="put";textadv_ui::zorkcommands::appendObject(draft,"birds egg");EXPECT_EQ(draft,"put birds egg in");
 textadv_ui::zorkcommands::appendObject(draft,"trophy case");EXPECT_EQ(draft,"put birds egg in trophy case");
}
TEST(ZorkPackageData, InvalidResourcesNeverReplaceCurrentOwnedSnapshot){
 auto doc=document();std::string error;ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
 const auto previous=textadv_ui::zorkpackage::snapshot();
 const auto reject=[&]{EXPECT_FALSE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));EXPECT_FALSE(error.empty());EXPECT_EQ(textadv_ui::zorkpackage::snapshot(),previous);EXPECT_STREQ(textadv_ui::zork1atlas::find(64)->label,"Западнее дома");};
 doc["atlas"]["places"][0][3]=9;reject();doc=document();
 doc["atlas"]["places"][1][0]=64;reject();doc=document();
 doc["scope"]["maxObject"]=65535;reject();doc=document();
 doc["rewards"]["ranks"][0][0]=7;reject();doc=document();
 doc["actions"][0][0]=std::string(200,'x');reject();doc=document();
 doc["story"]["serial"]="1";reject();doc=document();
 doc["routes"][0][2][0][0]=100000;reject();
 textadv_ui::zorkpackage::clear();EXPECT_FALSE(textadv_ui::zorkpackage::loaded());EXPECT_EQ(textadv_ui::zork1atlas::find(64),nullptr);
 textadv_ui::zorkpackage::bind(previous);EXPECT_STREQ(textadv_ui::zork1atlas::find(64)->label,"Западнее дома");
}
TEST(ZorkPackageData, SnapshotOwnsStringsAfterJsonDestructionAndNestedLoad){
 std::string error;auto doc=document();ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
 auto previous=textadv_ui::zorkpackage::snapshot();doc.clear();EXPECT_STREQ(textadv_ui::zork1atlas::find(64)->label,"Западнее дома");
 const auto* buffer=textadv_ui::zorkpackage::data().places.data();
 ASSERT_NE(buffer,nullptr);
 textadv_ui::zorkpackage::bind(previous);
 EXPECT_EQ(buffer,textadv_ui::zorkpackage::data().places.data());
 auto next=document();next["atlas"]["places"][0][4]="Другая комната";
 auto places=next["atlas"]["schematic"]["places"].as<JsonArray>();
 for(auto row:places)if(row[0].as<int>()==64)row[4]="Другая комната";
 ASSERT_TRUE(textadv_ui::zorkpackage::load(next.as<JsonVariantConst>(),error));EXPECT_STREQ(textadv_ui::zork1atlas::find(64)->label,"Другая комната");
 EXPECT_EQ(previous->places.data(),buffer);
 textadv_ui::zorkpackage::bind(previous);EXPECT_STREQ(textadv_ui::zork1atlas::find(64)->label,"Западнее дома");
 EXPECT_EQ(buffer,textadv_ui::zorkpackage::data().places.data());
}

TEST(ZorkPackageData, SchematicKeepsAllRoomsAndLegacyPackagesRemainReadable){
 auto doc=document();std::string error;
 ASSERT_TRUE(doc["atlas"]["schematic"].is<JsonObject>());
 ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error))<<error;
 EXPECT_TRUE(textadv_ui::zork1atlas::schematic());EXPECT_EQ(textadv_ui::zork1atlas::areaCount(),5u);
 EXPECT_EQ(textadv_ui::zork1atlas::PlaceCount,110u);
 EXPECT_STREQ(textadv_ui::zork1atlas::areaName(4),"Плотина и река");
 EXPECT_EQ(textadv_ui::zork1atlas::nodeWidth(),140);EXPECT_EQ(textadv_ui::zork1atlas::nodeHeight(),74);
 EXPECT_EQ(textadv_ui::zork1atlas::find(75)->area,0);EXPECT_EQ(textadv_ui::zork1atlas::find(120)->area,4);
 doc["atlas"].remove("schematic");
 ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error))<<error;
 EXPECT_FALSE(textadv_ui::zork1atlas::schematic());EXPECT_EQ(textadv_ui::zork1atlas::areaCount(),4u);
 EXPECT_EQ(textadv_ui::zork1atlas::find(64)->x,253);EXPECT_STREQ(textadv_ui::zork1atlas::areaName(4),"");
}

TEST(ZorkPackageData, InvalidSchematicDoesNotReplaceWorkingAtlas){
 auto doc=document();std::string error;ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
 const auto previous=textadv_ui::zorkpackage::snapshot();
 const auto reject=[&]{EXPECT_FALSE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));EXPECT_EQ(textadv_ui::zorkpackage::snapshot(),previous);};
 doc["atlas"]["schematic"]["places"][0][3]=5;reject();doc=document();
 doc["atlas"]["schematic"]["places"][0][0]=65535;reject();doc=document();
 doc["atlas"]["schematic"]["places"][0][1]=10000;reject();doc=document();
 doc["atlas"]["schematic"]["areas"].as<JsonArray>().remove(4);reject();doc=document();
 doc["atlas"]["schematic"]["nodeWidth"]=0;reject();
}

#include "activities/games/textadv/ZorkCommandScope.h"
#include "activities/games/textadv/ZorkRewards.h"
TEST(ZorkPackageData, ExternalResourcesDriveLiveStoryScopeGrammarAndRewards) {
 auto doc=document();std::string error;ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
 textadv::ZMachine vm;std::ifstream file(ZORK_APP_STORY_PATH,std::ios::binary);
 std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file),{}};ASSERT_TRUE(vm.load(std::move(bytes)));
 const auto settle=[&]{for(int i=0;i<20000;++i){auto state=vm.run(2000);if(state!=textadv::ZMachine::State::Running)return state;}return textadv::ZMachine::State::Error;};
 ASSERT_EQ(settle(),textadv::ZMachine::State::Input);EXPECT_EQ(vm.currentRoomId(),64);
 ASSERT_TRUE(textadv_ui::zorkscope::supported(vm));auto scope=textadv_ui::zorkscope::currentScope(vm);ASSERT_FALSE(scope.words.empty());
 bool mailbox=false;for(const auto& word:scope.words)if(word.word=="small mailbox")mailbox=true;
 EXPECT_TRUE(mailbox);
 ASSERT_TRUE(vm.submit("east"));ASSERT_EQ(settle(),textadv::ZMachine::State::Input);
 EXPECT_NE(textadv_ui::zork1atlas::find(vm.currentRoomId()),nullptr);
 EXPECT_EQ(textadv_ui::zorkrewards::rank(26),1);EXPECT_EQ(textadv_ui::zorkrewards::rank(350),7);
 EXPECT_NE(textadv_ui::zorkrewards::earned(20,30).find("Новое звание"),std::string::npos);
 const auto state=vm.snapshot();ASSERT_TRUE(vm.restore(state));EXPECT_TRUE(textadv_ui::zorkscope::supported(vm));
 textadv_ui::zorkpackage::clear();EXPECT_FALSE(textadv_ui::zorkscope::supported(vm));
}
