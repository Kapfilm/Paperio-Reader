#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include <GfxRenderer.h>
#include "UiFonts.h"
#include "fontIds.h"
#include <Utf8.h>
#include <fstream>
#include <algorithm>
#include <set>
#include <iterator>
#include <map>
#include <string>

namespace {
std::string layoutSource(){
  std::ifstream f(YOGA_SOURCE_PATH,std::ios::binary);
  std::string source{std::istreambuf_iterator<char>(f),{}};
  source+=R"lua(
local normal_event=event
function event(key)
  if key=='layout-perfect' or key=='layout-one-away' or key=='layout-no-moves' then
    reset(0);S.screen='playing';for i=1,#S.cells do S.pegs[i]=false end
    if key=='layout-perfect' then S.pegs[initialHole()]=true end
    if key=='layout-one-away' then S.pegs[1]=true end
    if key=='layout-no-moves' then S.pegs[1]=true;S.pegs[#S.cells]=true end
    return
  end
  if key=='layout-save-failed' then S.screen='playing';S.saveFailed=true;return end
  normal_event(key)
end
)lua";
  return source;
}
struct Scene{std::string name;std::vector<paperio_apps::DrawCommand> frame;};
int fontId(int scriptFont){return scriptFont==1?UI_12_FONT_ID:scriptFont==3?UI_HINT_FONT_ID:UI_10_FONT_ID;}

void bindMetrics(paperio_apps::LuaGameRuntime& vm,GfxRenderer& renderer){
 vm.setTextWidth([&](const std::string& text,int font){int w=0,h=0;renderer.fonts.at(fontId(font)).getTextDimensions(text.c_str(),&w,&h);return w;});
 vm.setLineHeight([&](int font){return int(renderer.fonts.at(fontId(font)).getData()->advanceY);});
 vm.setTextHeight([&](int font){return int(renderer.fonts.at(fontId(font)).getData()->ascender);});
}
std::vector<Scene> scenes(GfxRenderer& renderer){
  std::vector<Scene> result;paperio_apps::LuaGameRuntime vm;std::map<std::string,std::string> saved;std::string error;
  bindMetrics(vm,renderer);
  vm.setStorage([&](const std::string& key){return saved[key];},[&](const std::string& key,const std::string& bytes){saved[key]=bytes;return true;});
  EXPECT_TRUE(vm.load(layoutSource(),error))<<error;EXPECT_TRUE(vm.init("",false,error))<<error;
  const auto capture=[&](std::string name){EXPECT_TRUE(vm.render(480,800,error))<<error;result.push_back({std::move(name),vm.frame()});};
  const auto event=[&](const char* key){EXPECT_TRUE(vm.event(key,error))<<error;};
  for(int selected=0;selected<6;++selected){capture("menu-"+std::to_string(selected));event("down");}
  event("confirm");capture("english-playing");
  for(const char* key:{"up","up","confirm"})event(key);
  capture("english-picked");
  event("back");event("back"); // unpick, menu
  event("down");event("down");event("confirm");capture("restart");event("back");
  event("down");event("confirm");capture("triangle-menu"); // menu fourth: switch board
  event("up");event("up");event("up");event("confirm");capture("triangle-playing");
  event("back");for(int i=0;i<4;++i)event("down");event("confirm");
  for(int i=0;i<80;++i){capture("help-"+std::to_string(i));event("down");}
  for(const char* key:{"layout-perfect","layout-one-away","layout-no-moves","layout-save-failed"}){event(key);capture(key);}
  return result;
}
}

