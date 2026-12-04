#include "activities/games/apps/LuaGameRuntime.h"
#include <gtest/gtest.h>
#include <map>
#include <string>
using namespace paperio_apps;
namespace {
const char* base=R"lua(
function init(saved,resume) value=saved..(resume and '+' or '-') end
function event(key) value=value..key end
function render(w,h)
 paper.header('Йога');paper.text(1,2,'Текст',3)
 paper.rect(3,4,5,6,true,true,2);paper.line(1,2,3,4,2)
 paper.circle(5,6,7,true,false,3);paper.hints('Назад','Выбор','Вверх','Вниз')
end
function serialize() return value end
)lua";
}
TEST(LuaGameRuntime, LoadsRealSourceCallsCallbacksAndBuffersCommands){
 LuaGameRuntime vm;std::string error,saved;
 ASSERT_TRUE(vm.load(base,error))<<error;ASSERT_TRUE(vm.init("data",true,error))<<error;
 ASSERT_TRUE(vm.event("confirm",error));ASSERT_TRUE(vm.serialize(saved,error));EXPECT_EQ(saved,"data+confirm");
 ASSERT_TRUE(vm.render(480,800,error))<<error;ASSERT_EQ(vm.frame().size(),6u);
 EXPECT_EQ(vm.frame()[0].kind,DrawCommand::Kind::Header);EXPECT_EQ(vm.frame()[0].text,"Йога");
 EXPECT_EQ(vm.frame()[1].font,3);EXPECT_TRUE(vm.frame()[2].filled);EXPECT_TRUE(vm.frame()[2].white);
 EXPECT_EQ(vm.frame()[3].width,2);EXPECT_EQ(vm.frame()[4].r,7);EXPECT_EQ(vm.frame()[5].hints[1],"Выбор");
 EXPECT_GT(vm.heapBytes(),0u);EXPECT_LT(vm.heapBytes(),LuaGameRuntime::HeapLimit);
}
TEST(LuaGameRuntime, StorageBinaryRoundTripAndExitAreGeneric){
 LuaGameRuntime vm;std::string error,saved;std::map<std::string,std::string> storage;
 vm.setStorage([&](const auto& key){return storage[key];},[&](const auto& key,const auto& bytes){storage[key]=bytes;return true;});
 ASSERT_TRUE(vm.load(R"lua(
 function init(s,r) assert(paper.save('peg-english','a\0b')) end
 function event(k) paper.exit() end
 function serialize() return paper.load('peg-english') end
 function render(w,h) end
 )lua",error))<<error;
 ASSERT_TRUE(vm.init("",false,error));ASSERT_TRUE(vm.serialize(saved,error));EXPECT_EQ(saved,std::string("a\0b",3));
 ASSERT_TRUE(vm.event("back",error));EXPECT_TRUE(vm.exitRequested());
 vm.reset();EXPECT_EQ(vm.heapBytes(),0u);EXPECT_FALSE(vm.exitRequested());
}
TEST(LuaGameRuntime, HasNoIoFilesystemModuleBytecodeOrBudgetBypass){
 LuaGameRuntime vm;std::string error;
 ASSERT_TRUE(vm.load(R"lua(
 assert(io==nil and os==nil and package==nil and require==nil and debug==nil and coroutine==nil)
 assert(load==nil and loadfile==nil and dofile==nil and string.dump==nil)
 assert(pcall==nil and xpcall==nil and collectgarbage==nil and setmetatable==nil and getmetatable==nil)
 function init(s,r) end function event(k) end function render(w,h) end function serialize() return '' end
 )lua",error))<<error;
 EXPECT_FALSE(vm.load(std::string("\x1bLua",4),error));
}
TEST(LuaGameRuntime, InfiniteLoopsAndHugeLuaAllocationsStopWithoutHanging){
 LuaGameRuntime vm;std::string error;
 EXPECT_FALSE(vm.load("while true do end",error));EXPECT_NE(error.find("budget"),std::string::npos);
 ASSERT_TRUE(vm.load("function init(s,r) while true do end end",error));
 EXPECT_FALSE(vm.init("",false,error));EXPECT_NE(error.find("budget"),std::string::npos);
 EXPECT_FALSE(vm.load("x=string.rep('x',1024*1024)",error));EXPECT_NE(error.find("memory"),std::string::npos);
 ASSERT_TRUE(vm.load(base,error));ASSERT_TRUE(vm.init("",false,error));
}
TEST(LuaGameRuntime, InvalidApiValuesAndOversizedFramesFailAtomically){
 LuaGameRuntime vm;std::string error;
 ASSERT_TRUE(vm.load(std::string(base)+"\nfunction event(k) fail=true end\nfunction render(w,h) paper.text(1,2,'ok'); if fail then paper.rect(1,2,3,-1,true) end end",error));
 ASSERT_TRUE(vm.init("",false,error));ASSERT_TRUE(vm.render(480,800,error));ASSERT_EQ(vm.frame().size(),1u);
 ASSERT_TRUE(vm.event("confirm",error));EXPECT_FALSE(vm.render(480,800,error));ASSERT_EQ(vm.frame().size(),1u);
 ASSERT_TRUE(vm.load("function render(w,h) for i=1,1025 do paper.line(1,2,3,4) end end",error));
 EXPECT_FALSE(vm.render(480,800,error));EXPECT_TRUE(vm.frame().empty());EXPECT_NE(error.find("drawing"),std::string::npos);
 ASSERT_TRUE(vm.load("function render(w,h) paper.text(1,2,string.rep('a',1025)) end",error));EXPECT_FALSE(vm.render(480,800,error));
 ASSERT_TRUE(vm.load("function render(w,h) paper.text(1,2,'hi',9) end",error));EXPECT_FALSE(vm.render(480,800,error));
}
TEST(LuaGameRuntime, LimitsSaveKeysBytesOperationsAndReturnedPayloads){
 LuaGameRuntime vm;std::string error,result;
 ASSERT_TRUE(vm.load("function init(s,r) paper.load('../other-game') end",error));EXPECT_FALSE(vm.init("",false,error));
 ASSERT_TRUE(vm.load("function init(s,r) for i=1,33 do paper.load('slot') end end",error));EXPECT_FALSE(vm.init("",false,error));
 EXPECT_NE(error.find("storage operation"),std::string::npos);
 ASSERT_TRUE(vm.load("function serialize() return string.rep('a',16385) end",error));EXPECT_FALSE(vm.serialize(result,error));
 ASSERT_TRUE(vm.load("function serialize() return {} end",error));EXPECT_FALSE(vm.serialize(result,error));
 ASSERT_TRUE(vm.load("function init(s,r) end",error));EXPECT_FALSE(vm.init(std::string(16385,'a'),false,error));
 ASSERT_TRUE(vm.load("function init(s,r) paper.text(1,2,'no') end",error));EXPECT_FALSE(vm.init("",false,error));
}
TEST(LuaGameRuntime, MissingCallbacksAndMalformedSourceAreReported){
 LuaGameRuntime vm;std::string error,result;
 EXPECT_FALSE(vm.load("function ???",error));EXPECT_FALSE(vm.event("confirm",error));
 ASSERT_TRUE(vm.load("x=1",error));EXPECT_FALSE(vm.init("",false,error));EXPECT_NE(error.find("missing"),std::string::npos);
 EXPECT_FALSE(vm.render(0,800,error));EXPECT_FALSE(vm.event("",error));
 EXPECT_FALSE(vm.load(std::string(LuaGameRuntime::SourceLimit+1,'x'),error));
}

#include "activities/games/pegsolitaire/PegSolitaireModel.h"
#include <fstream>
#include <iterator>
static std::string yogaSource(){std::ifstream file(YOGA_SOURCE_PATH);return {std::istreambuf_iterator<char>(file),{}};}
TEST(LuaYoga, RunsOfflineRendersAndRestoresWithoutBuiltInGameCode){
 std::map<std::string,std::string> storage;
 auto setup=[&](LuaGameRuntime& vm){vm.setStorage([&](const auto& k){return storage[k];},[&](const auto& k,const auto& v){storage[k]=v;return true;});};
 LuaGameRuntime vm;setup(vm);std::string error,state;
 ASSERT_TRUE(vm.load(yogaSource(),error))<<error;ASSERT_TRUE(vm.init("",false,error))<<error;
 ASSERT_TRUE(vm.render(480,800,error))<<error;ASSERT_GT(vm.frame().size(),6u);
 ASSERT_TRUE(vm.event("confirm",error));ASSERT_TRUE(vm.render(480,800,error))<<error;
 size_t circles=0;for(const auto& c:vm.frame())circles+=c.kind==DrawCommand::Kind::Circle;EXPECT_EQ(circles,33u);
 for(const char* event:{"left","confirm","right","confirm","back","down","down","down","confirm"})ASSERT_TRUE(vm.event(event,error))<<error;
 ASSERT_TRUE(vm.serialize(state,error));EXPECT_EQ(state.substr(0,4),std::string("YOG\1",4));
 ASSERT_FALSE(storage.empty());
 LuaGameRuntime restored;setup(restored);ASSERT_TRUE(restored.load(yogaSource(),error));
 ASSERT_TRUE(restored.init(state,true,error))<<error;std::string copy;ASSERT_TRUE(restored.serialize(copy,error));EXPECT_EQ(copy,state);
 ASSERT_TRUE(restored.render(480,800,error));ASSERT_TRUE(restored.event("long_back",error));EXPECT_TRUE(restored.exitRequested());
 EXPECT_LT(vm.heapBytes(),LuaGameRuntime::HeapLimit);
}
TEST(LuaYoga, BothBoardRulesLegalJumpsUndoAndLegacyBytesMatchOriginalModel){
 const auto source=yogaSource()+R"lua(
 local testResult=''
 function init(saved,resume) reset(tonumber(saved));testResult='' end
 function event(command)
   local op,a,b=command:match('([^:]+):(%d+):(%d+)')
   if not op then op=command end
   if op=='legal' then testResult=tostring(not not legal(tonumber(a)+1,tonumber(b)+1))
   elseif op=='jump' then testResult=tostring(jump(tonumber(a)+1,tonumber(b)+1))
   elseif op=='undo' then testResult=tostring(undo())
   elseif op=='bytes' then testResult=encodeBoard()
   elseif op=='state' then
     local bits={};for i=1,#S.cells do bits[i]=S.pegs[i] and '1' or '0' end
     testResult=count()..':'..#S.history..':'..table.concat(bits)
   end
 end
 function serialize() return testResult end
 )lua";
 for(int kind=0;kind<2;++kind){
  LuaGameRuntime vm;std::string error,value;
  ASSERT_TRUE(vm.load(source,error))<<error;ASSERT_TRUE(vm.init(std::to_string(kind),false,error));
  PegSolitaireModel original(static_cast<PegSolitaireModel::Board>(kind));
  const auto query=[&](const std::string& text){EXPECT_TRUE(vm.event(text,error))<<error;EXPECT_TRUE(vm.serialize(value,error))<<error;return value;};
  const auto same=[&](){
   std::string expected=std::to_string(original.count())+":"+std::to_string(original.moves())+":";
   for(int i=0;i<original.size();++i)expected+=original.occupied(i)?'1':'0';
   EXPECT_EQ(query("state"),expected);
  };
  same();
  while(original.anyMove()){
   int from=-1,to=-1;
   for(int a=0;a<original.size();++a)for(int b=0;b<original.size();++b){
    const bool legal=original.legal(a,b);
    ASSERT_EQ(query("legal:"+std::to_string(a)+":"+std::to_string(b)),legal?"true":"false");
    if(legal && from<0){from=a;to=b;}
   }
   ASSERT_GE(from,0);ASSERT_TRUE(original.jump(from,to));
   ASSERT_EQ(query("jump:"+std::to_string(from)+":"+std::to_string(to)),"true");same();
   std::string bytes="PEG";bytes.push_back(1);bytes.push_back(kind);bytes.push_back(original.moves());
   for(auto j:original.history()){bytes.push_back(j.from);bytes.push_back(j.to);}
   ASSERT_EQ(query("bytes"),bytes);
  }
  while(original.moves()){
   ASSERT_TRUE(original.undo());ASSERT_EQ(query("undo"),"true");same();
  }
  EXPECT_EQ(query("undo"),"false");
 }
}

#include "activities/games/apps/AppSaveCodec.h"
TEST(AppSaveCodec, RoundTripsEmptyBinaryAndMaximumGameSave){
 for(const auto& payload:std::vector<std::string>{std::string(),std::string("a\0b\xff",4),std::string(LuaGameRuntime::SaveLimit,'x')}){
  const auto stored=packSave(payload);EXPECT_EQ(stored.size(),payload.size()+8);
  EXPECT_EQ(stored.substr(0,4),"PAS1");std::string out="unchanged";
  ASSERT_TRUE(unpackSave(stored,out));EXPECT_EQ(out,payload);
 }
}
TEST(AppSaveCodec, DetectsCorruptionTruncationAndWrongVersionWithoutChangingOutput){
 const auto stored=packSave(std::string("state\0binary",12));
 for(size_t size=0;size<stored.size();++size){
  std::string out="sentinel";EXPECT_FALSE(unpackSave(stored.substr(0,size),out));EXPECT_EQ(out,"sentinel");
 }
 for(size_t at=0;at<stored.size();++at){
  auto damaged=stored;damaged[at]^=0x40;std::string out="sentinel";
  EXPECT_FALSE(unpackSave(damaged,out))<<at;EXPECT_EQ(out,"sentinel");
 }
 std::string out="sentinel";EXPECT_FALSE(unpackSave(stored+"extra",out));EXPECT_EQ(out,"sentinel");
 EXPECT_FALSE(unpackSave("PEG\1raw",out));EXPECT_EQ(out,"sentinel");
}

TEST(LuaGameRuntimeClock, InjectedMonotonicTimeIsAvailableAndSurvivesReload) {
 paperio_apps::LuaGameRuntime vm;uint64_t seconds=123;vm.setClock([&]{return seconds;});std::string error,saved;
 const std::string source="function init() end function event() end function render() end function serialize() return tostring(paper.time()) end";
 ASSERT_TRUE(vm.load(source,error))<<error;ASSERT_TRUE(vm.init("",false,error));ASSERT_TRUE(vm.serialize(saved,error));EXPECT_EQ(saved,"123");
 seconds=456;ASSERT_TRUE(vm.serialize(saved,error));EXPECT_EQ(saved,"456");
 ASSERT_TRUE(vm.load(source,error));ASSERT_TRUE(vm.init("",false,error));ASSERT_TRUE(vm.serialize(saved,error));EXPECT_EQ(saved,"456");
}

TEST(LuaGameRuntimeTicks, CooperativeWorkSurvivesDrawingAndSerializationAndStopsOnCompletion) {
 paperio_apps::LuaGameRuntime vm;std::string error,saved;
 ASSERT_TRUE(vm.load("n=0 function init() paper.again() end function event(k) n=n+1 if n<3 then paper.again() end end function render() end function serialize() return tostring(n) end",error));
 ASSERT_TRUE(vm.init("",false,error));EXPECT_TRUE(vm.wantsTick());
 ASSERT_TRUE(vm.render(480,800,error));ASSERT_TRUE(vm.serialize(saved,error));EXPECT_TRUE(vm.wantsTick());EXPECT_EQ(saved,"0");
 for(int i=1;i<=3;++i){ASSERT_TRUE(vm.event("tick",error));EXPECT_EQ(vm.wantsTick(),i<3);}
 ASSERT_TRUE(vm.serialize(saved,error));EXPECT_EQ(saved,"3");
 ASSERT_TRUE(vm.load("function init() paper.again() end function event() paper.again() error('failed') end function render() end function serialize() return '' end",error));
 ASSERT_TRUE(vm.init("",false,error));EXPECT_FALSE(vm.event("tick",error));EXPECT_FALSE(vm.wantsTick());
}

TEST(LuaGameRuntimeBitmap, PacksScaledSpritesInOneBoundedCommandAndSupportsStatusFont) {
 paperio_apps::LuaGameRuntime vm;std::string error,saved;vm.setDate([]{return uint32_t(20261203);});vm.setSeed([]{return uint32_t(0xffffffffu);});
 ASSERT_TRUE(vm.load("function init() end function event() end function render() paper.bitmap(10,20,44,string.rep('aB12',16));paper.text(2,3,'HUD',5) end function serialize() return tostring(paper.date())..':'..tostring(paper.seed()) end",error));
 ASSERT_TRUE(vm.init("",false,error));ASSERT_TRUE(vm.render(480,800,error))<<error;ASSERT_EQ(vm.frame().size(),2u);
 EXPECT_EQ(vm.frame()[0].kind,paperio_apps::DrawCommand::Kind::Bitmap);EXPECT_EQ(vm.frame()[0].w,44);EXPECT_EQ(vm.frame()[0].h,44);EXPECT_EQ(vm.frame()[0].text.size(),64u);EXPECT_EQ(vm.frame()[1].font,5);
 ASSERT_TRUE(vm.serialize(saved,error));EXPECT_EQ(saved,"20261203:4294967295");
}
TEST(LuaGameRuntimeBitmap, RejectsMalformedDataAndBoundsAndKeepsPreviousFrame) {
 for(const auto& expression:{"paper.bitmap(0,0,16,'bad')","paper.bitmap(0,0,16,string.rep('z',64))","paper.bitmap(0,0,0,string.rep('f',64))","paper.bitmap(0,0,129,string.rep('f',64))"}){
  paperio_apps::LuaGameRuntime vm;std::string error;
  ASSERT_TRUE(vm.load(std::string("function init() end function event() end function serialize() return '' end function render() ")+expression+" end",error));
  ASSERT_TRUE(vm.init("",false,error));EXPECT_FALSE(vm.render(480,800,error));EXPECT_TRUE(vm.frame().empty());
 }
}

#include "activities/games/apps/AppHoldButton.h"
TEST(LuaGameRuntimeMetrics, UsesBoundedFontCallbacksAndDynamicInputProfiles){
 LuaGameRuntime vm;std::string error,saved;
 vm.setTextWidth([](const std::string& text,int font){return int(text.size())*font;});
 vm.setLineHeight([](int font){return font+10;});vm.setTextHeight([](int font){return font+5;});
 ASSERT_TRUE(vm.load("function init() paper.controls(true,true,false) end function event() paper.controls(false,false,true) end function render() end function serialize() return paper.text_width('abc',5)..':'..paper.line_height(5)..':'..paper.text_height(5) end",error));
 ASSERT_TRUE(vm.init("",false,error));EXPECT_EQ(vm.requestedHolds(),3);EXPECT_FALSE(vm.repeatsArrows());
 ASSERT_TRUE(vm.serialize(saved,error));EXPECT_EQ(saved,"15:15:10");
 ASSERT_TRUE(vm.event("long_right",error));EXPECT_EQ(vm.requestedHolds(),0);EXPECT_TRUE(vm.repeatsArrows());
}
TEST(LuaGameHoldInput, EmitsExactlyOnceAndSuppressesReleaseAcrossProfileChange){
 paperio_apps::AppHoldButton hold;using A=paperio_apps::AppHoldButton::Action;
 EXPECT_EQ(hold.update(true,true,true,false,100),A::None);
 EXPECT_EQ(hold.update(true,false,true,false,749),A::None);
 EXPECT_EQ(hold.update(true,false,true,false,750),A::Long);EXPECT_TRUE(hold.blocksNormal());
 EXPECT_EQ(hold.update(false,false,true,false,800),A::None);EXPECT_TRUE(hold.blocksNormal());
 EXPECT_EQ(hold.update(false,false,false,true,900),A::IgnoreRelease);EXPECT_FALSE(hold.blocksNormal());
 EXPECT_EQ(hold.update(true,true,true,false,1000),A::None);
 EXPECT_EQ(hold.update(true,false,false,true,1100),A::Short);
 EXPECT_EQ(hold.update(true,true,true,false,0xffffff00u),A::None);
 EXPECT_EQ(hold.update(true,false,true,false,0x189u),A::None);
 EXPECT_EQ(hold.update(true,false,true,false,0x18au),A::Long);
}
TEST(LuaGameSourceView, CompilesOnlyTheRequestedRangeAndOwnsCodeAfterCallerFreesSource){
 LuaGameRuntime vm;std::string error,saved;
 std::string source="invalid prefix ";const auto offset=source.size();
 source+="local n=17 function init() end function event() n=n+1 end function render() end function serialize() return tostring(n) end";
 const auto length=source.size()-offset;source+=" invalid suffix";
 ASSERT_TRUE(vm.load(std::string_view(source.data()+offset,length),error))<<error;
 source.assign(120000,'x');source.clear();source.shrink_to_fit();
 ASSERT_TRUE(vm.init("",false,error));ASSERT_TRUE(vm.event("confirm",error));ASSERT_TRUE(vm.serialize(saved,error));EXPECT_EQ(saved,"18");
}
