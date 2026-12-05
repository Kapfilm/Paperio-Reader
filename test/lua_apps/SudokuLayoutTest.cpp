#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include <GfxRenderer.h>
#include "UiFonts.h"
#include "fontIds.h"
#include <Utf8.h>
#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

namespace {
std::string layoutSource(){
  std::ifstream f(SUDOKU_SOURCE_PATH,std::ios::binary);
  std::string source{std::istreambuf_iterator<char>(f),{}};
  source+=R"lua(
local normal_event=event
local function feedbackFixture(kind)
 for r=0,8 do for c=0,8 do local i=r*9+c+1;S.solution[i]=(r*3+r//3+c)%9+1;S.fixed[i]=0;S.user[i]=0;S.notes[i]=0 end end
 S.hasGame=true;S.screen='playing';S.cursor=41;S.palette=false;S.paletteIndex=0;S.notesMode=false;S.saveFailed=false;S.recorded=false;S.elapsed=0;S.mistakes=0
 if kind=='completed'or kind=='completed-active'then
  for i=1,81 do if S.solution[i]==1 then if i%2==0 then S.fixed[i]=1 else S.user[i]=1 end end end
  S.palette=kind=='completed-active'
 elseif kind=='nine-wrong'then for i=1,9 do S.user[i]=1 end
 elseif kind=='1'or kind=='2'or kind=='x'then
  S.fixed[1]=1;S.user[4]=1;S.fixed[2]=2;S.user[5]=2
  S.palette=true;S.paletteIndex=kind=='1'and 0 or kind=='2'and 1 or 9
 elseif kind=='cursor-fixed'then S.fixed[41]=S.solution[41]
 elseif kind=='cursor-user'then S.user[41]=S.solution[41]
 elseif kind=='cursor-notes'then S.notes[41]=1022
 end
end
function event(key)
 local feedback=key:match('^layout%-feedback%-(.+)$');if feedback then feedbackFixture(feedback);return end
 if key=='layout-playing' then newGame(0);return end
 if key=='layout-filled' then for i=1,81 do if S.fixed[i]==0 then S.user[i]=S.solution[i] end end;S.screen='playing';S.elapsed=65535;S.mistakes=255;return end
 if key=='layout-notes' then for i=1,81 do if S.fixed[i]==0 then S.user[i]=0;S.notes[i]=1022 end end;S.notesMode=true;S.screen='playing';return end
 if key=='layout-all-notes' then for i=1,81 do S.fixed[i]=0;S.user[i]=0;S.notes[i]=1022 end;S.notesMode=true;S.screen='playing';return end
 if key=='layout-palette' then S.palette=true;S.paletteIndex=9;return end
 if key=='layout-won' then S.screen='won';return end
 if key=='layout-save-failed' then S.screen='playing';S.saveFailed=true;return end
 if key=='layout-help' then S.screen='rules';S.scroll=0;return end
 if key=='layout-stats' then S.screen='stats';stats.best={65535,65535,65535};stats.count={65535,65535,65535};stats.started={65535,65535,65535};return end
 if key=='layout-restart' then S.screen='restart';return end
 if key=='layout-new' then S.screen='new';return end
 normal_event(key)
end
)lua";
  return source;
}
struct Scene{std::string name;std::vector<paperio_apps::DrawCommand> frame;};
int fontId(int scriptFont){return scriptFont==1?UI_12_FONT_ID:(scriptFont==3||scriptFont==4)?UI_HINT_FONT_ID:scriptFont==5?STATUS_LARGE_FONT_ID:UI_10_FONT_ID;}
void bindMetrics(paperio_apps::LuaGameRuntime& vm,GfxRenderer& renderer){
 vm.setTextWidth([&](const std::string& text,int font){int w=0,h=0;renderer.fonts.at(fontId(font)).getTextDimensions(text.c_str(),&w,&h);return font==4?int(std::lround(w*.5)):w;});
 vm.setLineHeight([&](int font){int h=renderer.fonts.at(fontId(font)).getData()->advanceY;return font==4?int(std::lround(h*.5)):h;});
 vm.setTextHeight([&](int font){int h=renderer.fonts.at(fontId(font)).getData()->ascender;return font==4?int(std::lround(h*.5)):h;});
}
std::vector<Scene> scenes(GfxRenderer& renderer){
  std::vector<Scene> result;paperio_apps::LuaGameRuntime vm;std::map<std::string,std::string> saved;std::string error;
  bindMetrics(vm,renderer);
  vm.setStorage([&](const std::string& key){return saved[key];},[&](const std::string& key,const std::string& bytes){saved[key]=bytes;return true;});
  EXPECT_TRUE(vm.load(layoutSource(),error))<<error;EXPECT_TRUE(vm.init("",false,error))<<error;
  const auto capture=[&](std::string name){EXPECT_TRUE(vm.render(480,800,error))<<error;result.push_back({std::move(name),vm.frame()});};
  const auto event=[&](const char* key){EXPECT_TRUE(vm.event(key,error))<<error;};
  for(int selected=0;selected<7;++selected){capture("empty-menu-"+std::to_string(selected));event("down");}
  event("layout-playing");capture("generating");
  for(int tick=0;tick<20000&&vm.wantsTick();++tick)event("tick");
  EXPECT_FALSE(vm.wantsTick());
  capture("playing");event("layout-filled");capture("filled");event("layout-notes");capture("notes");event("layout-all-notes");capture("all-notes");event("layout-palette");capture("palette");
  event("back");event("back");for(int selected=0;selected<8;++selected){capture("game-menu-"+std::to_string(selected));event("down");}
  event("layout-restart");capture("restart");event("layout-new");capture("new");
  event("layout-help");for(int i=0;i<80;++i){capture("help-"+std::to_string(i));event("down");}
  event("layout-stats");capture("stats");event("layout-won");capture("won");
  event("layout-save-failed");capture("save-failed");
  for(const auto* feedback:{"completed","completed-active","nine-wrong","1","2","x","cursor-fixed","cursor-user","cursor-notes"}){
    const auto key=std::string("layout-feedback-")+feedback;event(key.c_str());capture(key);
  }
  return result;
}
}

