#include <gtest/gtest.h>
#include "activities/games/textadv/ZorkPackageData.h"
#include "activities/games/textadv/ZorkCommandActions.h"
#include "activities/games/textadv/ZorkCommandScope.h"
#include "activities/games/textadv/TextAdventureCommands.h"
#include <fstream>
#include <iterator>
#include <sstream>
namespace {
using textadv::ZMachine;
struct Game {
 ZMachine vm;
 Game(){
  std::ifstream file(ZORK_APP_STORY_PATH,std::ios::binary);
  std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file),{}};
  EXPECT_TRUE(vm.load(std::move(bytes)));vm.setEchoInput(false);settle();
 }
 std::string settle(){for(int i=0;i<20000 && vm.run(2000)==ZMachine::State::Running;++i){}EXPECT_EQ(vm.state(),ZMachine::State::Input)<<vm.error();return vm.takeOutput();}
 std::string command(const std::string& value){EXPECT_TRUE(vm.submit(value));return settle();}
 void room(unsigned room){
  auto state=vm.snapshot();
  const auto get=[&](size_t at){return uint32_t(state[at])<<24|uint32_t(state[at+1])<<16|uint32_t(state[at+2])<<8|state[at+3];};
  size_t pos=56;const auto stack=get(pos);pos+=4+stack*4;const auto frames=get(pos);pos+=4;
  for(unsigned i=0;i<frames;++i){const auto locals=get(pos+16);pos+=20+locals*4;}
  const size_t memory=pos,globals=(size_t(state[memory+12])<<8)|state[memory+13];
  const size_t objects=((size_t(state[memory+10])<<8)|state[memory+11])+62;
  const auto record=[&](unsigned id){return memory+objects+(id-1)*9;};
  // A fixture relocates the player with valid V3 parent/sibling/child links.
  // All following commands execute the original story's parser and routines.
  const unsigned player=44,oldParent=state[record(player)+4],next=state[record(player)+5];
  if(oldParent){unsigned child=state[record(oldParent)+6];if(child==player)state[record(oldParent)+6]=next;
   else for(unsigned n=0;child&&n<255;++n){if(state[record(child)+5]==player){state[record(child)+5]=next;break;}child=state[record(child)+5];}}
  state[record(player)+4]=room;state[record(player)+5]=state[record(room)+6];state[record(room)+6]=player;
  state[memory+globals]=room>>8;state[memory+globals+1]=room;
  state[record(room)+2]|=0x10; // ONBIT19: fixture room is lit.
  uint32_t hash=2166136261u;for(size_t i=0;i+4<state.size();++i)hash=(hash^state[i])*16777619u;
  for(int i=0;i<4;++i)state[state.size()-4+i]=uint8_t(hash>>(24-i*8));
  ASSERT_TRUE(vm.restore(state));
 }
};
void resources(){std::ifstream f(ZORK_APP_DATA_PATH);std::string bytes{std::istreambuf_iterator<char>(f),{}};JsonDocument doc;ASSERT_FALSE(deserializeJson(doc,bytes));std::string error;ASSERT_TRUE(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error))<<error;}
}
TEST(ZorkVerbCoverage, TouchCardAndRussianRoundTripTransportThroughBothMirrors){
 resources();bool touch=false;for(const auto& action:textadv_ui::zorkcommands::Actions)if(std::string(action.word)=="touch"){touch=true;EXPECT_STREQ(action.label,"Прикоснуться");EXPECT_EQ(action.page,0);}ASSERT_TRUE(touch);
 for(const auto& pair:{std::pair<unsigned,unsigned>{110,52},{52,110}}){
  Game game;game.room(pair.first);const auto scope=textadv_ui::zorkscope::currentScope(game.vm);
  const unsigned id=pair.first==110?234:183;
  auto mirror=std::find_if(scope.words.begin(),scope.words.end(),[&](const auto& w){return w.id==id;});ASSERT_NE(mirror,scope.words.end());
  std::string command="touch";textadv_ui::zorkcommands::appendObject(command,mirror->word);
  std::map<std::string,std::string> labels;textadv_ui::zorkcommands::labels(labels);labels[mirror->word]="Зеркало";
  std::string roundTrip;ASSERT_TRUE(textadv_ui::toStoryCommand(textadv_ui::displayCommand(command,labels),labels,roundTrip));EXPECT_EQ(roundTrip,command);
  const auto reply=game.command(roundTrip);EXPECT_EQ(game.vm.currentRoomId(),pair.second)<<command<<"\n"<<reply;
 }
}
TEST(ZorkVerbCoverage, AllActionLexemesExistAndTranslatedCardsRoundTrip){
 resources();Game game;std::map<std::string,std::string> labels;textadv_ui::zorkcommands::labels(labels);
 for(const auto& action:textadv_ui::zorkcommands::Actions){SCOPED_TRACE(action.word);std::istringstream words(action.word);std::string word;while(words>>word)EXPECT_TRUE(game.vm.knowsWord(word));
  EXPECT_GE(action.page,0);EXPECT_LE(action.page,2);std::string parsed;ASSERT_TRUE(textadv_ui::toStoryCommand(textadv_ui::displayCommand(action.word,labels),labels,parsed));if(std::string(action.word)=="plug")EXPECT_TRUE(parsed=="plug" || parsed=="patch");else EXPECT_EQ(parsed,action.word);
 }
}
TEST(ZorkVerbCoverage, ExtinguishCardPutsOutCandlesInTheOriginalStory){
 resources();
 const auto& actions=textadv_ui::zorkcommands::Actions;
 const auto action=std::find_if(actions.begin(),actions.end(),[](const auto& item){return std::string(item.word)=="extinguish";});
 ASSERT_NE(action,actions.end());EXPECT_STREQ(action->label,"Потушить");EXPECT_EQ(action->page,1);
 Game game;constexpr unsigned candles=26;
 ASSERT_TRUE(game.vm.objectFlag(candles,textadv_ui::zorkscope::On));
 game.room(game.vm.objectParent(candles));
 const auto scope=textadv_ui::zorkscope::currentScope(game.vm);
 const auto object=std::find_if(scope.words.begin(),scope.words.end(),[](const auto& word){return word.id==candles;});
 ASSERT_NE(object,scope.words.end());
 std::string command=action->word;textadv_ui::zorkcommands::appendObject(command,object->word);
 std::map<std::string,std::string> labels;textadv_ui::zorkcommands::labels(labels);labels[object->word]="Свечи";
 std::string parsed;ASSERT_TRUE(textadv_ui::toStoryCommand(textadv_ui::displayCommand(command,labels),labels,parsed));
 EXPECT_EQ(parsed,command);
 const auto reply=game.command(parsed);
 EXPECT_FALSE(game.vm.objectFlag(candles,textadv_ui::zorkscope::On))<<parsed<<"\n"<<reply;
}
TEST(ZorkVerbCoverage, MatchWordRemainsAvailableAndLightsBothCandles){
 resources();Game game;constexpr unsigned matches=17,candles=26;
 std::ifstream file(ZORK_APP_LOCALE_PATH);JsonDocument locale;ASSERT_FALSE(deserializeJson(locale,file));
 std::map<uint32_t,std::string> translations;
 for(JsonPairConst row:locale["strings"].as<JsonObjectConst>())
  translations.emplace(std::stoul(row.key().c_str()),row.value().as<std::string>());
 game.vm.setTranslations(std::move(translations));
 const auto matchWord=[&](){
  const auto scope=textadv_ui::zorkscope::currentScope(game.vm);
  for(const auto& word:scope.words)if(word.id==matches)return word;
  ADD_FAILURE()<<"Matches missing from current room/inventory words";
  return textadv_ui::zorkscope::Word{};
 };
 game.room(game.vm.objectParent(matches));
 auto word=matchWord();ASSERT_EQ(word.word,"match");EXPECT_NE(word.label.find("Спички"),std::string::npos);
 game.command("take "+word.word);ASSERT_EQ(game.vm.objectParent(matches),44);
 game.room(game.vm.objectParent(candles));game.command("extinguish candles");
 ASSERT_FALSE(game.vm.objectFlag(candles,textadv_ui::zorkscope::On));
 word=matchWord();ASSERT_TRUE(word.carried);
 std::map<std::string,std::string> labels;textadv_ui::zorkcommands::labels(labels);labels[word.word]=word.label;
 std::string command="light";textadv_ui::zorkcommands::appendObject(command,word.word);
 std::string parsed;ASSERT_TRUE(textadv_ui::toStoryCommand(textadv_ui::displayCommand(command,labels),labels,parsed));
 ASSERT_EQ(parsed,"light match");const auto reply=game.command(parsed);
 ASSERT_TRUE(game.vm.objectFlag(matches,textadv_ui::zorkscope::On))<<reply;
 EXPECT_TRUE(matchWord().carried);
 command="light";textadv_ui::zorkcommands::appendObject(command,"candles");textadv_ui::zorkcommands::appendObject(command,word.word);
 ASSERT_EQ(command,"light candles with match");
 const auto candleReply=game.command(command);
 EXPECT_TRUE(game.vm.objectFlag(candles,textadv_ui::zorkscope::On))<<candleReply;
 EXPECT_TRUE(matchWord().carried);
}
TEST(ZorkVerbCoverage, NewObjectCardsUseGrammarAcceptedByTheActualStory){
 resources();
 for(const auto* action:{"count","smell","find","follow","climb","pull","knock on","brush","jump over","swim in"}){
  SCOPED_TRACE(action);Game game;game.room(110);std::string command=action;textadv_ui::zorkcommands::appendObject(command,"reflection");
  EXPECT_EQ(command,std::string(action)+" reflection");const auto reply=game.command(command);
  EXPECT_EQ(reply.find("I don't know the word"),std::string::npos)<<reply;
  EXPECT_EQ(reply.find("I don't understand that sentence"),std::string::npos)<<reply;
 }
 std::string command="brush";textadv_ui::zorkcommands::appendObject(command,"teeth");EXPECT_EQ(command,"brush teeth");
 textadv_ui::zorkcommands::appendObject(command,"screwdriver");EXPECT_EQ(command,"brush teeth with screwdriver");
 for(const auto* action:{"jump","swim"}){Game game;game.room(110);const auto reply=game.command(action);EXPECT_EQ(reply.find("I don't understand that sentence"),std::string::npos)<<reply;}
}
TEST(ZorkVerbCoverage, BareNameCardWorksForTheCyclopsWithoutKeyboard){
 resources();Game game;game.room(78);ASSERT_EQ(game.vm.objectParent(199),78);
 bool available=false;for(const auto& action:textadv_ui::zorkcommands::Actions)if(std::string(action.word)=="odysseus")available=true;ASSERT_TRUE(available);
 std::map<std::string,std::string> labels;textadv_ui::zorkcommands::labels(labels);std::string command;
 ASSERT_TRUE(textadv_ui::toStoryCommand("Одиссей",labels,command));ASSERT_EQ(command,"odysseus");
 const auto reply=game.command(command);EXPECT_NE(game.vm.objectParent(199),78)<<reply;
}

