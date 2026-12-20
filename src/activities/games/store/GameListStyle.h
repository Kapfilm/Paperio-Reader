#pragma once
#include "GameSections.h"
#include "UiFonts.h"
#include "fontIds.h"
#include "images/GameMenuIconLookup.h"

namespace game_store {
inline int headingHeight(GfxRenderer& r) {
  return std::max(34, r.getLineHeight(UI_10_FONT_ID)+3);
}
inline int minimumRow(GfxRenderer& r) {
  return std::max(GAME_ICON_SIZE+14,2*r.getLineHeight(UI_10_FONT_ID)+r.getLineHeight(UI_HINT_FONT_ID)+18);
}
inline void drawHeading(GfxRenderer& r, Section section, int side, int y) {
  const int width=r.getScreenWidth();
  const char* label=sectionName(section);
  const auto bold=EpdFontFamily::BOLD;
  int font=UI_10_FONT_ID;
  if(r.getTextWidth(font,label,bold)>width-2*side-48) font=UI_HINT_FONT_ID;
  const int x=(width-r.getTextWidth(font,label,bold))/2;
  const int mid=y+headingHeight(r)/2;
  r.drawText(font,x,mid-r.getLineHeight(font)/2,label,true,bold);
  if(x>side+10){
    r.fillRect(side,mid-2,x-side-9,4,true);
    r.fillRect(width-x+9,mid-2,x-side-9,4,true);
  }
}
inline std::string packageInfo(size_t bytes, const std::string& language) {
  return std::to_string((bytes+1023)/1024)+" КБ / "+(language=="ru"?"Русский":"Английский");
}
inline void drawGameText(GfxRenderer& r, int x, int y, int width, int height,
                         const char* title, const std::string& detail, bool focused) {
  const auto lines=r.wrappedText(UI_10_FONT_ID,title,width,2,EpdFontFamily::BOLD);
  const int lineHeight=r.getLineHeight(UI_10_FONT_ID);
  const int block=int(lines.size())*lineHeight+5+r.getLineHeight(UI_HINT_FONT_ID);
  int top=y+std::max(2,(height-6-block)/2);
  for(const auto& line:lines){
    r.drawText(UI_10_FONT_ID,x,top,line.c_str(),!focused,EpdFontFamily::BOLD);
    top+=lineHeight;
  }
  r.drawText(UI_HINT_FONT_ID,x,top+5,r.truncatedText(UI_HINT_FONT_ID,detail.c_str(),width).c_str(),!focused);
}
}
