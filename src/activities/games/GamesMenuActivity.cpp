#include "GamesMenuActivity.h"

#include <I18n.h>
#include <algorithm>
#include <cstdio>

#if !FREEINK_DEVICE_X4CLASSIC
#include "activities/games/fifteen/FifteenMenuActivity.h"
#include "activities/games/pegsolitaire/PegSolitaireActivity.h"
#endif
#if !FREEINK_DEVICE_X4CLASSIC
#include "activities/games/delve/DelveGameActivity.h"
#endif
#if !FREEINK_DEVICE_X4CLASSIC
#include "activities/games/lamplighter/LamplighterActivity.h"
#endif
#if !FREEINK_DEVICE_X4CLASSIC
#include "activities/games/casefiles/CaseFilesActivity.h"
#endif
#if !FREEINK_DEVICE_X4CLASSIC
#include "activities/games/hangman/HangmanMenuActivity.h"
#endif
#if !FREEINK_DEVICE_X4CLASSIC
#include "activities/games/kakuro/KakuroMenuActivity.h"
#endif
#if !FREEINK_DEVICE_X4CLASSIC
#include "activities/games/sokoban/SokobanGameActivity.h"
#endif
#if !FREEINK_DEVICE_X4CLASSIC
#include "activities/games/sudoku/SudokuMenuActivity.h"
#endif
#include "components/UITheme.h"
#include "fontIds.h"
#include "UiFonts.h"
#include "images/GameMenuIconLookup.h"
#if FREEINK_DEVICE_X4CLASSIC
#include <HalStorage.h>
#include "images/PlanetfallIcon.h"
#include "activities/games/store/GameStoreActivity.h"
#include "activities/games/store/GameStoreBackend.h"
#include "activities/games/store/GameListStyle.h"
#include "activities/games/apps/LuaGameActivity.h"
#include "activities/games/textadv/TextAdventureActivity.h"
#endif

namespace {
constexpr int kBuiltInGameCount = 9;
#if FREEINK_DEVICE_X4CLASSIC
constexpr int kStoreItem = kBuiltInGameCount;
constexpr int kPlanetfallItem = kStoreItem + 1;
constexpr int kInstalledItemStart = kPlanetfallItem + 1;
constexpr char kPlanetfallPath[] = "/games/textadv/planetfall-ru.pgt";
constexpr char kPlanetfallTitle[] = "Planetfall";
static_assert(sizeof(PlanetfallIcon) == GAME_ICON_SIZE * GAME_ICON_SIZE / 8);
#endif
}

void GamesMenuActivity::onEnter() {
  Activity::onEnter();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  selected = 0;
#if FREEINK_DEVICE_X4CLASSIC
  refreshGames();
#endif
  requestUpdate();
}

int GamesMenuActivity::gameCount() const {
#if FREEINK_DEVICE_X4CLASSIC
  return static_cast<int>(visibleGames.size());
#else
  return kBuiltInGameCount;
#endif
}
int GamesMenuActivity::gameId(const int index) const {
#if FREEINK_DEVICE_X4CLASSIC
  return visibleGames[index];
#else
  return index;
#endif
}

