#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include <GfxRenderer.h>
#include "UiFonts.h"
#include "fontIds.h"
#include <Utf8.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
using Vm=paperio_apps::LuaGameRuntime;
using Draw=paperio_apps::DrawCommand;
namespace {
int fontId(int code){return code==1?UI_12_FONT_ID:code==3||code==4?UI_HINT_FONT_ID:code==5?STATUS_LARGE_FONT_ID:UI_10_FONT_ID;}
std::string source(){
 std::ifstream f(LAMPLIGHTER_SOURCE_PATH,std::ios::binary);std::string result{std::istreambuf_iterator<char>(f),{}};
 result+=R"lua(
local layout_event=event
function event(key)
 local level,index=key:match('^layout%-open:(%d+):(%d+)$')
 if level then game:open(tonumber(level),tonumber(index));S.screen='playing';S.cursor=game:source();S.lock=false;S.saveFailed=false;return end
 local screen=key:match('^layout%-screen:(.+)$')
 if screen then S.screen=screen;S.selected=0;S.help=0;return end
 local selected=key:match('^layout%-selected:(%d+)$')
 if selected then S.selected=tonumber(selected);return end
 if key=='layout-lock'then S.lock=not S.lock;return end
 if key=='layout-rotatable'then for i=0,game:cells()-1 do if M.rotateMask(game.tiles[i+1])~=game.tiles[i+1]then S.cursor=i;return end end end
 if key=='layout-error'then S.saveFailed=true;return end
 if key=='layout-solved'then for i=0,game:cells()-1 do game.tiles[i+1]=game:solution(i)end;game:recordWin();return end
 if key=='layout-probe'then paper.save('test-ui',table.concat({S.screen,S.cursor,S.selected,S.help,tostring(S.lock),game.level,game.puzzle},'|'));return end
 if key=='layout-core'then paper.save('test-core',game:encode());return end
 layout_event(key)
end
)lua";return result;
}
struct App{
 Vm vm;GfxRenderer renderer;std::map<std::string,std::string> disk;std::string error;bool fail=false;
 App(){registerUiFonts(renderer);applyUiTextSize(renderer,UiTextSize::Normal,false);
  vm.setTextWidth([&](const std::string& t,int f){int w=0,h=0;renderer.fonts.at(fontId(f)).getTextDimensions(t.c_str(),&w,&h);return f==4?int(std::lround(w*.5)):w;});
  vm.setLineHeight([&](int f){int n=renderer.fonts.at(fontId(f)).getData()->advanceY;return f==4?int(std::lround(n*.5)):n;});
  vm.setTextHeight([&](int f){int n=renderer.fonts.at(fontId(f)).getData()->ascender;return f==4?int(std::lround(n*.5)):n;});
  vm.setStorage([&](const std::string& k){return disk[k];},[&](const std::string& k,const std::string& v){if(fail)return false;disk[k]=v;return true;});
 }
 void load(const std::string& saved="",bool resume=false){ASSERT_TRUE(vm.load(source(),error))<<error;ASSERT_TRUE(vm.init(saved,resume,error))<<error;}
 void event(const std::string& k){ASSERT_TRUE(vm.event(k,error))<<k<<": "<<error;}
 void render(){ASSERT_TRUE(vm.render(480,800,error))<<error;}
 std::string core(){event("layout-core");return disk["test-core"];}
 std::string state(){event("layout-probe");return disk["test-ui"];}
 std::string saved(){std::string b;EXPECT_TRUE(vm.serialize(b,error))<<error;return b;}
};
void checkFrame(const App& app){
 ASSERT_LE(app.vm.frame().size(),1024u);
 for(const auto& c:app.vm.frame()){
  SCOPED_TRACE(c.text);using K=Draw::Kind;
  if(c.kind==K::Text){
   const auto& font=app.renderer.fonts.at(fontId(c.font));int w=0,h=0;font.getTextDimensions(c.text.c_str(),&w,&h);float scale=c.font==4?.5f:1.f;
   EXPECT_GE(c.x,0);EXPECT_GE(c.y,0);EXPECT_LE(c.x+int(std::ceil(w*scale)),480);EXPECT_LE(c.y+int(std::ceil(font.getData()->advanceY*scale)),744);
   auto cur=reinterpret_cast<const unsigned char*>(c.text.c_str());while(*cur){auto code=utf8NextCodepoint(&cur);EXPECT_NE(font.getGlyph(code),nullptr)<<code;}
  }else if(c.kind==K::Rect){EXPECT_GE(c.x,0);EXPECT_GE(c.y,0);EXPECT_LE(c.x+c.w,480);EXPECT_LE(c.y+c.h,744);}
  else if(c.kind==K::Hints){const auto& font=app.renderer.fonts.at(COMPACT_BUTTON_FONT_ID);for(const auto& t:c.hints){int w=0,h=0;font.getTextDimensions(t.c_str(),&w,&h);EXPECT_LE(w,108)<<t;}}
  else if(c.kind==K::Header){int w=0,h=0;app.renderer.fonts.at(UI_12_FONT_ID).getTextDimensions(c.text.c_str(),&w,&h);EXPECT_LE(w,448);}
 }
}
std::string frameText(const Vm& vm){std::string out;for(const auto& c:vm.frame())if(c.kind==Draw::Kind::Text||c.kind==Draw::Kind::Header)out+=c.text+'\n';return out;}
}
TEST(LamplighterLayout, All600BoardsAndWireWidthsFitAllInterfaceSizesAndWeights){
 App app;app.load();bool litVertical=false,litHorizontal=false,offVertical=false,offHorizontal=false;
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  applyUiTextSize(app.renderer,size,bold);
  for(int level=0;level<3;++level)for(int index=0;index<200;++index){
   SCOPED_TRACE(std::to_string(size)+":"+std::to_string(bold)+":"+std::to_string(level)+":"+std::to_string(index));
   app.event("layout-open:"+std::to_string(level)+":"+std::to_string(index));app.render();checkFrame(app);
   for(const auto& c:app.vm.frame())if(c.kind==Draw::Kind::Rect&&c.filled&&!c.white){
    litVertical|=c.w==6&&c.h>6;litHorizontal|=c.h==6&&c.w>6;offVertical|=c.w==3&&c.h>6;offHorizontal|=c.h==3&&c.w>6;
   }
  }
 }
 EXPECT_TRUE(litVertical);EXPECT_TRUE(litHorizontal);EXPECT_TRUE(offVertical);EXPECT_TRUE(offHorizontal);
}
TEST(LamplighterLayout, MenusHelpLocksSolvedAndSdErrorFitEveryFont){
 App app;app.load();
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  applyUiTextSize(app.renderer,size,bold);
  for(const auto* screen:{"menu","restart","help"}){
   app.event(std::string("layout-screen:")+screen);
   for(int item=0;item<(std::string(screen)=="menu"?10:std::string(screen)=="help"?80:2);++item){app.render();checkFrame(app);app.event("down");}
  }
  app.event("layout-open:2:199");app.event("layout-lock");app.render();checkFrame(app);app.event("layout-error");app.render();checkFrame(app);
  app.event("layout-open:2:199");app.event("layout-solved");app.render();checkFrame(app);EXPECT_NE(frameText(app.vm).find("Все лампы горят"),std::string::npos);
 }
}
TEST(LamplighterInterface, LegacySaveSessionAndFiveHundredUndoEntriesSurviveReload){
 App app;app.load();app.event("layout-open:2:199");app.event("layout-rotatable");
 for(int i=0;i<500;++i){SCOPED_TRACE(i);ASSERT_TRUE(app.vm.event("confirm",app.error))<<app.error;}
 const auto core=app.core();EXPECT_GT(core.size(),1200u);app.event("layout-lock");app.event("right");app.event("back");app.event("down");
 const auto state=app.state(),saved=app.saved();app.render();checkFrame(app);
 App restored;restored.disk=app.disk;restored.load(saved,true);EXPECT_EQ(restored.core(),core);EXPECT_EQ(restored.state(),state);restored.render();checkFrame(restored);
 App legacy;legacy.disk["lamplighter"]=core;legacy.load("",true);EXPECT_EQ(legacy.core(),core);legacy.render();checkFrame(legacy);
 EXPECT_LT(app.vm.heapBytes(),Vm::HeapLimit);
}
TEST(LamplighterInterface, LockHintUndoNavigationAndSdFailurePreserveControls){
 App app;app.load();app.render();EXPECT_TRUE(app.vm.repeatsArrows());app.event("confirm");app.render();EXPECT_FALSE(app.vm.repeatsArrows());EXPECT_EQ(app.vm.requestedHolds(),0);
 app.event("layout-rotatable");const auto original=app.core();app.event("confirm");EXPECT_NE(app.core(),original);
 app.event("back");app.event("layout-selected:2");app.event("confirm");EXPECT_EQ(app.core().substr(0,9),original.substr(0,9));
 app.event("back");app.event("layout-selected:3");app.event("confirm");app.render();checkFrame(app);
 app.event("back");app.event("layout-selected:7");app.event("confirm");EXPECT_NE(app.state().find("|1|"),std::string::npos);
 app.fail=true;app.event("long_back");EXPECT_FALSE(app.vm.exitRequested());app.render();checkFrame(app);
 app.fail=false;app.event("long_back");EXPECT_TRUE(app.vm.exitRequested());
}