TEST(ZorkVerbCoverage, ReadDamGuidebookUsesTheCompleteRussianDocument){
 Game game;
 std::ifstream file(ZORK_APP_LOCALE_PATH);JsonDocument locale;
 ASSERT_FALSE(deserializeJson(locale,file));
 std::map<uint32_t,std::string> translations;
 for(JsonPairConst row:locale["strings"].as<JsonObjectConst>())
  translations.emplace(std::stoul(row.key().c_str()),row.value().as<std::string>());
 game.vm.setTranslations(std::move(translations));
 game.room(120); // Fixture only locates player; actual parser executes read.
 const auto reply=game.command("read guidebook");
 EXPECT_NE(reply.find("Противопаводковая плотина №3"),std::string::npos)<<reply;
 EXPECT_NE(reply.find("783"),std::string::npos)<<reply;
 EXPECT_NE(reply.find("37 миллионов"),std::string::npos)<<reply;
 EXPECT_NE(reply.find("миллиона погибших деревьев"),std::string::npos)<<reply;
 EXPECT_NE(reply.find("Справа"),std::string::npos)<<reply;
 EXPECT_EQ(reply.find("FCD#3 was constructed"),std::string::npos)<<reply;
 EXPECT_EQ(reply.find("You start your tour"),std::string::npos)<<reply;
}