TEST(YogaLayout, AllExternalTextAndShapesFitEveryInterfaceFontSizeAndWeight){
  GfxRenderer renderer;
  for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
    registerUiFonts(renderer);applyUiTextSize(renderer,size,bold);const auto frames=scenes(renderer);
    for(const auto& scene:frames){
      SCOPED_TRACE("size="+std::to_string(size)+" bold="+std::to_string(bold)+" scene="+scene.name);
      for(const auto& c:scene.frame){
        using Kind=paperio_apps::DrawCommand::Kind;
        if(c.kind==Kind::Text){
          SCOPED_TRACE(c.text);
          const auto& font=renderer.fonts.at(fontId(c.font));
          int w=0,h=0;font.getTextDimensions(c.text.c_str(),&w,&h);
          EXPECT_GE(c.x,0);EXPECT_GE(c.y,0);
          EXPECT_LE(c.x+w,480)<<"width="<<w;
          EXPECT_LE(c.y+font.getData()->advanceY,760)<<"line="<<int(font.getData()->advanceY);
          auto cursor=reinterpret_cast<const unsigned char*>(c.text.c_str());
          while(*cursor){const auto codepoint=utf8NextCodepoint(&cursor);EXPECT_NE(font.getGlyph(codepoint),nullptr)<<"missing glyph "<<codepoint;}
        } else if(c.kind==Kind::Rect){
          EXPECT_GE(c.x,0);EXPECT_GE(c.y,0);EXPECT_LE(c.x+c.w,480);EXPECT_LE(c.y+c.h,760);
        } else if(c.kind==Kind::Circle){
          EXPECT_GE(c.x-c.r,0);EXPECT_GE(c.y-c.r,0);EXPECT_LE(c.x+c.r,480);EXPECT_LE(c.y+c.r,760);
        } else if(c.kind==Kind::Hints){
          const auto& font=renderer.fonts.at(COMPACT_BUTTON_FONT_ID);
          for(const auto& caption:c.hints){int w=0,h=0;font.getTextDimensions(caption.c_str(),&w,&h);EXPECT_LE(w,108)<<caption;}
        } else if(c.kind==Kind::Header){
          const auto& font=renderer.fonts.at(UI_12_FONT_ID);
          int w=0,h=0;font.getTextDimensions(c.text.c_str(),&w,&h);EXPECT_LE(w,448);
        }
      }
    }
  }
}

TEST(YogaLayout, MenuCardsUseCaseFilesStyleAndKeepEverySelectionVisible){
 GfxRenderer renderer;registerUiFonts(renderer);
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  applyUiTextSize(renderer,size,bold);const auto frames=scenes(renderer);
  const int lineHeight=renderer.fonts.at(UI_10_FONT_ID).getData()->advanceY;
  const int pitch=std::max(42,lineHeight+18);int menus=0;
  for(const auto& scene:frames){
   if(scene.name.find("menu")==std::string::npos)continue;
   SCOPED_TRACE(scene.name+" size="+std::to_string(size)+" bold="+std::to_string(bold));
   int cards=0,selected=0;const paperio_apps::DrawCommand* focused=nullptr;
   for(const auto& c:scene.frame)if(c.kind==paperio_apps::DrawCommand::Kind::Rect&&c.x==16&&c.w==448){
    ++cards;EXPECT_EQ(c.width,2);EXPECT_EQ(c.h,pitch-5);EXPECT_GE(c.y,110);EXPECT_EQ((c.y-110)%pitch,0);EXPECT_LE(c.y+c.h,744);
    if(c.filled){++selected;focused=&c;EXPECT_FALSE(c.white);}
    bool label=false;for(const auto& t:scene.frame)if(t.kind==paperio_apps::DrawCommand::Kind::Text&&t.x==28&&t.y==c.y+7){
     label=true;EXPECT_EQ(t.font,2);EXPECT_EQ(t.white,c.filled);int w=0,h=0;renderer.fonts.at(UI_10_FONT_ID).getTextDimensions(t.text.c_str(),&w,&h);EXPECT_LE(t.x+w,c.x+c.w-12);EXPECT_LE(t.y+lineHeight,c.y+c.h);
    }EXPECT_TRUE(label);
   }
   EXPECT_GT(cards,0);EXPECT_EQ(selected,1);EXPECT_NE(focused,nullptr);++menus;
  }EXPECT_GE(menus,6);
 }
}
