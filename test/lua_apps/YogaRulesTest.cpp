#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include "activities/games/pegsolitaire/PegSolitaireModel.h"
#include <fstream>
#include <iterator>
#include <map>
#include <random>

namespace {
std::string yogaSource() {
  std::ifstream file(YOGA_SOURCE_PATH,std::ios::binary);
  std::string source{std::istreambuf_iterator<char>(file),{}};
  // Test-only bridge appended to the SAME chunk: these local helpers remain
  // private in the distributed application. Every call still uses real VM
  // instruction/heap limits and the production callback machinery.
  source+=R"lua(
local actual_event=event
function event(key)
  local kind=key:match('^test%-reset:(%d)$')
  if kind then reset(tonumber(kind));S.screen='playing';return end
  local from,to=key:match('^test%-jump:(%d+),(%d+)$')
  if from then assert(jump(tonumber(from)+1,tonumber(to)+1));return end
  if key=='test-undo' then assert(undo());return end
  if key=='test-empty-undo' then assert(not undo());return end
  local dr,dc=key:match('^test%-nav:(%-?%d+),(%-?%d+)$')
  if dr then navigate(tonumber(dr),tonumber(dc));assert(paper.save('test-cursor',tostring(S.cursor-1)));return end
  if key=='test-invalid' then
    assert(not legal(0,1) and not legal(1,0) and not legal(99,1))
    assert(index(1,-1)==nil and index(2,8)==nil and index(-1,2)==nil)
    return
  end
  actual_event(key)
end
)lua";
  return source;
}
std::string encoded(const PegSolitaireModel& model) {
  std::string result="PEG";result.push_back(1);result.push_back(static_cast<char>(model.board()));
  result.push_back(static_cast<char>(model.moves()));
  for(const auto& jump:model.history()){result.push_back(jump.from);result.push_back(jump.to);}
  return result;
}
void checkSession(paperio_apps::LuaGameRuntime& vm,const PegSolitaireModel& model) {
  std::string state,error;ASSERT_TRUE(vm.serialize(state,error))<<error;
  ASSERT_GE(state.size(),18u);EXPECT_EQ(state.substr(12),encoded(model));
}
}

TEST(YogaExternalApplication, RulesAndSavesMatchNativeForBothBoards) {
  const auto source=yogaSource();std::mt19937 rng(20261202);
  for(int kind=0;kind<2;++kind)for(int game=0;game<24;++game){
    paperio_apps::LuaGameRuntime vm;std::string error;
    vm.setStorage([](const std::string&){return std::string();},[](const std::string&,const std::string&){return true;});
    ASSERT_TRUE(vm.load(source,error))<<error;ASSERT_TRUE(vm.init("",false,error))<<error;
    ASSERT_TRUE(vm.event("test-reset:"+std::to_string(kind),error))<<error;
    ASSERT_TRUE(vm.event("test-invalid",error))<<error;
    PegSolitaireModel model(static_cast<PegSolitaireModel::Board>(kind));checkSession(vm,model);
    ASSERT_TRUE(vm.event("test-empty-undo",error))<<error;
    while(model.anyMove()) {
      std::vector<std::pair<int,int>> choices;
      for(int from=0;from<model.size();++from)for(int to=0;to<model.size();++to)
        if(model.legal(from,to))choices.emplace_back(from,to);
      const auto jump=choices[rng()%choices.size()];
      const auto command="test-jump:"+std::to_string(jump.first)+","+std::to_string(jump.second);
      ASSERT_TRUE(model.jump(jump.first,jump.second));ASSERT_TRUE(vm.event(command,error))<<error;checkSession(vm,model);
      if(rng()%3==0) {
        ASSERT_TRUE(model.undo());ASSERT_TRUE(vm.event("test-undo",error))<<error;checkSession(vm,model);
        ASSERT_TRUE(model.jump(jump.first,jump.second));ASSERT_TRUE(vm.event(command,error))<<error;checkSession(vm,model);
      }
      // Simulate power loss / app unloading: deserialize through normal init,
      // then ensure the restored history and every following move agree.
      if(rng()%5==0){std::string state;ASSERT_TRUE(vm.serialize(state,error));ASSERT_TRUE(vm.init(state,true,error))<<error;checkSession(vm,model);}
    }
    EXPECT_EQ(model.moves()+model.count(),kind==0?32:14);
    ASSERT_TRUE(vm.render(480,800,error))<<error;
    EXPECT_LT(vm.frame().size(),200u);
    EXPECT_LT(vm.heapBytes(),paperio_apps::LuaGameRuntime::HeapLimit);
  }
}

TEST(YogaExternalApplication, DirectionalNavigationMatchesNative) {
  for(int kind=0;kind<2;++kind){
    paperio_apps::LuaGameRuntime vm;std::map<std::string,std::string> saved;std::string error;
    vm.setStorage([](const std::string&){return std::string();},[&](const std::string& key,const std::string& bytes){saved[key]=bytes;return true;});
    ASSERT_TRUE(vm.load(yogaSource(),error))<<error;ASSERT_TRUE(vm.init("",false,error))<<error;
    ASSERT_TRUE(vm.event("test-reset:"+std::to_string(kind),error))<<error;
    PegSolitaireModel model(static_cast<PegSolitaireModel::Board>(kind));int cursor=model.initialHole();
    for(int pass=0;pass<12;++pass)for(const auto& d:std::vector<std::pair<int,int>>{{-1,0},{0,-1},{1,0},{0,1}}){
      cursor=model.navigate(cursor,d.first,d.second);
      ASSERT_TRUE(vm.event("test-nav:"+std::to_string(d.first)+","+std::to_string(d.second),error))<<error;
      EXPECT_EQ(saved["test-cursor"],std::to_string(cursor));
    }
  }
}