TEST(SudokuLayout, AllExternalTextAndShapesFitEveryInterfaceFontSizeAndWeight){
  GfxRenderer renderer;registerUiFonts(renderer);
  for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
    applyUiTextSize(renderer,size,bold);const auto frames=scenes(renderer);
    for(const auto& scene:frames){
      EXPECT_LE(scene.frame.size(),1024u);
      SCOPED_TRACE("size="+std::to_string(size)+" bold="+std::to_string(bold)+" scene="+scene.name);
      for(const auto& c:scene.frame){
        using Kind=paperio_apps::DrawCommand::Kind;
        if(c.kind==Kind::Text){
          SCOPED_TRACE(c.text);
          const auto& font=renderer.fonts.at(fontId(c.font));
          int w=0,h=0;font.getTextDimensions(c.text.c_str(),&w,&h);
          if(c.font==4){w=(w+1)/2;h=(h+1)/2;}
          EXPECT_GE(c.x,0);EXPECT_GE(c.y,0);
          EXPECT_LE(c.x+w,480)<<"width="<<w;
          EXPECT_LE(c.y+(c.font==4?(font.getData()->advanceY+1)/2:font.getData()->advanceY),760)<<"line="<<int(font.getData()->advanceY);
          auto cursor=reinterpret_cast<const unsigned char*>(c.text.c_str());
          while(*cursor){const auto codepoint=utf8NextCodepoint(&cursor);EXPECT_NE(font.getGlyph(codepoint),nullptr)<<"missing glyph "<<codepoint;}
        } else if(c.kind==Kind::Rect){
          EXPECT_GE(c.x,0);EXPECT_GE(c.y,0);EXPECT_LE(c.x+c.w,480);EXPECT_LE(c.y+c.h,760);
        } else if(c.kind==Kind::Bitmap){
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


TEST(SudokuLayout, FourMajorVerticalAndHorizontalDividersHaveEqualSolidThickness){
 GfxRenderer renderer;registerUiFonts(renderer);applyUiTextSize(renderer,UiTextSize::Normal,false);
 const auto frames=scenes(renderer);
 auto playing=std::find_if(frames.begin(),frames.end(),[](const Scene& scene){return scene.name=="playing";});ASSERT_NE(playing,frames.end());
 std::set<int> vertical,horizontal;
 for(const auto& c:playing->frame)if(c.kind==paperio_apps::DrawCommand::Kind::Rect&&c.filled&&!c.white){
  if(c.w==3&&c.h>=432)vertical.insert(c.x);
  if(c.h==3&&c.w>=432)horizontal.insert(c.y);
 }
 ASSERT_EQ(vertical.size(),4u);ASSERT_EQ(horizontal.size(),4u);
 int index=0;for(int x:vertical)EXPECT_EQ(x,23+144*index++);
 index=0;for(int y:horizontal)EXPECT_EQ(y,144+144*index++);
}

TEST(SudokuLayout, NineReadableNotesInEveryCellFitGridAndDrawingBudget){
 GfxRenderer renderer;registerUiFonts(renderer);
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  applyUiTextSize(renderer,size,bold);const auto frames=scenes(renderer);
  auto notes=std::find_if(frames.begin(),frames.end(),[](const Scene& scene){return scene.name=="all-notes";});ASSERT_NE(notes,frames.end());
  ASSERT_LE(notes->frame.size(),1024u);int bitmaps=0;std::set<std::string> digits;
  for(const auto& c:notes->frame)if(c.kind==paperio_apps::DrawCommand::Kind::Bitmap){
   ASSERT_EQ(c.w,16);ASSERT_EQ(c.h,16);ASSERT_EQ(c.text.size(),64u);
   int minX=16,maxX=-1,minY=16,maxY=-1;
   for(int row=0;row<16;++row){const auto bits=std::stoul(c.text.substr(row*4,4),nullptr,16);for(int col=0;col<16;++col)if(bits&(1u<<(15-col))){minX=std::min(minX,col);maxX=std::max(maxX,col);minY=std::min(minY,row);maxY=std::max(maxY,row);}}
   if(maxY-minY+1!=14 || maxX-minX+1>10)continue; // Dither tiles are not note digits.
   ++bitmaps;digits.insert(c.text);
   EXPECT_GE(maxX-minX+1,6);EXPECT_LE(maxX-minX+1,10);EXPECT_EQ(maxY-minY+1,14);
   const int cellX=24+((c.x-24)/48)*48,cellY=145+((c.y-145)/48)*48;
   EXPECT_GE(c.x+minX,cellX+3);EXPECT_LE(c.x+maxX,cellX+44);
   EXPECT_GE(c.y+minY,cellY+2);EXPECT_LE(c.y+maxY,cellY+45);
   EXPECT_EQ((c.y-cellY-2)%15,0); // A blank pixel separates adjacent 14px note rows.
  }
  EXPECT_EQ(bitmaps,81*9);EXPECT_EQ(digits.size(),9u);
 }
}

TEST(SudokuLayout, MenuCardsUseCaseFilesSpacingAndTwoPixelOutlines){
 GfxRenderer renderer;registerUiFonts(renderer);
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  applyUiTextSize(renderer,size,bold);const auto frames=scenes(renderer);
  for(const auto& scene:frames)if(scene.name.find("menu-")!=std::string::npos){
   int cards=0;const int pitch=std::max(42,int(renderer.fonts.at(UI_10_FONT_ID).getData()->advanceY)+18);
   for(const auto& c:scene.frame)if(c.kind==paperio_apps::DrawCommand::Kind::Rect&&c.x==16&&c.w==448){
    ++cards;EXPECT_EQ(c.width,2);EXPECT_EQ(c.h,pitch-5);EXPECT_GE(c.y,110);EXPECT_EQ((c.y-110)%pitch,0);EXPECT_LE(c.y+c.h,744);
   }
   EXPECT_GT(cards,0)<<scene.name;
  }
 }
}

TEST(SudokuLayout, RulesUseReadableNormalFontAndEveryWordCanBeReachedByScrolling){
 std::ifstream sourceFile(SUDOKU_SOURCE_PATH,std::ios::binary);std::string source{std::istreambuf_iterator<char>(sourceFile),{}};
 const auto start=source.find("local rules='");ASSERT_NE(start,std::string::npos);const auto begin=start+13;const auto end=source.find("'",begin);ASSERT_NE(end,std::string::npos);
 const auto rules=source.substr(begin,end-begin);ASSERT_NE(rules.find("Заполните"),std::string::npos);
 std::set<std::string> expected;std::istringstream words(rules);std::string word;while(words>>word)expected.insert(word);
 GfxRenderer renderer;registerUiFonts(renderer);bool scrolled=false;
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  applyUiTextSize(renderer,size,bold);const auto frames=scenes(renderer);std::set<std::string> visible,firstLines;int pages=0;
  for(const auto& scene:frames){
   if(scene.name.rfind("help-",0)!=0)continue;
   bool first=true;for(const auto& c:scene.frame)if(c.kind==paperio_apps::DrawCommand::Kind::Text){
    SCOPED_TRACE(scene.name+" size="+std::to_string(size)+" "+c.text);
    EXPECT_EQ(c.font,2);EXPECT_EQ(c.x,20);EXPECT_GE(c.y,110);
    const auto& font=renderer.fonts.at(UI_10_FONT_ID);int w=0,h=0;font.getTextDimensions(c.text.c_str(),&w,&h);
    EXPECT_LE(c.x+w,460);EXPECT_LE(c.y+font.getData()->advanceY,744);
    if(first){firstLines.insert(c.text);first=false;}
    std::istringstream line(c.text);while(line>>word)visible.insert(word);
   }
   ++pages;
  }
  EXPECT_GT(pages,1);scrolled|=firstLines.size()>1;
  EXPECT_EQ(visible,expected)<<"all rule words must remain available through scrolling";
  EXPECT_TRUE(visible.count("Заполните"));EXPECT_TRUE(visible.count("останавливается."));
 }
 EXPECT_TRUE(scrolled)<<"larger fonts must exercise scrolling through the complete rules";
}


namespace {
using Pixel=std::pair<int,int>;
std::set<Pixel> grayPixels(const Scene& scene){
 std::set<Pixel> result;
 for(const auto& c:scene.frame)if(c.kind==paperio_apps::DrawCommand::Kind::Bitmap&&!c.white){
  std::set<Pixel> ink;bool gray=true;
  for(int row=0;row<16;++row){const auto bits=std::stoul(c.text.substr(row*4,4),nullptr,16);for(int col=0;col<16;++col)if(bits&(1u<<(15-col))){
   const int x=c.x+col,y=c.y+row;ink.emplace(x,y);gray=gray&&x%2==0&&y%2==0;
  }}
  if(gray)result.insert(ink.begin(),ink.end());
 }
 return result;
}
const Scene* named(const std::vector<Scene>& scenes,const std::string& name){
 const auto found=std::find_if(scenes.begin(),scenes.end(),[&](const Scene& scene){return scene.name==name;});
 return found==scenes.end()?nullptr:&*found;
}
std::set<int> sameDigitCells(const Scene& scene){
 std::set<int> cells;
 for(const auto& c:scene.frame)if(c.kind==paperio_apps::DrawCommand::Kind::Rect&&!c.filled&&c.width==2&&c.w==44&&c.h==44&&c.y<577)
  cells.insert((c.y-147)/48*9+(c.x-26)/48+1);
 return cells;
}
}

TEST(SudokuLayout, CompletedPaletteNumbersGrayOnlyForNineCorrectPlacements){
 GfxRenderer renderer;registerUiFonts(renderer);
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  applyUiTextSize(renderer,size,bold);const auto frames=scenes(renderer);
  const auto* completed=named(frames,"layout-feedback-completed");const auto* wrong=named(frames,"layout-feedback-nine-wrong");const auto* selected=named(frames,"layout-feedback-completed-active");
  ASSERT_NE(completed,nullptr);ASSERT_NE(wrong,nullptr);ASSERT_NE(selected,nullptr);
  int shaded=0;for(const auto& point:grayPixels(*completed))if(point.second>=622){++shaded;EXPECT_GE(point.first,23);EXPECT_LE(point.first,104);EXPECT_GE(point.second,623);EXPECT_LE(point.second,662);}
  EXPECT_GT(shaded,0);for(const auto& point:grayPixels(*wrong))EXPECT_LT(point.second,622)<<"nine repeated digits must not count as nine correct placements";
  EXPECT_TRUE(grayPixels(*selected).empty())<<"black selected button takes precedence over completion gray";
  bool black=false,whiteDigit=false;for(const auto& c:selected->frame){
   black|=c.kind==paperio_apps::DrawCommand::Kind::Rect&&c.filled&&!c.white&&c.x==22&&c.y==622&&c.w==84&&c.h==42;
   whiteDigit|=c.kind==paperio_apps::DrawCommand::Kind::Text&&c.white&&c.text=="1"&&c.y>=622;
  }
  EXPECT_TRUE(black);EXPECT_TRUE(whiteDigit);
 }
}

