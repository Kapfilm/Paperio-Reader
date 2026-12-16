#pragma once
#include "TextAdventureLabels.h"
// Application-owned Zork resources. No story, atlas or vocabulary is compiled
// into the device: this view is populated from the checked SD package locale.
#include <ArduinoJson.h>
#include <array>
#include <cstdlib>
#include <cstring>
#if defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace textadv_ui::zorkpackage {
struct Place {uint16_t id;int x,y;uint8_t area;const char* label;};
struct Bounds {int left=0,top=0,right=0,bottom=0;};
struct Noun {uint16_t id;const char* word;};
struct Action {const char* word;const char* label;int page;};
struct Link {const char* word;const char* label;};
struct Scope {unsigned invisible=0,open=0,transparent=0,on=0,actor=0,weapon=0,player=0,rooms=0,localGlobals=0,globals=0,maxObject=0,localProperty=0,pseudoProperty=0;};
struct Reward {int minimum;const char* title;};
struct Rewards {int maxScore=0;std::vector<Reward> ranks;};
struct ExtraWord {uint16_t room;const char* word;const char* label;uint16_t carriedObject=0;};
struct Point {int x,y;};
struct Route {unsigned from,to;std::vector<Point> points;};
struct Grammar {const char* verb;const char* link;bool required;};
struct View {
 uint16_t release=0,checksum=0;const char* serial="";const char* sha256="";
 std::vector<Place> places;size_t placeCount=0;Bounds houseBounds;int houseLabelX=0,houseLabelY=0;
 std::array<uint8_t,256> roomShapes=[] {std::array<uint8_t,256> result{};result.fill(255);return result;}();
 int roomShape(uint16_t id) const {return id<roomShapes.size() && roomShapes[id]!=255?int(roomShapes[id]):-1;}
 std::array<const char*,5> areaNames{{"","","","",""}};std::array<Bounds,5> areaBounds{};
 size_t areaCount=4;bool schematic=false,dynamicMap=false,referenceMap=false;unsigned priorityObject=197;int nodeWidth=140,nodeHeight=74;
 const char* houseShort="";const char* houseLong="";
 std::vector<Noun> nouns;std::vector<Action> actions;std::vector<Link> links;
 std::vector<ExtraWord> extraWords;std::vector<Grammar> grammar;textadv_ui::CommandLabels labels;Scope scope;Rewards rewards;std::vector<Route> routes;
};
// The active view and saved snapshots hold pointers into this immutable pool.
// Allocate once, without growing or relocating it while parsing the package.
struct Data:View {
 static constexpr size_t StringCapacity=65536;
 static char* allocateStrings(){
#if defined(ESP_PLATFORM)
  return static_cast<char*>(heap_caps_malloc(StringCapacity,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
  return static_cast<char*>(std::malloc(StringCapacity));
#endif
 }
 std::unique_ptr<char,decltype(&std::free)> strings{allocateStrings(),&std::free};
 size_t used=0;
};
using Snapshot=std::shared_ptr<Data>;
inline View activeView;
inline Snapshot owner;
inline const View& data(){return activeView;}
inline bool loaded(){return bool(owner);}
inline Snapshot snapshot(){return owner;}
// Atlas and command helpers retain references to activeView members. Keep
// their addresses stable and park the buffers in the inactive snapshot.
inline void bind(Snapshot value) {
 if (value == owner) return;
 if (owner) static_cast<View&>(*owner) = std::move(activeView);
 if (value) activeView = std::move(static_cast<View&>(*value));
 else activeView = View{};
 owner = std::move(value);
}
inline void clear(){bind({});}
inline bool load(JsonVariantConst root,std::string& error){
 const auto fail=[&]{error="Не удалось прочитать ресурсы Zork. Обновите игру в магазине.";return false;};
 if(!root.is<JsonObjectConst>() || root["schema"].as<int>()!=1)return fail();
 auto next=std::make_shared<Data>();
 if(!next->strings){error="Недостаточно памяти для словаря игры.";return false;}
 const auto str=[&](JsonVariantConst value,size_t max)->const char*{
  if(!value.is<const char*>())return nullptr;
  const auto text=value.as<std::string>();
  if(text.empty() || text.size()>max || text.find('\0')!=std::string::npos || text.size()+1>Data::StringCapacity-next->used)return nullptr;
  char* dest=next->strings.get()+next->used;
  std::memcpy(dest,text.c_str(),text.size()+1);
  next->used+=text.size()+1;
  return dest;
 };
 const auto number=[](JsonVariantConst value,int low,int high,int& result){
  if(!value.is<int>())return false;
  result=value.as<int>();
  return result>=low && result<=high;
 };
 const auto bounds=[&](JsonVariantConst value,Bounds& out){
  if(!value.is<JsonArrayConst>() || value.size()!=4)return false;
  return number(value[0],-10000,10000,out.left) && number(value[1],-10000,10000,out.top) &&
   number(value[2],-10000,10000,out.right) && number(value[3],-10000,10000,out.bottom) && out.left<out.right && out.top<out.bottom;
 };
 int n=0;
 if(!number(root["story"]["release"],1,65535,n))return fail();
 next->release=n;
 if(!number(root["story"]["checksum"],1,65535,n))return fail();
 next->checksum=n;
 next->serial=str(root["story"]["serial"],6);next->sha256=str(root["story"]["sha256"],64);
 if(!next->serial || std::string(next->serial).size()!=6 || !next->sha256 || std::string(next->sha256).size()!=64)return fail();
 const auto atlas=root["atlas"];
 if(!atlas["dynamic"].isNull()){if(!atlas["dynamic"].is<bool>())return fail();next->dynamicMap=atlas["dynamic"].as<bool>();}
 if(!atlas["reference"].isNull()){
  if(!atlas["reference"].is<bool>())return fail();
  next->referenceMap=atlas["reference"].as<bool>();
  if(next->referenceMap && !next->dynamicMap)return fail();
 }
 if(!bounds(atlas["houseBounds"],next->houseBounds) || !number(atlas["houseLabel"][0],-10000,10000,next->houseLabelX) ||
    !number(atlas["houseLabel"][1],-10000,10000,next->houseLabelY))return fail();
 next->houseShort=str(atlas["houseShort"],80);next->houseLong=str(atlas["houseLong"],80);
 if(!next->houseShort || !next->houseLong)return fail();
 if(!atlas["areas"].is<JsonArrayConst>() || atlas["areas"].size()!=4)return fail();
 for(size_t i=0;i<4;++i){next->areaNames[i]=str(atlas["areas"][i][0],80);if(!next->areaNames[i] || !bounds(atlas["areas"][i][1],next->areaBounds[i]))return fail();}
 if(!atlas["places"].is<JsonArrayConst>() || atlas["places"].size()<1 || atlas["places"].size()>256)return fail();
 std::set<unsigned> ids;
 std::set<std::pair<int,int>> referencePositions;
 for(auto row:atlas["places"].as<JsonArrayConst>()){
  Place p{};if(!row.is<JsonArrayConst>() || row.size()!=5 || !number(row[0],1,65535,n) || !ids.insert(n).second)return fail();p.id=n;
  if(!number(row[1],-10000,10000,p.x) || !number(row[2],-10000,10000,p.y) || !number(row[3],0,3,n))return fail();
  p.area=n;
  if(next->referenceMap && (p.x < -256 || p.x > 256 || p.y < -256 || p.y > 256 ||
     !referencePositions.insert({p.x,p.y}).second))return fail();
  p.label=str(row[4],160);if(!p.label)return fail();next->places.push_back(p);
 }
 next->placeCount=next->places.size();
 if(!atlas["shapes"].isNull()){
  if(!next->referenceMap || !atlas["shapes"].is<JsonArrayConst>() || atlas["shapes"].size()>next->placeCount)return fail();
  for(auto row:atlas["shapes"].as<JsonArrayConst>()){
   if(!row.is<JsonArrayConst>() || row.size()!=2 || !number(row[0],1,255,n) || !ids.count(n))return fail();
   const uint16_t id=n;
   if(!number(row[1],0,2,n) || next->roomShapes[id]!=255)return fail();
   next->roomShapes[id]=uint8_t(n);
  }
 }
 // Keep the old atlas in the package for readers predating the schematic
 // view. New readers opt into the additional layout only after validating it.
 const auto schematic=atlas["schematic"];
 if(!schematic.isNull()){
  if(!schematic.is<JsonObjectConst>() || schematic["schema"].as<int>()!=1 || !schematic["areas"].is<JsonArrayConst>() || schematic["areas"].size()!=5 ||
     !schematic["places"].is<JsonArrayConst>() || schematic["places"].size()!=next->placeCount ||
     !number(schematic["nodeWidth"],80,240,next->nodeWidth) ||
     !number(schematic["nodeHeight"],48,128,next->nodeHeight))return fail();
  for(size_t i=0;i<5;++i){
   next->areaNames[i]=str(schematic["areas"][i][0],80);
   if(!next->areaNames[i] || !bounds(schematic["areas"][i][1],next->areaBounds[i]))return fail();
  }
  std::set<unsigned> schematicIds;
  std::set<std::pair<int,std::pair<int,int>>> positions;
  std::vector<Place> places;
  for(auto row:schematic["places"].as<JsonArrayConst>()){
   Place p{};
   if(!row.is<JsonArrayConst>() || row.size()!=5 || !number(row[0],1,65535,n) || !schematicIds.insert(n).second)return fail();
   p.id=n;
   if(!number(row[1],-10000,10000,p.x) || !number(row[2],-10000,10000,p.y) || !number(row[3],0,4,n))return fail();
   p.area=n;
   if(!positions.insert({p.area,{p.x,p.y}}).second)return fail();
   const auto b=next->areaBounds[p.area];
   if(p.x-next->nodeWidth/2<b.left || p.x+next->nodeWidth/2>b.right ||
      p.y-next->nodeHeight/2<b.top || p.y+next->nodeHeight/2>b.bottom)return fail();
   p.label=str(row[4],160);if(!p.label)return fail();places.push_back(p);
  }
  if(schematicIds!=ids)return fail();
  next->places=std::move(places);next->areaCount=5;next->schematic=true;
 }
 ids.clear();
 if(!root["nouns"].is<JsonArrayConst>() || root["nouns"].size()>256)return fail();
 for(auto row:root["nouns"].as<JsonArrayConst>()){
  if(!row.is<JsonArrayConst>() || row.size()!=2 || !number(row[0],1,65535,n) || !ids.insert(n).second)return fail();
  const auto word=str(row[1],128);if(!word)return fail();next->nouns.push_back({uint16_t(n),word});
 }
 if(next->nouns.empty() || !root["actions"].is<JsonArrayConst>() || root["actions"].size()<1 || root["actions"].size()>128)return fail();
 std::set<std::string> words;
 for(auto row:root["actions"].as<JsonArrayConst>()){
  if(!row.is<JsonArrayConst>() || row.size()!=3 || !number(row[2],0,7,n))return fail();
  const auto word=str(row[0],64),label=str(row[1],160);if(!word || !label || !words.insert(word).second)return fail();next->actions.push_back({word,label,n});
 }
 if(!root["links"].is<JsonArrayConst>() || root["links"].size()<1 || root["links"].size()>32)return fail();
 words.clear();
 for(auto row:root["links"].as<JsonArrayConst>()){
  const auto word=str(row[0],32),label=str(row[1],80);if(!row.is<JsonArrayConst>() || row.size()!=2 || !word || !label || !words.insert(word).second)return fail();next->links.push_back({word,label});
 }
 if(!root["grammar"].is<JsonArrayConst>() || root["grammar"].size()>128)return fail();
 for(auto row:root["grammar"].as<JsonArrayConst>()){
  const auto verb=str(row[0],64),link=str(row[1],32);if(!row.is<JsonArrayConst>() || row.size()!=3 || !verb || !link || !row[2].is<bool>())return fail();
  next->grammar.push_back({verb,link,row[2].as<bool>()});
 }
 if(!root["labels"].is<JsonObjectConst>() || root["labels"].size()>512)return fail();
 for(auto pair:root["labels"].as<JsonObjectConst>()){
  const auto label=str(pair.value(),160);const std::string key=pair.key().c_str();if(!label || key.empty() || key.size()>64)return fail();next->labels[key]=label;
 }
 const auto field=[&](const char* name,unsigned& value,int low,int high){int result=0;if(!number(root["scope"][name],low,high,result))return false;value=result;return true;};
 if(!field("invisible",next->scope.invisible,0,31) || !field("open",next->scope.open,0,31) || !field("transparent",next->scope.transparent,0,31) ||
  !field("on",next->scope.on,0,31) || !field("actor",next->scope.actor,0,31) || !field("weapon",next->scope.weapon,0,31) ||
  !field("player",next->scope.player,1,255) || !field("rooms",next->scope.rooms,1,255) || !field("localGlobals",next->scope.localGlobals,1,255) ||
  !field("globals",next->scope.globals,1,255) || !field("maxObject",next->scope.maxObject,1,255) ||
  !field("localProperty",next->scope.localProperty,1,31) || !field("pseudoProperty",next->scope.pseudoProperty,1,31))return fail();
 if(!root["scope"]["priorityObject"].isNull()) {
  int priority=0;if(!number(root["scope"]["priorityObject"],0,255,priority))return fail();next->priorityObject=unsigned(priority);
 }
 if(!root["scope"]["extraWords"].isNull()) {
  if(!root["scope"]["extraWords"].is<JsonArrayConst>() || root["scope"]["extraWords"].size()>128)return fail();
  for(auto row:root["scope"]["extraWords"].as<JsonArrayConst>()){
   int room=0;if(!row.is<JsonArrayConst>() || (row.size()!=3 && row.size()!=4) || !number(row[0],0,255,room))return fail();
   const auto word=str(row[1],128),label=str(row[2],160);if(!word || !label)return fail();
   int carried=0;if(row.size()==4 && !number(row[3],1,255,carried))return fail();
   next->extraWords.push_back({uint16_t(room),word,label,uint16_t(carried)});
  }
 }
 if(!number(root["rewards"]["maxScore"],1,100000,next->rewards.maxScore) || !root["rewards"]["ranks"].is<JsonArrayConst>() || root["rewards"]["ranks"].size()<1 || root["rewards"]["ranks"].size()>32)return fail();
 int previous=-1;for(auto row:root["rewards"]["ranks"].as<JsonArrayConst>()){
  if(!row.is<JsonArrayConst>() || row.size()!=2 || !number(row[0],0,next->rewards.maxScore,n) || n<=previous)return fail();
  const auto title=str(row[1],160);if(!title)return fail();next->rewards.ranks.push_back({n,title});previous=n;
 }
 if(next->rewards.ranks.front().minimum!=0)return fail();
 if(!root["routes"].is<JsonArrayConst>() || root["routes"].size()>64)return fail();
 for(auto row:root["routes"].as<JsonArrayConst>()){
  int from=0,to=0;if(!row.is<JsonArrayConst>() || row.size()!=3 || !number(row[0],1,65535,from) || !number(row[1],1,65535,to) || !row[2].is<JsonArrayConst>() || row[2].size()<2 || row[2].size()>32)return fail();
  Route route{unsigned(from),unsigned(to),{}};
  for(auto point:row[2].as<JsonArrayConst>()){
   Point p{};if(!point.is<JsonArrayConst>() || point.size()!=2 || !number(point[0],-10000,10000,p.x) || !number(point[1],-10000,10000,p.y))return fail();route.points.push_back(p);
  }
  next->routes.push_back(std::move(route));
 }
 zorkpackage::bind(next);error.clear();return true;
}
}