TEST(YogaExternalApplication, ReadsExistingPegBinarySaves) {
  for(int kind=0;kind<2;++kind){
    PegSolitaireModel model(static_cast<PegSolitaireModel::Board>(kind));
    for(int move=0;move<5 && model.anyMove();++move){
      bool made=false;
      for(int a=0;a<model.size()&&!made;++a)for(int b=0;b<model.size()&&!made;++b)if(model.jump(a,b))made=true;
    }
    const auto board=encoded(model);
    const auto prefs=std::string("PEG")+char(1)+char(kind)+char(30)+char(12);
    paperio_apps::LuaGameRuntime vm;std::string error;
    vm.setStorage([&](const std::string& key){return key=="peg-prefs"?prefs:key==(kind==0?"peg-english":"peg-triangle")?board:std::string();},[](const std::string&,const std::string&){return true;});
    ASSERT_TRUE(vm.load(yogaSource(),error));ASSERT_TRUE(vm.init("",true,error))<<error;checkSession(vm,model);
  }
}

TEST(YogaExternalApplication, ButtonFlowPersistsMovesAndUndoWithoutNetwork) {
  std::map<std::string,std::string> disk;std::string error;
  paperio_apps::LuaGameRuntime vm;
  vm.setStorage([&](const std::string& key){return disk[key];},[&](const std::string& key,const std::string& value){disk[key]=value;return true;});
  ASSERT_TRUE(vm.load(yogaSource(),error));ASSERT_TRUE(vm.init("",false,error));
  ASSERT_TRUE(vm.event("confirm",error)); // Continue.
  // Move from centre hole to a peg two rows above, then jump into the centre.
  for(const char* key:{"up","up","confirm","down","down","confirm"})ASSERT_TRUE(vm.event(key,error))<<error;
  PegSolitaireModel model;ASSERT_TRUE(model.jump(model.index(1,3),model.initialHole()));checkSession(vm,model);
  EXPECT_EQ(disk["peg-english"],encoded(model));
  for(const char* key:{"back","down","confirm"})ASSERT_TRUE(vm.event(key,error))<<error;
  ASSERT_TRUE(model.undo());checkSession(vm,model);EXPECT_EQ(disk["peg-english"],encoded(model));
  // Change field from the menu, then relaunch from private save bytes.
  for(const char* key:{"back","down","down","down","confirm"})ASSERT_TRUE(vm.event(key,error))<<error;
  std::string state;ASSERT_TRUE(vm.serialize(state,error));EXPECT_EQ(state[4],1);
  paperio_apps::LuaGameRuntime relaunched;
  relaunched.setStorage([&](const std::string& key){return disk[key];},[&](const std::string& key,const std::string& value){disk[key]=value;return true;});
  ASSERT_TRUE(relaunched.load(yogaSource(),error));ASSERT_TRUE(relaunched.init("",true,error));
  PegSolitaireModel triangle(PegSolitaireModel::Board::Triangle);checkSession(relaunched,triangle);
}

TEST(YogaExternalApplication, FailedSavePreventsExitAndShowsRecoveryMessage) {
  paperio_apps::LuaGameRuntime vm;std::string error;
  vm.setStorage([](const std::string&){return std::string();},[](const std::string&,const std::string&){return false;});
  ASSERT_TRUE(vm.load(yogaSource(),error));ASSERT_TRUE(vm.init("",false,error));
  ASSERT_TRUE(vm.event("long_back",error));EXPECT_FALSE(vm.exitRequested());
  ASSERT_TRUE(vm.render(480,800,error))<<error;
  bool found=false;
  for(const auto& draw:vm.frame())if(draw.text.find("сохранить")!=std::string::npos)found=true;
  EXPECT_TRUE(found);
}

TEST(YogaExternalApplication, CorruptPrimaryFallsBackToValidBackupAndTemporary) {
  for(int kind=0;kind<2;++kind)for(const std::string suffix:{"-backup","-temporary"}){
    PegSolitaireModel model(static_cast<PegSolitaireModel::Board>(kind));
    for(int move=0;move<5 && model.anyMove();++move){
      bool made=false;
      for(int a=0;a<model.size()&&!made;++a)for(int b=0;b<model.size()&&!made;++b)if(model.jump(a,b))made=true;
    }
    const auto key=kind==0?"peg-english":"peg-triangle";
    std::map<std::string,std::string> disk;
    disk["peg-prefs"]="corrupt";
    disk["peg-prefs-backup"]="broken backup";
    disk[std::string("peg-prefs")+suffix]=std::string("PEG")+char(1)+char(kind)+char(27)+char(11);
    // Structurally correct header but illegal jump must not suppress backup.
    disk[key]=std::string("PEG")+char(1)+char(kind)+char(1)+char(255)+char(255);
    disk[std::string(key)+"-backup"]="broken backup";
    disk[std::string(key)+suffix]=encoded(model);
    paperio_apps::LuaGameRuntime vm;std::string error;
    vm.setStorage([&](const std::string& name){return disk[name];},[&](const std::string& name,const std::string& value){disk[name]=value;return true;});
    ASSERT_TRUE(vm.load(yogaSource(),error));ASSERT_TRUE(vm.init("",true,error))<<error;
    checkSession(vm,model);
    std::string state;ASSERT_TRUE(vm.serialize(state,error));
    EXPECT_EQ(static_cast<unsigned char>(state[10]),27);
    EXPECT_EQ(static_cast<unsigned char>(state[11]),11);
  }
}