TEST(SudokuLayout, PaletteSelectionHighlightsMatchingGivenAndEnteredDigitsAndEraseClearsIt){
 GfxRenderer renderer;registerUiFonts(renderer);const auto frames=scenes(renderer);
 const auto* one=named(frames,"layout-feedback-1");const auto* two=named(frames,"layout-feedback-2");const auto* erase=named(frames,"layout-feedback-x");
 ASSERT_NE(one,nullptr);ASSERT_NE(two,nullptr);ASSERT_NE(erase,nullptr);
 EXPECT_EQ(sameDigitCells(*one),(std::set<int>{1,4}));EXPECT_EQ(sameDigitCells(*two),(std::set<int>{2,5}));EXPECT_TRUE(sameDigitCells(*erase).empty());
 EXPECT_TRUE(grayPixels(*one).empty())<<"row/column shading is used only in grid focus";
}

TEST(SudokuLayout, GridPeersUseNativeQuarterToneAndCursorContentsStayLegible){
 GfxRenderer renderer;registerUiFonts(renderer);const auto frames=scenes(renderer);
 const auto* normal=named(frames,"layout-feedback-cursor-fixed");ASSERT_NE(normal,nullptr);
 std::set<Pixel> expected;
 for(int r=0;r<9;++r)for(int c=0;c<9;++c)if((r==4||c==4)&&!(r==4&&c==4)){
  for(int y=145+r*48+1;y<145+r*48+47;++y)for(int x=24+c*48+1;x<24+c*48+47;++x)if(x%2==0&&y%2==0)expected.emplace(x,y);
 }
 EXPECT_EQ(grayPixels(*normal),expected)<<"only the sixteen peer cells receive the native 25% gray texture";
 for(const auto* name:{"cursor-fixed","cursor-user","cursor-notes"}){
  const auto* scene=named(frames,std::string("layout-feedback-")+name);ASSERT_NE(scene,nullptr);bool black=false,whiteDigit=false;int whiteNotes=0;
  for(const auto& c:scene->frame){
   black|=c.kind==paperio_apps::DrawCommand::Kind::Rect&&c.filled&&!c.white&&c.x<=240&&c.x+c.w>240&&c.y<=361&&c.y+c.h>361;
   whiteDigit|=c.kind==paperio_apps::DrawCommand::Kind::Text&&c.white&&c.text=="9"&&c.x>=216&&c.x<264&&c.y>=337&&c.y<385;
   if(c.kind==paperio_apps::DrawCommand::Kind::Bitmap&&c.white&&c.x>=216&&c.x<264&&c.y>=337&&c.y<385)++whiteNotes;
  }
  EXPECT_TRUE(black);if(std::string(name)=="cursor-notes")EXPECT_EQ(whiteNotes,9);else EXPECT_TRUE(whiteDigit);
 }
}