TEST(ZorkVerbCoverage, HadesCandlesRequireAFreshlyLitMatchWithoutAnInterveningTurn){
 resources();Game game;constexpr unsigned matches=17,candles=26;
 game.room(game.vm.objectParent(matches));game.command("take match");
 game.room(game.vm.objectParent(candles));game.command("take candles");game.command("extinguish candles");
 game.room(38);
 const auto unlit=game.command("light candles with match");
 EXPECT_NE(unlit.find("With a matchbook"),std::string::npos)<<unlit;
 EXPECT_FALSE(game.vm.objectFlag(candles,textadv_ui::zorkscope::On));
 game.command("light match");ASSERT_TRUE(game.vm.objectFlag(matches,textadv_ui::zorkscope::On));
 const auto wait=game.command("wait");EXPECT_FALSE(game.vm.objectFlag(matches,textadv_ui::zorkscope::On))<<wait;
 const auto expired=game.command("light candles with match");
 EXPECT_NE(expired.find("With a matchbook"),std::string::npos)<<expired;
 EXPECT_FALSE(game.vm.objectFlag(candles,textadv_ui::zorkscope::On));
 game.command("light match");ASSERT_TRUE(game.vm.objectFlag(matches,textadv_ui::zorkscope::On));
 const auto lit=game.command("light candles with match");
 EXPECT_TRUE(game.vm.objectFlag(candles,textadv_ui::zorkscope::On))<<lit;
}

