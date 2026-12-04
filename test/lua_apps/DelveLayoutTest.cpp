#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include <GfxRenderer.h>
#include "UiFonts.h"
#include "fontIds.h"
#include "activities/games/delve/DelveModel.h"
#include "activities/games/delve/DelveSprites.h"
#include <Utf8.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <iomanip>
#include <set>
#include <sstream>
#include <map>
#include <string>
#include <vector>

namespace {
using Vm=paperio_apps::LuaGameRuntime;
using Command=paperio_apps::DrawCommand;
std::string layoutSource(){
 std::ifstream file(DELVE_SOURCE_PATH,std::ios::binary);
 std::string result{std::istreambuf_iterator<char>(file),{}};
 result+=R"lua(
local layout_normal_event=event
function event(key)
 local seed=key:match('^layout%-start%-(%d+)$')
 if seed then game:start(tonumber(seed));S.haveRun=true;S.savedAvailable=true;S.screen='playing';S.selected=1;return end
 local scale=key:match('^layout%-scale%-(%d)$')
 if scale then S.large=tonumber(scale)==1;return end
 local msg=key:match('^layout%-message%-(%d+)$')
 if msg then game.messages={{event=tonumber(msg),value=4,subject=3}};S.screen='playing';return end
 local scene=key:match('^layout%-screen%-(.+)$')
 if scene then S.screen=scene;S.selected=1;S.helpPage=1;S.helpReturn='title';S.settingsReturn='title';S.bagIndex=1;return end
 local selected=key:match('^layout%-selected%-(%d+)$')
 if selected then S.selected=tonumber(selected);return end
 local page=key:match('^layout%-help%-(%d+)$')
 if page then S.screen='help';S.helpPage=tonumber(page);return end
 if key=='layout-stress' then
  local r=game.run;r.x=7;r.y=9;r.hp=1000;r.maxHp=1000;r.depth=10;r.level=50;r.gold=4294967295;r.torch=600
  r.monsters={};r.items={};r.bag={}
  for y=0,18 do for x=0,14 do local i=M.index(x,y);r.map[i]=(x==0 or x==14 or y==0 or y==18) and 0 or 1;r.seen[i]=1;r.visible[i]=1 end end
  r.map[M.index(2,6)]=0;r.map[M.index(10,11)]=0
  r.map[M.index(3,8)]=2;r.map[M.index(4,8)]=3;r.map[M.index(5,8)]=4
  for k=0,8 do r.monsters[#r.monsters+1]={x=3+k%5,y=6+k//5,kind=k,hp=M.rule(k).hp,awake=0,sleep=1,lost=0} end
  for k=0,6 do r.items[#r.items+1]={kind=k,type=0,plus=50,x=4+k%4,y=8+k//4,amount=65535} end
  for k=1,12 do r.bag[k]={kind=(k-1)%4,type=4,plus=50,x=0,y=0,amount=0} end
  for k=1,5 do r.knownPotions[k]=1 end;for k=1,6 do r.knownScrolls[k]=1 end
  game.messages={{event=10,value=999,subject=8},{event=25,value=50,subject=8},{event=19,value=0,subject=0}}
  S.haveRun=true;S.savedAvailable=true;S.runs=100000000;S.wins=100000000;S.deepest=10;S.screen='playing';return
 end
 if key=='layout-rest' then
  game:start(424242);local r=game.run;r.x=7;r.y=9;r.hp=1;r.maxHp=20;r.regen=0;r.torch=300;r.turns=0;r.monsters={};r.items={}
  for y=0,18 do for x=0,14 do local i=M.index(x,y);r.map[i]=(x==0 or x==14 or y==0 or y==18) and 0 or 1;r.seen[i]=1;r.visible[i]=1 end end
  game:updateSight();S.haveRun=true;S.savedAvailable=true;S.screen='playing';return
 end
 if key=='layout-max-save' then
  game:start(998877);local r=game.run;r.x=7;r.y=9;r.depth=10;r.level=50;r.hp=1000;r.maxHp=1000;r.torch=600;r.strength=100;r.weaponPlus=50;r.armourPlus=50
  r.monsters={};r.items={};r.bag={}
  for y=0,18 do for x=0,14 do local i=M.index(x,y);r.map[i]=(x==0 or x==14 or y==0 or y==18) and 0 or 1;r.seen[i]=1;r.visible[i]=1 end end
  for k=0,15 do r.monsters[k+1]={x=1+k%12,y=1+k//12,kind=k%9,hp=M.rule(k%9).hp,awake=1,sleep=0,lost=0} end
  for k=0,31 do r.items[k+1]={kind=k%7,type=0,plus=0,x=1+k%12,y=4+k//12,amount=65535} end
  for k=1,12 do r.bag[k]={kind=(k-1)%4,type=4,plus=50,x=0,y=0,amount=0} end
  game.messages={};S.haveRun=true;S.savedAvailable=true;S.screen='playing';return
 end
 if key=='layout-export-core' then paper.save('test-core',game:encode());return end
 if key=='layout-probe' then paper.save('test-ui',table.concat({S.screen,tostring(S.large),tostring(S.haveRun),tostring(S.savedAvailable),S.runs,S.wins,S.deepest,S.selected},'|'));return end
 if key=='layout-error' then S.saveOk=false;S.viewSaved=false;return end
 if key=='layout-won' then game.run.won=1;game.run.dead=0;S.screen='end';return end
 if key=='layout-dead' then game.run.won=0;game.run.dead=1;game.run.hp=0;S.screen='end';return end
 layout_normal_event(key)
end
)lua";
 return result;
}
int fontId(int code){return code==1?UI_12_FONT_ID:code==3||code==4?UI_HINT_FONT_ID:code==5?STATUS_LARGE_FONT_ID:UI_10_FONT_ID;}
void bindMetrics(Vm& vm,GfxRenderer& renderer){
 vm.setTextWidth([&](const std::string& t,int f){int w=0,h=0;renderer.fonts.at(fontId(f)).getTextDimensions(t.c_str(),&w,&h);return f==4?int(std::lround(w*.5)):w;});
 vm.setLineHeight([&](int f){int h=renderer.fonts.at(fontId(f)).getData()->advanceY;return f==4?int(std::lround(h*.5)):h;});
 vm.setTextHeight([&](int f){int h=renderer.fonts.at(fontId(f)).getData()->ascender;return f==4?int(std::lround(h*.5)):h;});
}
void checkFrame(const Vm& vm,GfxRenderer& renderer){
 ASSERT_LE(vm.frame().size(),1024u);
 for(const auto& command:vm.frame()){
  SCOPED_TRACE(command.text);
  using K=Command::Kind;
  if(command.kind==K::Text){
   const auto& font=renderer.fonts.at(fontId(command.font));int width=0,height=0;font.getTextDimensions(command.text.c_str(),&width,&height);
   const float scale=command.font==4?0.5f:1.0f;
   EXPECT_GE(command.x,0);EXPECT_GE(command.y,0);EXPECT_LE(command.x+int(std::ceil(width*scale)),480);
   EXPECT_LE(command.y+int(std::ceil(font.getData()->advanceY*scale)),760);
   auto at=reinterpret_cast<const unsigned char*>(command.text.c_str());
   while(*at){const auto code=utf8NextCodepoint(&at);EXPECT_NE(font.getGlyph(code),nullptr)<<"missing glyph "<<code;}
  }else if(command.kind==K::Rect){
   EXPECT_GE(command.x,0);EXPECT_GE(command.y,0);EXPECT_LE(command.x+command.w,480);EXPECT_LE(command.y+command.h,760);
  }else if(command.kind==K::Line){
   EXPECT_GE(std::min(command.x,command.x2),0);EXPECT_GE(std::min(command.y,command.y2),0);EXPECT_LE(std::max(command.x,command.x2),480);EXPECT_LE(std::max(command.y,command.y2),760);
  }else if(command.kind==K::Circle){
   EXPECT_GE(command.x-command.r,0);EXPECT_GE(command.y-command.r,0);EXPECT_LE(command.x+command.r,480);EXPECT_LE(command.y+command.r,760);
  }else if(command.kind==K::Bitmap){
   EXPECT_GE(command.x,0);EXPECT_GE(command.y,0);EXPECT_LE(command.x+command.w,480);EXPECT_LE(command.y+command.w,760);
   EXPECT_EQ(command.text.size(),64u);for(const char c:command.text)EXPECT_TRUE((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F'));
  }else if(command.kind==K::Header){
   const auto& font=renderer.fonts.at(UI_12_FONT_ID);int width=0,height=0;font.getTextDimensions(command.text.c_str(),&width,&height);EXPECT_LE(width,448);
  }else if(command.kind==K::Hints){
   const auto& font=renderer.fonts.at(COMPACT_BUTTON_FONT_ID);for(const auto& text:command.hints){int width=0,height=0;font.getTextDimensions(text.c_str(),&width,&height);EXPECT_LE(width,108)<<text;}
  }
 }
}
struct App {
 Vm vm;std::map<std::string,std::string> disk;std::string error;bool fail=false;uint32_t date=20261203,seed=12345;
 App(){vm.setStorage([&](const std::string& key){return disk[key];},[&](const std::string& key,const std::string& value){if(fail)return false;disk[key]=value;return true;});vm.setDate([&]{return date;});vm.setSeed([&]{return seed;});}
 void load(){ASSERT_TRUE(vm.load(layoutSource(),error))<<error;ASSERT_TRUE(vm.init("",false,error))<<error;}
 void event(const std::string& key){ASSERT_TRUE(vm.event(key,error))<<key<<": "<<error;}
 std::string core(){event("layout-export-core");return disk["test-core"];}
 std::string state(){event("layout-probe");return disk["test-ui"];}
 void render(GfxRenderer& renderer){bindMetrics(vm,renderer);ASSERT_TRUE(vm.render(480,800,error))<<error;checkFrame(vm,renderer);}
};
}
TEST(DelveLayout, AllScreensBothScalesAndStressSpritesFitEveryInterfaceFontSizeAndWeight){
 App app;app.load();GfxRenderer renderer;
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  registerUiFonts(renderer);applyUiTextSize(renderer,size,bold);
  for(int large=0;large<2;++large){SCOPED_TRACE("size="+std::to_string(size)+" bold="+std::to_string(bold)+" large="+std::to_string(large));
   app.event("layout-scale-"+std::to_string(large));
   for(unsigned seed:{1u,2u,42u,119u,880429u,20261203u}){app.event("layout-start-"+std::to_string(seed));app.render(renderer);}
   app.event("layout-stress");app.render(renderer);
   for(int event=0;event<=40;++event){app.event("layout-message-"+std::to_string(event));app.render(renderer);}
   for(const auto* screen:{"title","pause","bag","bag_action","settings","confirm","inspect","end"}){
    app.event(std::string("layout-screen-")+screen);
    for(int selected=1;selected<=12;++selected){app.event("layout-selected-"+std::to_string(selected));app.render(renderer);}
   }
   for(int page=1;page<=4;++page){app.event("layout-help-"+std::to_string(page));app.render(renderer);}
   app.event("layout-won");app.render(renderer);app.event("layout-dead");app.render(renderer);
   app.event("layout-start-1");app.event("layout-error");app.render(renderer);app.event("layout-screen-settings");app.render(renderer);
  }
 }
}

namespace {
std::string focusedText(const Vm& vm){
 for(const auto& rect:vm.frame())if(rect.kind==Command::Kind::Rect&&rect.filled&&!rect.white)
  for(const auto& text:vm.frame())if(text.kind==Command::Kind::Text&&text.white&&text.y>=rect.y&&text.y<rect.y+rect.h)return text.text;
 return {};
}
void append32(std::string& value,uint32_t n){for(int i=0;i<4;++i)value.push_back(static_cast<char>(n>>(i*8)));}
uint32_t read32(const std::string& value,size_t at){uint32_t n=0;for(int i=0;i<4;++i)n|=uint32_t(uint8_t(value.at(at+i)))<<(i*8);return n;}
std::string envelope(const std::string& core,uint32_t sequence,uint32_t runs=7,uint32_t wins=2,uint32_t deepest=10){
 std::string value("DSV\1",4);for(auto n:{sequence,runs,wins,deepest})append32(value,n);value+=core;
 uint32_t h=2166136261u;for(unsigned char c:value)h=(h^c)*16777619u;append32(value,h);return value;
}
void initialize(App& app,const std::string& saved,bool resume){ASSERT_TRUE(app.vm.load(layoutSource(),app.error))<<app.error;ASSERT_TRUE(app.vm.init(saved,resume,app.error))<<app.error;}
}
TEST(DelveInterface, DirectBagPauseOrderAndScaleChangesPreserveTheRun){
 App app;app.load();app.event("confirm");ASSERT_EQ(app.state().find("playing|"),0u);const auto core=app.core();
 ASSERT_TRUE(app.vm.render(480,800,app.error))<<app.error;
 auto hints=std::find_if(app.vm.frame().begin(),app.vm.frame().end(),[](const auto& c){return c.kind==Command::Kind::Hints;});
 ASSERT_NE(hints,app.vm.frame().end());EXPECT_EQ(hints->hints[0],"Меню");EXPECT_EQ(hints->hints[1],"Рюкзак");
 app.event("confirm");EXPECT_EQ(app.state().find("bag|"),0u);app.event("back");EXPECT_EQ(app.state().find("playing|"),0u);
 app.event("back");ASSERT_EQ(app.state().find("pause|"),0u);
 const std::vector<std::string> expected={"Главное меню игры","Продолжить","Рюкзак","Спуститься","Осмотреть врагов","Ждать один ход","Отдохнуть","Настройки игры","Как играть"};
 for(size_t i=0;i<expected.size();++i){app.event("layout-selected-"+std::to_string(i+1));ASSERT_TRUE(app.vm.render(480,800,app.error))<<app.error;EXPECT_EQ(focusedText(app.vm),expected[i]);}
 app.event("layout-screen-pause");app.event("down");app.event("down");app.event("confirm");EXPECT_EQ(app.state().find("bag|"),0u);
 app.event("back");app.event("back");for(int i=0;i<7;++i)app.event("down");app.event("confirm");ASSERT_EQ(app.state().find("settings|"),0u);
 app.event("confirm");EXPECT_EQ(app.disk["delve-view"],"1");EXPECT_EQ(app.core(),core);app.event("back");EXPECT_EQ(app.state().find("pause|true|"),0u);
 std::string saved;ASSERT_TRUE(app.vm.serialize(saved,app.error));App restored;restored.disk=app.disk;initialize(restored,saved,true);
 EXPECT_EQ(restored.state().find("pause|true|"),0u);EXPECT_EQ(restored.core(),core);
 app.fail=true;app.event("long_back");EXPECT_FALSE(app.vm.exitRequested());
}
TEST(DelveInterface, DailyRequiresRealDateAndUsesTheSameDaySeed){
 App app;app.date=0;app.load();app.event("down");app.event("confirm");EXPECT_EQ(app.state().find("help|"),0u);
 app.event("back");app.date=20261203;app.event("down");app.event("confirm");ASSERT_EQ(app.state().find("playing|"),0u);
 const auto core=app.core();ASSERT_GT(core.size(),28u);EXPECT_EQ(read32(core,24),20261203u);EXPECT_EQ(read32(core,4),20261204u);
 App second;second.date=20261203;second.load();second.event("down");second.event("confirm");EXPECT_EQ(second.core(),core);
}
TEST(DelveInterface, AlternatingNativeSlotsSelectFinishedNewestAcrossSequenceWrapAndRejectCorruption){
 App fixture;fixture.load();fixture.event("layout-start-111");const auto active=fixture.core();fixture.event("layout-start-222");fixture.event("layout-dead");const auto finished=fixture.core();
 App app;app.disk["delve-a"]=envelope(active,0xffffffffu);app.disk["delve-b"]=envelope(finished,0u,8);initialize(app,"",true);
 EXPECT_EQ(app.core(),finished);EXPECT_EQ(app.state().find("title|false|true|false|8|2|10|"),0u);
 App fallback;fallback.disk["delve-a"]=envelope(active,10);fallback.disk["delve-b"]=envelope(finished,11);fallback.disk["delve-b"].back()^=1;initialize(fallback,"",true);
 EXPECT_EQ(fallback.core(),active);EXPECT_EQ(fallback.state().find("playing|"),0u);
}
TEST(DelveInterface, SixMaximumLegacySlotsLoadWithinTheInstructionBudget){
 App fixture;fixture.load();fixture.event("layout-max-save");const auto payload=fixture.core();
 ASSERT_GT(payload.size(),2000u);
 App app;unsigned sequence=1;for(const auto* key:{"delve-a","delve-b"})for(const auto* suffix:{"","-backup","-temporary"})app.disk[std::string(key)+suffix]=envelope(payload,sequence++);
 initialize(app,"",true);EXPECT_EQ(app.core(),payload);EXPECT_EQ(app.state().find("playing|"),0u);
}

TEST(DelveInterface, CooperativeRestMatchesNativeTurnsAndCanBeInterruptedOrSavedMidway){
 const auto beginRest=[](App& app){app.event("back");for(int i=0;i<6;++i)app.event("down");app.event("confirm");};
 App app;app.load();app.event("layout-rest");const auto baseline=app.core();
 delve::Game native;ASSERT_TRUE(native.decode(std::vector<uint8_t>(baseline.begin(),baseline.end())));native.rest();
 beginRest(app);ASSERT_TRUE(app.vm.wantsTick());int ticks=0;
 while(app.vm.wantsTick()&&ticks<50){app.event("tick");++ticks;}
 ASSERT_FALSE(app.vm.wantsTick());EXPECT_EQ(ticks,40);const auto nativeBytes=native.encode();EXPECT_EQ(app.core(),std::string(nativeBytes.begin(),nativeBytes.end()));
 App interrupted;interrupted.load();interrupted.event("layout-rest");beginRest(interrupted);interrupted.event("tick");interrupted.event("tick");ASSERT_TRUE(interrupted.vm.wantsTick());
 std::string saved;ASSERT_TRUE(interrupted.vm.serialize(saved,interrupted.error));App wake;wake.disk=interrupted.disk;initialize(wake,saved,true);
 EXPECT_FALSE(wake.vm.wantsTick());EXPECT_EQ(wake.core(),interrupted.core());EXPECT_EQ(wake.state().find("playing|"),0u);
 interrupted.event("back");EXPECT_FALSE(interrupted.vm.wantsTick());EXPECT_EQ(interrupted.state().find("pause|"),0u);
 delve::Game partial;ASSERT_TRUE(partial.decode(std::vector<uint8_t>(baseline.begin(),baseline.end())));partial.wait();partial.wait();const auto partialBytes=partial.encode();EXPECT_EQ(interrupted.core(),std::string(partialBytes.begin(),partialBytes.end()));
}
TEST(DelveLayout, SpritesRetainEveryNativePixelAndLargeWallsKeepWhiteBrickFaces){
 const auto hex=[](const uint16_t* rows){std::ostringstream out;out<<std::hex<<std::setfill('0');for(int i=0;i<16;++i)out<<std::setw(4)<<rows[i];return out.str();};
 const uint16_t* expected[]={delve_art::hero,delve_art::rat,delve_art::bat,delve_art::snake,delve_art::goblin,delve_art::skeleton,delve_art::orc,delve_art::troll,delve_art::wraith,delve_art::dragon,
  delve_art::potion,delve_art::scroll,delve_art::sword,delve_art::armour,delve_art::torch,delve_art::gold,delve_art::amulet,delve_art::door,delve_art::open_door,delve_art::stairs};
 App app;app.load();app.event("layout-stress");
 for(int large=0;large<2;++large){app.event("layout-scale-"+std::to_string(large));ASSERT_TRUE(app.vm.render(480,800,app.error))<<app.error;
  std::set<std::string> sprites;unsigned wallStrokes=0;
  for(const auto& c:app.vm.frame()){
   if(c.kind==Command::Kind::Bitmap){sprites.insert(c.text);EXPECT_EQ(c.w,large?44:36);}
   if(c.kind==Command::Kind::Line&&c.width==(large?2:1))++wallStrokes;
   if(c.kind==Command::Kind::Rect&&c.filled){EXPECT_FALSE(c.w==(large?48:40)&&c.h==c.w)<<"Solid wall faces would change Delve's brick style";}
  }
  for(auto rows:expected)EXPECT_TRUE(sprites.count(hex(rows)))<<hex(rows);
  EXPECT_GT(wallStrokes,10u);
  auto hints=std::find_if(app.vm.frame().begin(),app.vm.frame().end(),[](const auto& c){return c.kind==Command::Kind::Hints;});ASSERT_NE(hints,app.vm.frame().end());EXPECT_EQ(hints->hints[0],"Меню");EXPECT_EQ(hints->hints[1],"Рюкзак");
  unsigned healthBars=0;for(const auto& c:app.vm.frame())if(c.kind==Command::Kind::Rect&&!c.filled&&c.w>=20&&c.h==(large?10:8)&&c.y<130)++healthBars;EXPECT_EQ(healthBars,1u);
 }
}

TEST(DelveLayout, EveryMenuUsesCaseFilesCardsAndReadableLabelsOnAllPages){
 App app;app.load();GfxRenderer renderer;app.event("layout-stress");
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  registerUiFonts(renderer);applyUiTextSize(renderer,size,bold);
  const auto& font=renderer.fonts.at(UI_10_FONT_ID);const int pitch=std::max(42,int(font.getData()->advanceY)+18);
  for(const auto* screen:{"title","pause","bag","bag_action","settings","confirm","inspect","end"})for(int item=1;item<=12;++item){
   SCOPED_TRACE(std::string(screen)+":"+std::to_string(item));app.event(std::string("layout-screen-")+screen);app.event("layout-selected-"+std::to_string(item));app.render(renderer);int cards=0,selected=0;
   for(const auto& card:app.vm.frame())if(card.kind==Command::Kind::Rect&&card.x==16&&card.w==448){
    ++cards;selected+=card.filled;EXPECT_EQ(card.width,2);EXPECT_EQ(card.h,pitch-5);EXPECT_GE(card.y,110);EXPECT_LE(card.y+card.h,744);
    auto label=std::find_if(app.vm.frame().begin(),app.vm.frame().end(),[&](const auto& c){return c.kind==Command::Kind::Text&&c.font==2&&c.x==28&&c.y==card.y+7;});
    ASSERT_NE(label,app.vm.frame().end());EXPECT_EQ(label->white,card.filled);int w=0,h=0;font.getTextDimensions(label->text.c_str(),&w,&h);EXPECT_LE(label->x+w,card.x+card.w-12);EXPECT_LE(label->y+font.getData()->advanceY,card.y+card.h);
   }
   EXPECT_GT(cards,0);EXPECT_EQ(selected,1);
  }
 }
}
