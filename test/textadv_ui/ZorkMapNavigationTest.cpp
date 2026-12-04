#include "activities/games/textadv/ZorkMapNavigation.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <climits>
#include <fstream>
#include <random>

namespace {
using textadv_ui::ExplorationMap;
namespace nav=textadv_ui::zorkmapnav;
namespace atlas=textadv_ui::zork1atlas;
namespace package=textadv_ui::zorkpackage;

class ZorkMapNavigation : public ::testing::Test {
 protected:
  package::Snapshot previous;
  void SetUp() override {
    previous=package::snapshot();
    auto data=std::make_shared<package::Data>();
    for(uint8_t area=0;area<5;++area){
      data->places.push_back({uint16_t(area*10+1),20,10,area,"Первое место"});
      data->places.push_back({uint16_t(area*10+2),40,10,area,"Второе место"});
      data->places.push_back({uint16_t(area*10+3),20,30,area,"Третье место"});
      data->places.push_back({uint16_t(area*10+4),20,30,area,"Четвёртое место"});
    }
    data->placeCount=data->places.size();
    package::bind(data);
  }
  void TearDown() override { package::bind(previous); }
  ExplorationMap journal(unsigned seed=0) {
    ExplorationMap map;
    for(const auto& place:atlas::Places)map.rooms.push_back({place.id,0,0,place.label});
    map.rooms.push_back({65535,0,0,"Неизвестное место"});
    std::mt19937 random(seed);
    std::shuffle(map.rooms.begin(),map.rooms.end(),random);
    map.current=13;
    return map;
  }
  static uint16_t room(const ExplorationMap& map,int index) {
    return index>=0 && index<int(map.rooms.size())?map.rooms[index].id:0;
  }
};

TEST_F(ZorkMapNavigation, SideButtonsVisitOnlyTheSelectedRegionAndStopAtItsEnds) {
  auto map=journal();
  for(uint8_t area=0;area<5;++area){
    map.current=area==0?3:13;
    int selected=map.index(uint16_t(area*10+1));
    const auto before=map.encode();
    for(int i=1;i<=4;++i){
      EXPECT_EQ(room(map,selected),area*10+i);
      EXPECT_EQ(atlas::find(room(map,selected))->area,area);
      if(i<4)selected=nav::nextSelection(map,selected,1);
    }
    EXPECT_EQ(nav::nextSelection(map,selected,1),selected);
    EXPECT_EQ(nav::nextSelection(map,selected,INT_MAX),selected);
    for(int i=4;i>=1;--i){
      EXPECT_EQ(room(map,selected),area*10+i);
      if(i>1)selected=nav::nextSelection(map,selected,-1);
    }
    EXPECT_EQ(nav::nextSelection(map,selected,-1),selected);
    EXPECT_EQ(nav::nextSelection(map,selected,INT_MIN),selected);
    EXPECT_EQ(map.encode(),before);  // selection never moves the character
  }
}

TEST_F(ZorkMapNavigation, ReadingOrderDoesNotDependOnDiscoveryOrder) {
  for(unsigned seed=0;seed<20;++seed){
    auto map=journal(seed);
    for(uint8_t area=0;area<5;++area){
      map.current=area==0?3:13;
      const auto order=nav::selectionOrder(map,map.index(uint16_t(area*10+3)));
      ASSERT_EQ(order.size(),4u);
      for(size_t i=0;i<order.size();++i){
        EXPECT_EQ(room(map,order[i]),area*10+i+1);
        if(i+1<order.size()){
          const int next=nav::nextSelection(map,order[i],1);
          EXPECT_EQ(next,order[i+1]);
          EXPECT_EQ(nav::nextSelection(map,next,-1),order[i]);
        }
      }
    }
  }
}

TEST_F(ZorkMapNavigation, ExplicitAreaButtonsFollowTheSchemeAndDoNotWrap) {
  auto map=journal(11);
  const auto before=map.encode();
  int selected=map.index(13);
  EXPECT_EQ(nav::nextArea(map,selected,-1),selected);
  for(uint16_t expected:{uint16_t(21),uint16_t(41),uint16_t(31)}){
    selected=nav::nextArea(map,selected,1);
    EXPECT_EQ(room(map,selected),expected);
  }
  EXPECT_EQ(nav::nextArea(map,selected,1),selected);
  for(uint16_t expected:{uint16_t(41),uint16_t(21),uint16_t(13)}){
    selected=nav::nextArea(map,selected,-1);
    EXPECT_EQ(room(map,selected),expected);
  }
  EXPECT_EQ(map.encode(),before);
}

TEST_F(ZorkMapNavigation, UnvisitedRegionsAndUnknownRoomsNeverEnterTheSelection) {
  auto map=journal(7);
  map.rooms.erase(std::remove_if(map.rooms.begin(),map.rooms.end(),[](const auto& r){
    const auto* place=atlas::find(r.id);
    return place && (place->area==2 || place->area==4);
  }),map.rooms.end());
  const int selected=nav::nextArea(map,map.index(13),1);
  EXPECT_EQ(room(map,selected),31);
  EXPECT_EQ(nav::nextArea(map,selected,1),selected);
  const auto order=nav::selectionOrder(map,selected);
  ASSERT_EQ(order.size(),4u);
  for(int i:order)EXPECT_NE(room(map,i),65535);
}

TEST_F(ZorkMapNavigation, InvalidOrOppositeLayerSelectionReturnsToTheActualLocation) {
  auto map=journal(4);
  const int current=map.index(map.current);
  for(int invalid:{-1,INT_MAX,map.index(65535),map.index(3)}){
    EXPECT_EQ(nav::nextSelection(map,invalid,1),current);
    EXPECT_EQ(nav::nextArea(map,invalid,1),current);
  }
  map.current=3;
  const int surface=map.index(map.current);
  EXPECT_EQ(nav::nextSelection(map,current,1),surface);
  EXPECT_EQ(nav::nextArea(map,surface,1),surface);
  EXPECT_EQ(nav::nextArea(map,surface,-1),surface);
}

TEST_F(ZorkMapNavigation, OnlyRealMovementChangesTheAvailablePhysicalLayer) {
  auto map=journal();
  map.current=3;
  const int upstairs=map.index(3);
  EXPECT_EQ(room(map,nav::nextSelection(map,upstairs,INT_MAX)),4);
  EXPECT_EQ(nav::nextArea(map,upstairs,1),upstairs);
  map.current=13;  // the game has traversed an actual downward exit
  const int downstairs=map.index(13);
  EXPECT_EQ(nav::nextSelection(map,upstairs,1),downstairs);
  EXPECT_EQ(room(map,nav::nextArea(map,downstairs,1)),21);
  map.current=3;
  EXPECT_EQ(nav::nextSelection(map,downstairs,1),upstairs);
}

TEST_F(ZorkMapNavigation, EmptyAndSingleRoomJournalsRemainStable) {
  ExplorationMap map;
  EXPECT_TRUE(nav::selectionOrder(map).empty());
  EXPECT_EQ(nav::nextSelection(map,-1,1),-1);
  EXPECT_EQ(nav::nextArea(map,-1,1),-1);
  map.rooms.push_back({13,0,0,"Вы здесь"});map.current=13;
  for(int delta:{INT_MIN,-1,0,1,INT_MAX}){
    EXPECT_EQ(nav::nextSelection(map,0,delta),0);
    EXPECT_EQ(nav::nextArea(map,0,delta),0);
  }
}

TEST_F(ZorkMapNavigation, RealAtlasKeepsEveryVisitedRegionInStableReadingOrder) {
  std::ifstream file(ZORK_MAP_NAV_DATA_PATH);
  ASSERT_TRUE(file);
  JsonDocument doc;
  ASSERT_FALSE(deserializeJson(doc,file));
  std::string error;
  ASSERT_TRUE(package::load(doc.as<JsonVariantConst>(),error))<<error;
  ASSERT_EQ(atlas::PlaceCount,110u);
  auto map=journal(92);
  for(const auto& current:atlas::Places){
    map.current=current.id;
    const int selected=map.index(current.id);
    const auto order=nav::selectionOrder(map,selected);
    ASSERT_FALSE(order.empty());
    for(size_t i=0;i<order.size();++i){
      const auto* place=atlas::find(room(map,order[i]));
      ASSERT_NE(place,nullptr);
      EXPECT_EQ(place->area,current.area);
      const int expected=order[std::min(i+1,order.size()-1)];
      EXPECT_EQ(nav::nextSelection(map,order[i],1),expected);
    }
  }
}
}  // namespace