TEST(ZorkVerbCoverage, ReadCardCompletesTheHadesRitualAfterPickingUpDroppedCandles){
 resources();Game game;
 std::string book;
 for(unsigned id:{17u,26u,83u,196u}){
  unsigned room=game.vm.objectParent(id);
  while(game.vm.objectParent(room)!=39 && room)room=game.vm.objectParent(room);
  ASSERT_NE(room,0u);game.room(room);
  const auto scope=textadv_ui::zorkscope::currentScope(game.vm);
  const auto object=std::find_if(scope.words.begin(),scope.words.end(),[&](const auto& word){return word.id==id;});
  ASSERT_NE(object,scope.words.end())<<id;
  const auto reply=game.command("take "+object->word);
  ASSERT_EQ(game.vm.objectParent(id),44)<<reply;
  if(id==196)book=object->word;
 }
 game.room(38);game.command("ring small bell");
 ASSERT_EQ(game.vm.objectParent(26),38); // Ringing drops and extinguishes the candles.
 ASSERT_FALSE(game.vm.objectFlag(26,textadv_ui::zorkscope::On));
 game.command("take candles");ASSERT_EQ(game.vm.objectParent(26),44);
 game.command("light match");ASSERT_TRUE(game.vm.objectFlag(17,textadv_ui::zorkscope::On));
 game.command("light burning candles with match");ASSERT_TRUE(game.vm.objectFlag(26,textadv_ui::zorkscope::On));
 std::map<std::string,std::string> labels;textadv_ui::zorkcommands::labels(labels);labels[book]="Чёрная книга";
 ASSERT_EQ(labels["read"],"Читать");
 std::string command="read";textadv_ui::zorkcommands::appendObject(command,book);
 const auto displayed=textadv_ui::displayCommand(command,labels);EXPECT_EQ(displayed,"Читать Чёрная книга");
 std::string parsed;ASSERT_TRUE(textadv_ui::toStoryCommand(displayed,labels,parsed));ASSERT_EQ(parsed,command);
 const auto reply=game.command(parsed);
 EXPECT_NE(reply.find("Begone, fiends!"),std::string::npos)<<reply;
 EXPECT_NE(reply.find("flee through the walls"),std::string::npos)<<reply;
}

TEST(ZorkVerbCoverage, PutDownCardPlacesCarriedBoatOnBeachBeforeBoardingAndCrossingRiver){
 resources();Game game;
 const auto& actions=textadv_ui::zorkcommands::Actions;
 const auto action=std::find_if(actions.begin(),actions.end(),[](const auto& item){return std::string(item.word)=="put down";});
 ASSERT_NE(action,actions.end());EXPECT_STREQ(action->label,"Положить на землю");
 ASSERT_TRUE(std::any_of(actions.begin(),actions.end(),[](const auto& item){return std::string(item.word)=="drop" && std::string(item.label)=="Оставить";}));
 game.room(75);game.command("take lamp");game.command("turn on lamp");
 game.room(game.vm.objectParent(109));game.command("take pump");
 game.room(game.vm.objectParent(219));game.command("inflate boat with pump");
 ASSERT_NE(game.vm.objectParent(208),0);game.command("take boat");ASSERT_EQ(game.vm.objectParent(208),44);
 game.room(30); // Sandy Beach, with the inflated boat still carried.
 const auto refused=game.command("board boat");
 EXPECT_NE(refused.find("must be on the ground"),std::string::npos)<<refused;
 ASSERT_EQ(game.vm.objectParent(208),44);
 const auto scope=textadv_ui::zorkscope::currentScope(game.vm);
 const auto boat=std::find_if(scope.words.begin(),scope.words.end(),[](const auto& word){return word.id==208;});
 ASSERT_NE(boat,scope.words.end());ASSERT_TRUE(boat->carried);
 std::map<std::string,std::string> labels;textadv_ui::zorkcommands::labels(labels);labels[boat->word]="Лодка";
 std::string command=action->word;textadv_ui::zorkcommands::appendObject(command,boat->word);
 EXPECT_EQ(command,"put down inflat boat");
 const auto displayed=textadv_ui::displayCommand(command,labels);EXPECT_EQ(displayed,"Положить на землю Лодка");
 std::string parsed;ASSERT_TRUE(textadv_ui::toStoryCommand(displayed,labels,parsed));ASSERT_EQ(parsed,command);
 game.command(parsed);ASSERT_EQ(game.vm.objectParent(208),30);
 game.command("board boat");ASSERT_EQ(game.vm.objectParent(44),208);
 game.command("launch");ASSERT_EQ(game.vm.currentRoomId(),182); // River 4, opposite the sandy beach.
 game.command("west");EXPECT_EQ(game.vm.currentRoomId(),166); // White Cliffs South.
}
