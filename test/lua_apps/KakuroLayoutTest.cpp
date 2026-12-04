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

namespace {
std::string layoutSource(){
 std::ifstream f(KAKURO_SOURCE_PATH,std::ios::binary);std::string source{std::istreambuf_iterator<char>(f),{}};
 source+=R"lua(
local real_event=event
function event(key)
 local a,b=key:match('^layout%-build:(%d+):(%d+)$')
 if a then build(tonumber(a),tonumber(b));S.screen='playing';return end
 a,b=key:match('^layout%-screen:([%w_]+):(%d+)$')
 if a then S.screen=a;S.selected=tonumber(b);S.scroll=0;S.hasGame=true;S.palette=false;return end
 if key=='layout-fill' then for i=1,64 do S.user[i]=S.solution[i] end;S.hinted[S.cursor]=1;return end
 if key=='layout-palette' then S.palette=true;return end
 if key=='layout-save-failed' then S.saveFailed=true;return end
 real_event(key)
end
)lua";
 return source;
}
struct Scene{std::string name;std::vector<paperio_apps::DrawCommand> frame;};
int fontId(int scriptFont){return scriptFont==1?UI_12_FONT_ID:scriptFont==3?UI_HINT_FONT_ID:UI_10_FONT_ID;}
void bindMetrics(paperio_apps::LuaGameRuntime& vm,GfxRenderer& renderer){
 vm.setTextWidth([&](const std::string& t,int f){int w=0,h=0;renderer.fonts.at(fontId(f)).getTextDimensions(t.c_str(),&w,&h);return w;});
 vm.setLineHeight([&](int f){return renderer.fonts.at(fontId(f)).getData()->advanceY;});
 vm.setTextHeight([&](int f){return renderer.fonts.at(fontId(f)).getData()->ascender;});
}
std::vector<Scene> scenes(GfxRenderer& renderer){
 std::vector<Scene> result;paperio_apps::LuaGameRuntime vm;std::map<std::string,std::string> saved;std::string error;
 bindMetrics(vm,renderer);
 vm.setStorage([&](const std::string& key){return saved[key];},[&](const std::string& key,const std::string& bytes){saved[key]=bytes;return true;});
 EXPECT_TRUE(vm.load(layoutSource(),error))<<error;EXPECT_TRUE(vm.init("",false,error))<<error;
 const auto capture=[&](std::string name){EXPECT_TRUE(vm.render(480,800,error))<<error;result.push_back({std::move(name),vm.frame()});};
 const auto event=[&](const std::string& key){EXPECT_TRUE(vm.event(key,error))<<key<<": "<<error;};
 capture("initial-menu");
 for(int level=0;level<3;++level)for(int variant=0;variant<200;++variant){
  event("layout-build:"+std::to_string(level)+":"+std::to_string(variant));capture("grid-"+std::to_string(level)+"-"+std::to_string(variant));
 }
 event("layout-fill");capture("filled-grid");event("layout-palette");capture("palette");
 for(const auto* screen:{"menu","game_menu","levels","stats","restart","won"}){
  for(int i=1;i<=(std::string(screen)=="game_menu"?10:std::string(screen)=="levels"?3:std::string(screen)=="menu"?6:1);++i){event(std::string("layout-screen:")+screen+":"+std::to_string(i));capture(std::string(screen)+"-"+std::to_string(i));}
 }
 for(const auto* screen:{"rules","combinations"}){
  event(std::string("layout-screen:")+screen+":1");for(int i=0;i<80;++i){capture(std::string(screen)+"-"+std::to_string(i));event("down");}
 }
 event("layout-screen:playing:1");event("layout-save-failed");capture("save-error");
 return result;
}

}

TEST(KakuroLayout, AllExternalTextAndShapesFitEveryInterfaceFontSizeAndWeight){
  GfxRenderer renderer;
  for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
    registerUiFonts(renderer);applyUiTextSize(renderer,size,bold);
    const auto frames=scenes(renderer);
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

TEST(KakuroLayout, GridNumbersStayInsideTheirOwnCells){
 GfxRenderer renderer;
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  registerUiFonts(renderer);applyUiTextSize(renderer,size,bold);
    const auto frames=scenes(renderer);
  for(const auto& scene:frames)for(const auto& c:scene.frame){
   using Kind=paperio_apps::DrawCommand::Kind;
   if(c.kind!=Kind::Text || c.y<150 || c.y>=500 || c.text.empty() || c.text.find_first_not_of("0123456789")!=std::string::npos)continue;
   const paperio_apps::DrawCommand* cell=nullptr;
   for(const auto& shape:scene.frame)if(shape.kind==Kind::Rect && shape.w==shape.h && shape.w>=30 && shape.w<=64 && shape.y>=150 && shape.y<500 && c.x>=shape.x && c.x<shape.x+shape.w && c.y>=shape.y && c.y<shape.y+shape.h && (!cell || shape.w>cell->w))cell=&shape;
   if(!cell)continue;
   SCOPED_TRACE("size="+std::to_string(size)+" bold="+std::to_string(bold)+" scene="+scene.name+" text="+c.text);
   const auto& font=renderer.fonts.at(fontId(c.font));int w=0,h=0;font.getTextDimensions(c.text.c_str(),&w,&h);
   ASSERT_LE(c.x+w,cell->x+cell->w-1)<<"number crosses the cell's right border";
   int glyphBottom=0;for(char digit:c.text){const auto* glyph=font.getGlyph(digit);if(glyph)glyphBottom=std::max(glyphBottom,font.getData()->ascender-glyph->top+glyph->height);}
   ASSERT_LE(c.y+glyphBottom,cell->y+cell->h-1)<<"number crosses the cell's bottom border";
  }
 }
}

TEST(KakuroLayout, MenuCardsMatchCaseFilesAndLabelsStayInsideEveryPage){
 GfxRenderer renderer;
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  registerUiFonts(renderer);applyUiTextSize(renderer,size,bold);const auto frames=scenes(renderer);
  for(const auto& scene:frames){
   if(scene.name!="initial-menu"&&scene.name.rfind("menu-",0)!=0&&scene.name.rfind("game_menu-",0)!=0&&scene.name.rfind("levels-",0)!=0)continue;
   SCOPED_TRACE(scene.name);int cards=0,selected=0;
   const auto& font=renderer.fonts.at(UI_10_FONT_ID);const int pitch=std::max(42,int(font.getData()->advanceY)+18);
   for(const auto& card:scene.frame)if(card.kind==paperio_apps::DrawCommand::Kind::Rect&&card.x==16&&card.w==448){
    ++cards;selected+=card.filled;EXPECT_EQ(card.width,2);EXPECT_EQ(card.h,pitch-5);EXPECT_EQ((card.y-110)%pitch,0);EXPECT_GE(card.y,110);EXPECT_LE(card.y+card.h,744);
    auto label=std::find_if(scene.frame.begin(),scene.frame.end(),[&](const auto& c){return c.kind==paperio_apps::DrawCommand::Kind::Text&&c.font==2&&c.x==28&&c.y==card.y+7;});
    ASSERT_NE(label,scene.frame.end());EXPECT_EQ(label->white,card.filled);int w=0,h=0;font.getTextDimensions(label->text.c_str(),&w,&h);EXPECT_LE(label->x+w,card.x+card.w-12);EXPECT_LE(label->y+font.getData()->advanceY,card.y+card.h);
   }
   EXPECT_GT(cards,0);EXPECT_EQ(selected,1);
  }
 }
}