TEST(LamplighterLayout, MenuCardsMatchCaseFilesAtEverySizeAndPage){
 App app;app.load();
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  applyUiTextSize(app.renderer,size,bold);const auto& font=app.renderer.fonts.at(UI_10_FONT_ID);const int pitch=std::max(42,int(font.getData()->advanceY)+18);
  for(const auto* screen:{"menu","restart"})for(int item=0;item<(std::string(screen)=="menu"?10:2);++item){
   SCOPED_TRACE(std::string(screen)+":"+std::to_string(item));app.event(std::string("layout-screen:")+screen);app.event("layout-selected:"+std::to_string(item));app.render();checkFrame(app);int cards=0,selected=0;
   for(const auto& card:app.vm.frame())if(card.kind==Draw::Kind::Rect&&card.x==16&&card.w==448){
    ++cards;selected+=card.filled;EXPECT_EQ(card.width,2);EXPECT_EQ(card.h,pitch-5);EXPECT_GE(card.y,110);EXPECT_EQ((card.y-110)%pitch,0);EXPECT_LE(card.y+card.h,744);
    auto label=std::find_if(app.vm.frame().begin(),app.vm.frame().end(),[&](const auto& c){return c.kind==Draw::Kind::Text&&c.font==2&&c.x==28&&c.y==card.y+7;});
    ASSERT_NE(label,app.vm.frame().end());EXPECT_EQ(label->white,card.filled);int w=0,h=0;font.getTextDimensions(label->text.c_str(),&w,&h);EXPECT_LE(label->x+w,card.x+card.w-12);EXPECT_LE(label->y+font.getData()->advanceY,card.y+card.h);
   }
   EXPECT_GT(cards,0);EXPECT_EQ(selected,1);
  }
 }
}
