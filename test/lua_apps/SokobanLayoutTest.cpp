#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include <GfxRenderer.h>
#include "UiFonts.h"
#include "fontIds.h"
#include <Utf8.h>
#include <fstream>
#include <iterator>
#include <map>
namespace {
std::string source(){std::ifstream f(SOKOBAN_SOURCE_PATH);return std::string{std::istreambuf_iterator<char>(f),{}}+R"lua(
local normal_event=event
function event(key)
 local level=key:match('^layout%-level%-(%d+)$');if level then setLevel(tonumber(level));return end
 if key=='layout-won' then S.screen='won';S.moves=2147483647;S.pushes=2147483647;return end
 if key=='layout-error' then S.saveFailed=true;return end
 normal_event(key)
end
)lua";}
int fontId(int f){return f==1?UI_12_FONT_ID:f==3?UI_HINT_FONT_ID:UI_10_FONT_ID;}
void checkFrame(GfxRenderer& renderer,const paperio_apps::LuaGameRuntime& vm){
 for(const auto& c:vm.frame()){
  using K=paperio_apps::DrawCommand::Kind;
  if(c.kind==K::Text){const auto& font=renderer.fonts.at(fontId(c.font));int w=0,h=0;font.getTextDimensions(c.text.c_str(),&w,&h);EXPECT_GE(c.x,0);EXPECT_GE(c.y,0);EXPECT_LE(c.x+w,480)<<c.text;EXPECT_LE(c.y+font.getData()->advanceY,760)<<c.text;auto at=reinterpret_cast<const unsigned char*>(c.text.c_str());while(*at){auto code=utf8NextCodepoint(&at);EXPECT_NE(font.getGlyph(code),nullptr)<<code;}}
  else if(c.kind==K::Rect){EXPECT_GE(c.x,0);EXPECT_GE(c.y,0);EXPECT_LE(c.x+c.w,480);EXPECT_LE(c.y+c.h,760);}
  else if(c.kind==K::Line){EXPECT_GE(std::min(c.x,c.x2),0);EXPECT_GE(std::min(c.y,c.y2),0);EXPECT_LE(std::max(c.x,c.x2),480);EXPECT_LE(std::max(c.y,c.y2),760);}
  else if(c.kind==K::Hints){const auto&font=renderer.fonts.at(COMPACT_BUTTON_FONT_ID);for(const auto&s:c.hints){int w=0,h=0;font.getTextDimensions(s.c_str(),&w,&h);EXPECT_LE(w,108)<<s;}}
 }
}
}
TEST(SokobanLayout, All155BoardsAllLevelSelectionPagesAndVictoryFitEveryFontSizeAndWeight){
 paperio_apps::LuaGameRuntime vm;std::string error;vm.setStorage([](const std::string&){return std::string();},[](const std::string&,const std::string&){return true;});ASSERT_TRUE(vm.load(source(),error))<<error;ASSERT_TRUE(vm.init("",false,error));GfxRenderer renderer;
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  registerUiFonts(renderer);applyUiTextSize(renderer,size,bold);
  for(int i=0;i<155;++i){SCOPED_TRACE("size="+std::to_string(size)+" bold="+std::to_string(bold)+" level="+std::to_string(i));ASSERT_TRUE(vm.event("layout-level-"+std::to_string(i),error));ASSERT_TRUE(vm.render(480,800,error))<<error;checkFrame(renderer,vm);ASSERT_TRUE(vm.event("confirm",error));ASSERT_TRUE(vm.render(480,800,error));checkFrame(renderer,vm);}
  ASSERT_TRUE(vm.event("layout-won",error));ASSERT_TRUE(vm.render(480,800,error));checkFrame(renderer,vm);
  ASSERT_TRUE(vm.event("layout-level-154",error));ASSERT_TRUE(vm.event("layout-error",error));ASSERT_TRUE(vm.render(480,800,error));checkFrame(renderer,vm);
 }
}