void GamesMenuActivity::loop() {
#if FREEINK_DEVICE_X4CLASSIC
  if (visibleGames.empty()) return;
  if(!launchError.empty()) {
    if(mappedInput.wasReleased(MappedInputManager::Button::Back) || mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      { RenderLock lock;launchError.clear(); }
      requestUpdate();
    }
    return;
  }
#endif
  buttonNavigator.onNext([this] {
    selected = ButtonNavigator::nextIndex(selected, gameCount());
    requestUpdate();
  });
  buttonNavigator.onPrevious([this] {
    selected = ButtonNavigator::previousIndex(selected, gameCount());
    requestUpdate();
  });

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
#if FREEINK_DEVICE_X4CLASSIC
    const int id = gameId(selected);
    if (id == kPlanetfallItem) {
      launchStoreGame(kPlanetfallPath, kPlanetfallTitle, "ru", "zmachine");
      return;
    }
    if (id >= kInstalledItemStart) {
      const auto game = installedGames[id - kInstalledItemStart];
      // Check only the selected package; listing games must not hash every file.
      std::string error;
      if(!game_store::verifyInstalled(game,error)) {
        { RenderLock lock;launchError=std::move(error); }
        requestUpdate();return;
      }
      launchStoreGame(game_store::packagePath(game),game.title,game.language,game.runtime);
      return;
    }
#endif
    switch (gameId(selected)) {
#if !FREEINK_DEVICE_X4CLASSIC
      case 0:
        activityManager.replaceActivity(std::make_unique<SudokuMenuActivity>(renderer, mappedInput));
        break;
      case 1:
        activityManager.replaceActivity(std::make_unique<SokobanGameActivity>(renderer, mappedInput));
        break;

      case 2:
        activityManager.replaceActivity(std::make_unique<KakuroMenuActivity>(renderer, mappedInput));
        break;
      case 3:
        activityManager.replaceActivity(std::make_unique<HangmanMenuActivity>(renderer, mappedInput));
        break;
      case 4:
        activityManager.replaceActivity(std::make_unique<FifteenMenuActivity>(renderer, mappedInput));
        break;
      case 5:
        activityManager.replaceActivity(std::make_unique<PegSolitaireActivity>(renderer, mappedInput));
        break;
#endif
#if !FREEINK_DEVICE_X4CLASSIC
      case 6:
        activityManager.replaceActivity(std::make_unique<DelveGameActivity>(renderer, mappedInput));
        break;
#endif
#if !FREEINK_DEVICE_X4CLASSIC
      case 7:
        activityManager.replaceActivity(std::make_unique<LamplighterActivity>(renderer, mappedInput));
        break;
#endif
#if !FREEINK_DEVICE_X4CLASSIC
      case 8:
        activityManager.replaceActivity(std::make_unique<CaseFilesActivity>(renderer, mappedInput));
        break;
#endif
#if FREEINK_DEVICE_X4CLASSIC
      case kStoreItem:
        openStore();
        break;
#endif
    }
  } else if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    activityManager.returnFromChild();
  }
}

