#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include "activities/games/casefiles/CaseFilesModel.h"
#include "activities/games/casefiles/CaseFilesText.h"
#include <I18n.h>
#include <GfxRenderer.h>
#include "UiFonts.h"
#include "fontIds.h"
#include <Utf8.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {
using Vm=paperio_apps::LuaGameRuntime;
using Command=paperio_apps::DrawCommand;
int fontId(int code){return code==1?UI_12_FONT_ID:code==3||code==4?UI_HINT_FONT_ID:code==5?STATUS_LARGE_FONT_ID:UI_10_FONT_ID;}
std::string source(){
 std::ifstream file(CASEFILES_SOURCE_PATH,std::ios::binary);
 std::string result{std::istreambuf_iterator<char>(file),{}};
 result+=R"lua(
local layout_real_event=event
function event(key)
 local level,index,tab=key:match('^layout%-open:(%d+):(%d+):(%d+)$')
 if level then
  assert(game:open(tonumber(level),tonumber(index)))
  game.table=tonumber(tab);game.cursor=0
  S.screen='playing';S.focus='grid';S.clue=0;S.tabCursor=game.table;S.cluePopup=false;S.popupLine=0;S.victoryPopup=false;S.victoryChoice=0;S.victoryAnnounced=false;S.message='';S.saveFailed=false;return
 end
 local focus=key:match('^layout%-focus:(.+)$')
 if focus then S.focus=focus;S.tabCursor=game.table;return end
 local clue=key:match('^layout%-clue:(%d+)$')
 if clue then S.clue=tonumber(clue);S.focus='clues';return end
 local screen=key:match('^layout%-screen:(.+)$')
 if screen then S.screen=screen;S.selected=0;S.helpLine=0;return end
 local selected=key:match('^layout%-selected:(%d+)$')
 if selected then S.selected=tonumber(selected);return end
 local popup=key:match('^layout%-popup:(%d+)$')
 if popup then S.screen='playing';S.cluePopup=true;S.popupLine=tonumber(popup);return end
 if key=='layout-fill' then
  for pi=0,game.pairCount-1 do for cell=0,game.puzzle.n*game.puzzle.n-1 do game.marks[pi+1][cell+1]=(cell%4) end end;return
 end
 if key=='layout-solve' then
  S.screen='playing';S.focus='grid';S.cluePopup=false;S.victoryPopup=false;S.victoryAnnounced=false
  for pi=0,game.pairCount-1 do for cell=0,game.puzzle.n*game.puzzle.n-1 do
   game.marks[pi+1][cell+1]=game:belongs(pi,cell//game.puzzle.n,cell%game.puzzle.n) and 2 or 1
  end end
  game:noteSolved();layout_real_event('confirm');return
 end
 if key=='layout-error' then S.saveFailed=true;return end
 if key=='layout-probe' then
  paper.save('test-ui',table.concat({S.screen,S.focus,S.clue,S.tabCursor,tostring(S.cluePopup),S.popupLine,tostring(S.victoryPopup),S.victoryChoice,S.selected,game.level,game.index,game.table,game.cursor,game.pairCount,game.puzzle.n,game.puzzle.k},'|'));return
 end
 if key=='layout-core' then paper.save('test-core',game:encode());return end
 if key=='layout-text' then
  local words={Text.themeTitle(game.puzzle),Text.themeStory(game.puzzle)}
  for g=0,game.puzzle.k-1 do
   words[#words+1]=Text.category(game.puzzle,g)
   for i=0,game.puzzle.n-1 do words[#words+1]=Text.item(game.puzzle,g,i) end
  end
  for _,clue in ipairs(game.puzzle.clues) do words[#words+1]=Text.clueText(game.puzzle,clue) end
  paper.save('test-text',table.concat(words,'\n')..'\n');return
 end
 layout_real_event(key)
end
)lua";
 return result;
}
void bindMetrics(Vm& vm,GfxRenderer& renderer){
 vm.setTextWidth([&](const std::string& text,int font){int width=0,height=0;renderer.fonts.at(fontId(font)).getTextDimensions(text.c_str(),&width,&height);return font==4?int(std::lround(width*0.5)):width;});
 vm.setLineHeight([&](int font){const int height=renderer.fonts.at(fontId(font)).getData()->advanceY;return font==4?int(std::lround(height*0.5)):height;});
 vm.setTextHeight([&](int font){const int height=renderer.fonts.at(fontId(font)).getData()->ascender;return font==4?int(std::lround(height*0.5)):height;});
}
struct App {
 Vm vm;GfxRenderer renderer;std::map<std::string,std::string> disk;std::map<std::string,int> writes;
 std::string error;bool fail=false;
 App(){registerUiFonts(renderer);applyUiTextSize(renderer,UiTextSize::Normal,false);bindMetrics(vm,renderer);
  vm.setStorage([&](const std::string& key){return disk[key];},[&](const std::string& key,const std::string& bytes){++writes[key];if(fail)return false;disk[key]=bytes;return true;});}
 void load(const std::string& saved="",bool resume=false){ASSERT_TRUE(vm.load(source(),error))<<error;ASSERT_TRUE(vm.init(saved,resume,error))<<error;}
 void event(const std::string& key){ASSERT_TRUE(vm.event(key,error))<<key<<": "<<error;}
 std::string state(){event("layout-probe");return disk["test-ui"];}
 std::string core(){event("layout-core");return disk["test-core"];}
 std::string saved(){std::string result;EXPECT_TRUE(vm.serialize(result,error))<<error;return result;}
 void render(){ASSERT_TRUE(vm.render(480,800,error))<<error;}
};
std::vector<std::string> split(const std::string& text){std::vector<std::string> out;std::istringstream stream(text);std::string line;while(std::getline(stream,line,'|'))out.push_back(line);return out;}
std::string textFrame(const Vm& vm){std::string result;for(const auto& c:vm.frame())if(c.kind==Command::Kind::Text||c.kind==Command::Kind::Header)result+=c.text+'\n';return result;}
void checkFrame(const App& app){
 ASSERT_LE(app.vm.frame().size(),1024u);
 for(const auto& command:app.vm.frame()){
  SCOPED_TRACE(command.text);using K=Command::Kind;
  if(command.kind==K::Text){
   const auto& font=app.renderer.fonts.at(fontId(command.font));int width=0,height=0;font.getTextDimensions(command.text.c_str(),&width,&height);
   const float scale=command.font==4?0.5f:1.0f;
   EXPECT_GE(command.x,0);EXPECT_GE(command.y,0);EXPECT_LE(command.x+int(std::ceil(width*scale)),480);
   EXPECT_LE(command.y+int(std::ceil(font.getData()->advanceY*scale)),760);
   auto at=reinterpret_cast<const unsigned char*>(command.text.c_str());
   while(*at){const auto code=utf8NextCodepoint(&at);EXPECT_NE(font.getGlyph(code),nullptr)<<"missing glyph "<<code;}
  }else if(command.kind==K::Rect){EXPECT_GE(command.x,0);EXPECT_GE(command.y,0);EXPECT_LE(command.x+command.w,480);EXPECT_LE(command.y+command.h,760);}
  else if(command.kind==K::Line){EXPECT_GE(std::min(command.x,command.x2),0);EXPECT_GE(std::min(command.y,command.y2),0);EXPECT_LE(std::max(command.x,command.x2),480);EXPECT_LE(std::max(command.y,command.y2),760);}
  else if(command.kind==K::Circle){EXPECT_GE(command.x-command.r,0);EXPECT_GE(command.y-command.r,0);EXPECT_LE(command.x+command.r,480);EXPECT_LE(command.y+command.r,760);}
  else if(command.kind==K::Header){const auto& font=app.renderer.fonts.at(UI_12_FONT_ID);int width=0,height=0;font.getTextDimensions(command.text.c_str(),&width,&height);EXPECT_LE(width,448);}
  else if(command.kind==K::Hints){const auto& font=app.renderer.fonts.at(COMPACT_BUTTON_FONT_ID);for(const auto& text:command.hints){int width=0,height=0;font.getTextDimensions(text.c_str(),&width,&height);EXPECT_LE(width,108)<<text;}}
 }
}
std::string nativeText(casefiles::Model& model){
 const auto& p=model.puzzle;std::string result=std::string(casefiles::themeTitle(p))+"\n"+casefiles::themeStory(p)+"\n";
 for(int group=0;group<p.k;++group){result+=std::string(casefiles::category(p,group))+"\n";for(int i=0;i<p.n;++i)result+=std::string(casefiles::item(p,group,i))+"\n";}
 for(const auto& clue:p.clues)result+=casefiles::clueText(p,clue)+"\n";
 return result;
}
}

TEST(CaseFilesLayout, EveryCaseAndTableFitsEveryInterfaceSizeAndWeight){
 App app;app.load();std::set<int> themes;casefiles::Model native;
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  applyUiTextSize(app.renderer,size,bold);
  for(int level=0;level<3;++level)for(int index=0;index<200;++index){
   SCOPED_TRACE("size="+std::to_string(size)+" bold="+std::to_string(bold)+" case="+std::to_string(level)+":"+std::to_string(index));
   ASSERT_TRUE(native.open(level,index));themes.insert(native.puzzle.theme);
   for(int table=0;table<native.pairCount;++table){app.event("layout-open:"+std::to_string(level)+":"+std::to_string(index)+":"+std::to_string(table));app.render();checkFrame(app);}
   size_t longest=0;for(size_t clue=1;clue<native.puzzle.clues.size();++clue)if(casefiles::clueText(native.puzzle,native.puzzle.clues[clue]).size()>casefiles::clueText(native.puzzle,native.puzzle.clues[longest]).size())longest=clue;
   for(const auto clue:{longest,native.puzzle.clues.size()-1}){app.event("layout-clue:"+std::to_string(clue));app.render();checkFrame(app);}
  }
 }
 EXPECT_EQ(themes.size(),6u);
}
TEST(CaseFilesTextExternal, EveryRussianStoryLabelAndClueMatchesTheNativeTranslation){
 caseRussian=true;App app;app.load();casefiles::Model native;
 for(int level=0;level<3;++level)for(int index=0;index<200;++index){
  ASSERT_TRUE(native.open(level,index));app.event("layout-open:"+std::to_string(level)+":"+std::to_string(index)+":0");app.event("layout-text");
  EXPECT_EQ(app.disk["test-text"],nativeText(native))<<level<<":"<<index;
 }
}
TEST(CaseFilesInterface, LongConfirmCyclesAreasAndTablePreviewChangesImmediatelyWithoutLegacyWrites){
 App app;app.load();app.event("layout-open:2:0:0");const auto initial=app.core();app.writes.clear();
 app.event("long_confirm");auto s=split(app.state());ASSERT_EQ(s.size(),16u);EXPECT_EQ(s[1],"clues");
 app.event("long_confirm");s=split(app.state());EXPECT_EQ(s[1],"tabs");
 const int tables=std::stoi(s[13]);
 for(int table=1;table<tables;++table){app.event("down");s=split(app.state());EXPECT_EQ(std::stoi(s[11]),table);EXPECT_EQ(std::stoi(s[3]),table);app.render();checkFrame(app);}
 EXPECT_EQ(app.writes["casefiles"],0);
 app.event("confirm");s=split(app.state());EXPECT_EQ(s[1],"grid");
 const auto after=app.core();EXPECT_EQ(initial.size(),after.size());
 EXPECT_EQ(app.writes["casefiles"],1);
}
TEST(CaseFilesInterface, AllCluesOpenByLongRightAndPopupScrollsInOrder){
 App app;app.load();app.event("layout-open:2:199:0");app.event("layout-focus:clues");app.event("long_right");
 auto s=split(app.state());EXPECT_EQ(s[4],"true");EXPECT_EQ(s[5],"0");app.render();checkFrame(app);
 const auto first=textFrame(app.vm);EXPECT_NE(first.find("1."),std::string::npos);
 app.event("right");s=split(app.state());EXPECT_GT(std::stoi(s[5]),0);app.render();checkFrame(app);
 app.event("back");s=split(app.state());EXPECT_EQ(s[4],"false");EXPECT_EQ(s[1],"clues");
 app.event("layout-popup:10000");app.render();checkFrame(app);
}
TEST(CaseFilesInterface, VictoryOffersNextCaseOrMenuAndHintMessageFits){
 App app;app.load();app.event("layout-open:0:0:0");app.event("layout-solve");auto s=split(app.state());
 EXPECT_EQ(s[6],"true");app.render();checkFrame(app);const auto victory=textFrame(app.vm);EXPECT_NE(victory.find("Дело №1"),std::string::npos);
 app.event("confirm");s=split(app.state());EXPECT_EQ(s[6],"false");EXPECT_EQ(s[10],"1");
 app.event("layout-solve");app.event("down");app.event("confirm");s=split(app.state());EXPECT_EQ(s[0],"menu");
 app.event("layout-open:0:0:0");app.event("back");for(int i=0;i<5;++i)app.event("down");app.event("confirm");
 app.render();checkFrame(app);EXPECT_NE(textFrame(app.vm).find("Подсказка изменила отметку."),std::string::npos);
}
TEST(CaseFilesInterface, SessionAndLegacyPreserveTheViewCluesAndMarksAndSdFailureBlocksExit){
 App app;app.load();app.event("layout-open:1:37:0");app.event("confirm");app.event("long_confirm");app.event("confirm");
 const auto core=app.core(),saved=app.saved();const auto state=app.state();
 App restored;restored.disk=app.disk;restored.load(saved,true);EXPECT_EQ(restored.core(),core);EXPECT_EQ(restored.state(),state);
 App legacy;legacy.disk["casefiles"]=core;legacy.load("",true);EXPECT_EQ(legacy.core(),core);
 restored.fail=true;restored.event("long_back");EXPECT_FALSE(restored.vm.exitRequested());
}

TEST(CaseFilesInterface, MaximumUndoHistoryAndFullCluePopupFitHeapAndSurviveReload){
 App app;applyUiTextSize(app.renderer,UiTextSize::Enlarged,true);app.load();app.event("layout-open:2:199:0");
 for(int n=0;n<400;++n){SCOPED_TRACE("history="+std::to_string(n)+" heap="+std::to_string(app.vm.heapBytes()));ASSERT_TRUE(app.vm.event("confirm",app.error))<<app.error;}
 const auto core=app.core();EXPECT_GT(core.size(),1400u);const auto saved=app.saved();
 app.event("layout-focus:clues");app.event("long_right");
 for(int page=0;page<12;++page){app.render();checkFrame(app);app.event("right");}
 EXPECT_LT(app.vm.heapBytes(),Vm::HeapLimit);
 App restored;applyUiTextSize(restored.renderer,UiTextSize::Enlarged,true);restored.disk=app.disk;restored.load(saved,true);
 EXPECT_EQ(restored.core(),core);restored.render();checkFrame(restored);
}

TEST(CaseFilesLayout, StoryGoalFrameAndSelectedCardRightWallAreDistinct){
 App app;app.load();
 for(uint8_t size:{UiTextSize::Normal,UiTextSize::Medium,UiTextSize::Enlarged})for(bool bold:{false,true}){
  applyUiTextSize(app.renderer,size,bold);app.event("layout-open:2:199:0");app.event("layout-focus:tabs");
  for(int card=0;card<6;++card){
   app.render();bool storyFrame=false,rightWall=false;int wallY=-1;
   for(const auto& c:app.vm.frame())if(c.kind==Command::Kind::Rect){
    if(c.x==16&&c.w==448&&c.y>100&&c.y<250&&c.h>20)storyFrame=true;
    if(c.x==115&&c.w==5){rightWall=true;wallY=c.y;}
   }
   EXPECT_TRUE(storyFrame);EXPECT_TRUE(rightWall);EXPECT_GT(wallY,200);
   const auto frame=textFrame(app.vm);EXPECT_NE(frame.find("Дело №200"),std::string::npos);EXPECT_NE(frame.find("Улики"),std::string::npos);EXPECT_NE(frame.find("Таблица"),std::string::npos);
   app.event("down");
  }
 }
}