#if FREEINK_DEVICE_X4CLASSIC
void GamesMenuActivity::refreshGames() {
  std::vector<int> visible;
  std::vector<game_store::Game> catalog, installed;
  game_store::loadCachedCatalog(catalog);
  game_store::appendLocalInstalled(catalog);
  game_store::prepareTitles(catalog);
  std::stable_sort(catalog.begin(),catalog.end(),[](const auto& a,const auto& b){
    return game_store::gameRank(a)<game_store::gameRank(b);
  });
  auto capsuleFile=Storage.open(kPlanetfallPath);
  const bool capsule=bool(capsuleFile);
  const auto bytes=capsule?capsuleFile.size():0;
  if(capsule) {
    capsuleFile.close();
    visible.push_back(kPlanetfallItem);
  }
  for(const auto& game : catalog) {
    if(game.id=="planetfall-ru" && game.runtime=="zmachine")continue;
    if(game_store::installed(game)) {
      visible.push_back(kInstalledItemStart + static_cast<int>(installed.size()));
      installed.push_back(game);
    }
  }
  visible.push_back(kStoreItem);
  RenderLock lock;
  capsuleBytes=bytes;
  visibleGames.swap(visible);
  installedGames.swap(installed);
  selected = std::max(0,std::min(selected,gameCount()-1));
}
void GamesMenuActivity::launchStoreGame(const std::string& path,const std::string& title,const std::string& language,const std::string& runtime){
  // Both launch paths pass independent game metadata. The return callback
  // reloads the catalog, so don't retain a second copy during play.
  {
    RenderLock lock;
    std::vector<game_store::Game>().swap(installedGames);
    std::vector<int>().swap(visibleGames);
  }
  auto returned = [this](const ActivityResult&) { refreshGames(); requestUpdate(); };
  if(runtime=="lua")startActivityForResult(std::make_unique<LuaGameActivity>(renderer,mappedInput,path,title,language),returned);
  else startActivityForResult(std::make_unique<TextAdventureActivity>(renderer,mappedInput,path,title,language),returned);
}
void GamesMenuActivity::openStore(std::string focus){
  startActivityForResult(std::make_unique<GameStoreActivity>(renderer,mappedInput,
    [this](const std::string& path,const std::string& title,const std::string& language,const std::string& runtime){
      launchStoreGame(path,title,language,runtime);
    },std::move(focus)),[this](const ActivityResult&){refreshGames();requestUpdate();});
}
#endif
void GamesMenuActivity::render(RenderLock&&) {
#if FREEINK_DEVICE_X4CLASSIC
  if (visibleGames.empty()) return;
#endif
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  renderer.clearScreen();

  const auto& metrics = UITheme::getInstance().getMetrics();
  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
#if FREEINK_DEVICE_X4CLASSIC
  if(!launchError.empty()) {
    GUI.drawHeader(renderer,Rect{0,metrics.topPadding,screenWidth,metrics.headerHeight},tr(STR_GAMES));
    int y=metrics.topPadding+metrics.headerHeight+20;
    for(const auto& line:renderer.wrappedText(UI_10_FONT_ID,launchError.c_str(),screenWidth-32,12)) {
      renderer.drawText(UI_10_FONT_ID,16,y,line.c_str());y+=renderer.getLineHeight(UI_10_FONT_ID)+4;
    }
    const auto labels=mappedInput.mapLabels(tr(STR_BACK),"","","");
    GUI.drawButtonHints(renderer,labels.btn1,labels.btn2,labels.btn3,labels.btn4,true);
    return;
  }
#endif
  const int listY = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int listH = screenHeight - listY - metrics.buttonHintsHeight - metrics.verticalSpacing;
  constexpr StrId titles[kBuiltInGameCount] = {StrId::STR_SUDOKU_TITLE, StrId::STR_SOKOBAN_TITLE, StrId::STR_KAKURO_TITLE,
                                        StrId::STR_HANGMAN_TITLE, StrId::STR_FIFTEEN_TITLE,
                                        StrId::STR_PEG_TITLE, StrId::STR_DELVE_TITLE,
                                        StrId::STR_LAMP_TITLE, StrId::STR_CASE_TITLE};
  constexpr StrId descriptions[kBuiltInGameCount] = {
      StrId::STR_GAME_SUDOKU_DESCRIPTION, StrId::STR_GAME_SOKOBAN_DESCRIPTION,
      StrId::STR_GAME_KAKURO_DESCRIPTION, StrId::STR_GAME_HANGMAN_DESCRIPTION,
      StrId::STR_GAME_FIFTEEN_DESCRIPTION, StrId::STR_GAME_PEG_DESCRIPTION,
      StrId::STR_GAME_DELVE_DESCRIPTION, StrId::STR_GAME_LAMP_DESCRIPTION,
      StrId::STR_GAME_CASE_DESCRIPTION};
#if FREEINK_DEVICE_X4CLASSIC
  const auto sectionAt=[this](int i){
    const int item=gameId(i);
    if(item==kPlanetfallItem)return game_store::Section::Text;
    if(item>=kInstalledItemStart)return game_store::sectionFor(installedGames[item-kInstalledItemStart]);
    return game_store::Section::Tools;
  };
  const int heading=game_store::headingHeight(renderer);
  const int pageItems=game_store::pageCapacity(listH,game_store::minimumRow(renderer),heading,gameCount(),sectionAt);
  int nextY=listY;
#else
  constexpr int rowHeight=GAME_ICON_SIZE+18;
  const int pageItems = std::max(1, listH / rowHeight);
#endif
  const int count = gameCount();
  const int pageStart = (selected / pageItems) * pageItems;
#if FREEINK_DEVICE_X4CLASSIC
  const int end=std::min(count,pageStart+pageItems);
  const int rowHeight=std::min(126,(listH-heading*game_store::headingCount(pageStart,end,sectionAt))/std::max(1,end-pageStart));
#endif
  char pageLabel[20];
  snprintf(pageLabel, sizeof(pageLabel), "%d/%d", selected / pageItems + 1,
           (count + pageItems - 1) / pageItems);
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, screenWidth, metrics.headerHeight}, tr(STR_GAMES), pageLabel);
  const int side = metrics.contentSidePadding;
  for (int i = pageStart; i < count && i < pageStart + pageItems; ++i) {
    const int id = gameId(i);
    int icon = id < kBuiltInGameCount ? id : -1;
    const char* titleText = id < kBuiltInGameCount ? I18N.get(titles[id]) : "Магазин игр";
    const char* descriptionText = id < kBuiltInGameCount ? I18N.get(descriptions[id]) : "Скачать, играть и удалить. Игры на SD-карте";
#if FREEINK_DEVICE_X4CLASSIC
    if(id >= kInstalledItemStart) {
      const auto& game = installedGames[id-kInstalledItemStart];
      titleText = game.title.c_str();descriptionText = game.description.c_str();
      icon = gameMenuIconForId(game.id);
    }
    if(i==pageStart || sectionAt(i)!=sectionAt(i-1)){
      game_store::drawHeading(renderer,sectionAt(i),side,nextY);
      nextY+=heading;
    }
    const int y=nextY;
    nextY+=rowHeight;
#else
    const int y = listY + (i - pageStart) * rowHeight;
#endif
    const bool focused = i == selected;
    if (focused) renderer.fillRoundedRect(side, y, screenWidth - side * 2, rowHeight - 4, 10,
                                          Color::Black);
    const int iconX = side + 8;
    const int iconY = y + (rowHeight-6-GAME_ICON_SIZE)/2;
    const uint8_t* bitmap = icon >= 0 ? GAME_MENU_ICONS[icon] : nullptr;
#if FREEINK_DEVICE_X4CLASSIC
    if (id == kPlanetfallItem) {
      titleText = kPlanetfallTitle;
      descriptionText = "Космическое приключение • Русский";
      bitmap = PlanetfallIcon;
    }
#endif
    // Use logical pixels so icons follow the reader orientation exactly.
    if (bitmap) {
    for (int iy = 0; iy < GAME_ICON_SIZE; ++iy) {
      for (int ix = 0; ix < GAME_ICON_SIZE; ++ix) {
        const auto offset = iy * (GAME_ICON_SIZE / 8) + ix / 8;
        auto bits = bitmap[offset];
#if FREEINK_DEVICE_X4CLASSIC
        // Reuse the standard rounded frame outside the artwork.
        if (id == kPlanetfallItem && (ix < 10 || iy < 10 || ix >= GAME_ICON_SIZE-10 || iy >= GAME_ICON_SIZE-10))
          bits = GAME_MENU_ICONS[0][offset];
#endif
        const bool ink = (bits & (0x80 >> (ix % 8))) == 0;
        // Match the row background, including the rounded icon corners.
        renderer.drawPixel(iconX + ix, iconY + iy, focused ? !ink : ink);
      }
    }
    }
#if FREEINK_DEVICE_X4CLASSIC
    else if(id==kStoreItem) {
      const bool ink = !focused;
      renderer.drawRoundedRect(iconX + 3, iconY + 3, GAME_ICON_SIZE - 6, GAME_ICON_SIZE - 6, 3, 14, ink);
      const int cx = iconX + GAME_ICON_SIZE / 2;
      const int cy = iconY + GAME_ICON_SIZE / 2;
      renderer.fillRect(cx - 3, iconY + 18, 6, GAME_ICON_SIZE / 2, ink);
      renderer.drawLine(cx - 15, cy + 1, cx, cy + 16, 4, ink);
      renderer.drawLine(cx, cy + 16, cx + 15, cy + 1, 4, ink);
      renderer.fillRect(iconX + 18, iconY + GAME_ICON_SIZE - 23, GAME_ICON_SIZE - 36, 5, ink);
    }
#endif
#if FREEINK_DEVICE_X4CLASSIC
    const int left=side+(bitmap || id==kStoreItem?GAME_ICON_SIZE+24:10);
    std::string detail=descriptionText;
    if(id==kPlanetfallItem)detail="Установлено / "+game_store::packageInfo(capsuleBytes,"ru");
    if(id>=kInstalledItemStart){
      const auto& game=installedGames[id-kInstalledItemStart];
      detail="Установлено / "+game_store::packageInfo(game.bytes,game.language);
    }
    game_store::drawGameText(renderer,left,y,screenWidth-side-left-10,rowHeight,titleText,detail,focused);
    continue;
#endif
    const int textX = iconX + GAME_ICON_SIZE + 20;
    const int textWidth = screenWidth - textX - side - 12;
    const auto title = renderer.truncatedText(UI_12_FONT_ID, titleText, textWidth);
    renderer.drawText(UI_12_FONT_ID, textX, iconY, title.c_str(), !focused);
    int descriptionY = iconY + renderer.getTextHeight(UI_12_FONT_ID) + 5;
    const int lineHeight = renderer.getLineHeight(UI_HINT_FONT_ID);
    const int maxLines = std::max(0, (iconY + GAME_ICON_SIZE - descriptionY) / lineHeight);
    const auto description = renderer.wrappedText(UI_HINT_FONT_ID, descriptionText, textWidth, maxLines);
    for (const auto& line : description) {
      renderer.drawText(UI_HINT_FONT_ID, textX, descriptionY, line.c_str(), !focused);
      descriptionY += lineHeight;
    }
  }

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4, /*equalWidths=*/true);
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
