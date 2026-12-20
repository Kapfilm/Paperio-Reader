#include "GameStoreActivity.h"
#if FREEINK_DEVICE_X4CLASSIC
#include "GameStoreBackend.h"
#include "GameSections.h"
#include <HalClock.h>
#include <WiFi.h>
#include <I18n.h>
#include "CrossPointSettings.h"
#include "activities/NetworkMemoryTrim.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "UiFonts.h"
#include "fontIds.h"
#include "images/GameMenuIconLookup.h"
#include <algorithm>
#include "images/PlanetfallIcon.h"
#include <cstdio>
#include "GameListStyle.h"

namespace {
bool hasGameIcon(const game_store::Game& game) {return game.id=="planetfall-ru" || gameMenuIconForId(game.id)>=0;}
void drawGameIcon(GfxRenderer& renderer,const game_store::Game& game,int x,int y,bool focused) {
  const int icon=gameMenuIconForId(game.id);
  const bool capsule=game.id=="planetfall-ru";
  if(icon<0 && !capsule)return;
  for(int iy=0;iy<GAME_ICON_SIZE;++iy)for(int ix=0;ix<GAME_ICON_SIZE;++ix){
    const int offset=iy*(GAME_ICON_SIZE/8)+ix/8;
    const bool border=ix<10 || iy<10 || ix>=GAME_ICON_SIZE-10 || iy>=GAME_ICON_SIZE-10;
    const auto bits=capsule?(border?GAME_MENU_ICONS[0][offset]:PlanetfallIcon[offset]):GAME_MENU_ICONS[icon][offset];
    const bool ink=(bits&(0x80>>(ix%8)))==0;
    renderer.drawPixel(x+ix,y+iy,focused?!ink:ink);
  }
}
}

void GameStoreActivity::rebuildRows(const std::string& preferredId) {
  rows=game_store::presentation::buildRows(gameStates,updatesOnly);
  using Row=game_store::presentation::Row;
  if(sdMode) rows.pop_back(); // no Wi-Fi commands in the SD picker
  else if(!updatesOnly) rows.insert(rows.end()-1,Row{Row::Kind::SD,Row::NoGame});
  // Keep games in catalog order for network operations and sort only the view.
  std::stable_sort(rows.begin(),rows.end(),[this](const Row& a,const Row& b) {
    const auto rank=[this](const Row& r){return r.kind==Row::Kind::Game?game_store::gameRank(games[r.gameIndex]):10;};
    return rank(a)<rank(b);
  });
  listSelected=game_store::presentation::clampSelection(rows,listSelected);
  if(!preferredId.empty())for(size_t i=0;i<rows.size();++i){
    if(rows[i].kind==game_store::presentation::Row::Kind::Game && games[rows[i].gameIndex].id==preferredId){
      listSelected=int(i);break;
    }
  }
}
void GameStoreActivity::refreshPresentation(const std::string& preferredId) {
  std::vector<game_store::presentation::State> fresh;
  for(const auto& game:games){
    const bool exists=game_store::installed(game);
    fresh.push_back({exists,exists && !sdMode && fresh.size()<catalogSize && game_store::updateAvailable(game),exists?game_store::installedVersion(game):std::string()});
  }
  RenderLock lock(*this);
  game_store::prepareTitles(games);
  gameStates=std::move(fresh);
  rebuildRows(preferredId);
}
void GameStoreActivity::reloadCatalog() {
  std::vector<game_store::Game> fresh;
  game_store::loadCachedCatalog(fresh);
  const auto online=fresh.size();
  game_store::appendLocalInstalled(fresh);
  {
    RenderLock lock(*this);
    games=std::move(fresh); catalogSize=online;
    sdMode=false; updatesOnly=false; selected=0; action=0;
    screen=Screen::Busy;
  }
  refreshPresentation(focusId);
  { RenderLock lock(*this); screen=Screen::List; }
}
void GameStoreActivity::openSD() {
  { RenderLock lock(*this); screen=Screen::Busy; sdBusy=true; total=0; }
  requestUpdateAndWait();
  std::vector<game_store::Game> files;
  std::string error;
  const bool ok=game_store::scanSD(files,error);
  { RenderLock lock(*this); sdBusy=false; }
  if(!ok || files.empty()){
    showMessage(error.empty()?"Скопируйте пакеты .pgt или .pga в папку /games/install на SD-карте. ZIP-архивы сначала распакуйте.":error,Screen::List);
    return;
  }
  {
    RenderLock lock(*this);
    games=std::move(files); sdMode=true; updatesOnly=false;
    selected=0; listSelected=0; action=0;
  }
  refreshPresentation();
  { RenderLock lock(*this); screen=Screen::List; }
  requestUpdate();
}
void GameStoreActivity::installFromSD() {
  { RenderLock lock(*this); screen=Screen::Busy; sdBusy=true; total=games[selected].bytes; downloaded=0; lastPercent=-1; }
  requestUpdateAndWait();
  std::string error;
  const bool ok=game_store::installSD(games[selected],error,[this](size_t n,size_t max){return progress(n,max);});
  refreshPresentation();
  { RenderLock lock(*this); sdBusy=false; }
  showMessage(ok?"Установлено с SD-карты. Исходный пакет оставлен в /games/install.":error,Screen::Detail);
}
void GameStoreActivity::onEnter() {
  Activity::onEnter();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  reloadCatalog();
  bool focused=false;
  for(size_t i=0;i<games.size();++i)if(games[i].id==focusId){selected=int(i);focused=true;screen=Screen::Detail;break;}
  requestUpdate();
  if(!focusId.empty() && !focused)beginNetwork(Operation::Catalog);
}
void GameStoreActivity::onExit() { closeNetwork(); Activity::onExit(); }
void GameStoreActivity::closeNetwork() {
  if (ownWifi && WiFi.getMode()!=WIFI_MODE_NULL) HalClock::wifiOff(false,SETTINGS.ntpServer);
  ownWifi=false;
  if (trimmed) { restoreDisplayAfterNetworkSession(renderer); trimmed=false; }
  networking=false;
}
void GameStoreActivity::showMessage(std::string text,Screen back) {
  { RenderLock lock(*this); message=std::move(text); messageReturn=back; if (back==Screen::Detail) action=0; screen=Screen::Message; }
  requestUpdate();
}
void GameStoreActivity::beginNetwork(Operation op) {
  { RenderLock lock(*this); screen=Screen::Busy; downloaded=0; total=0; lastPercent=-1; networking=true; }
  requestUpdateAndWait();
  trimMemoryForNetworkSession(renderer,"STORE"); trimmed=true;
  ownWifi=true;
  if (WiFi.status()==WL_CONNECTED) { pending=op; return; }
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer,mappedInput),[this,op](const ActivityResult& r) {
    if (r.isCancelled) { closeNetwork(); showMessage("Подключение отменено. Установленные игры доступны без Wi-Fi.",Screen::List); }
    else pending=op;
  });
}
bool GameStoreActivity::progress(size_t done,size_t size) {
  // Transfers run on the loop task. Sample physical keys so holding Back can abort
  // during a body transfer, without waiting for it to finish.
  mappedInput.update();
  if (mappedInput.isPressed(MappedInputManager::Button::Back)) return false;
  const int percent=size ? int(done*100/size) : 0;
  if (percent/10!=lastPercent/10 || lastPercent<0) {
    { RenderLock lock(*this); downloaded=done; total=size; lastPercent=percent; }
    requestUpdate();
  }
  return true;
}
void GameStoreActivity::runNetwork() {
  const auto op=pending; pending=Operation::None;
  std::string error;
  trimMemoryForNetworkSession(renderer,"STORE");
  bool ok=false;
  if (op==Operation::Catalog) {
    std::vector<game_store::Game> fresh;
    ok=game_store::refreshCatalog(fresh,error,[this](size_t n,size_t max){ return progress(n,max); });
    if (ok) { RenderLock lock(*this); catalogSize=fresh.size(); games=std::move(fresh); selected=0;
      for(size_t i=0;i<games.size();++i)if(games[i].id==focusId){selected=int(i);break;} }
  } else if (op==Operation::Install && selected<int(games.size())) {
    // The list is usable offline, but package URLs may now serve a newer
    // revision. Never download against an old SD-cached size/hash.
    const auto id = games[selected].id;
    std::vector<game_store::Game> fresh;
    ok=game_store::refreshCatalog(fresh,error,[this](size_t n,size_t max){ return progress(n,max); });
    if (ok) {
      const auto found=std::find_if(fresh.begin(),fresh.end(),[&](const game_store::Game& game){ return game.id==id; });
      if (found==fresh.end()) {
        { RenderLock lock(*this); catalogSize=fresh.size(); games=std::move(fresh); selected=0; }
        game_store::appendLocalInstalled(games);
        refreshPresentation();
        closeNetwork(); showMessage("Игра больше не доступна в каталоге.",Screen::List); return;
      }
      const int index=static_cast<int>(found-fresh.begin());
      const auto game=*found;
      { RenderLock lock(*this); catalogSize=fresh.size(); games=std::move(fresh); selected=index; downloaded=0; total=game.bytes; lastPercent=-1; }
      requestUpdate();
      ok=game_store::install(game,error,[this](size_t n,size_t max){ return progress(n,max); });
    }
  }
  closeNetwork();
  if(games.size()==catalogSize) game_store::appendLocalInstalled(games);
  refreshPresentation(selected<int(games.size())?games[selected].id:std::string());
  const bool focused=selected<int(games.size()) && !focusId.empty() && games[selected].id==focusId;
  if (ok) showMessage(op==Operation::Catalog ? "Каталог обновлён." : "Игра установлена. Можно играть без Wi-Fi.",
                      op==Operation::Catalog && !focused ? Screen::List : Screen::Detail);
  else showMessage(error.empty() ? "Операция не выполнена." : error,op==Operation::Catalog ? Screen::List : Screen::Detail);
}
void GameStoreActivity::activate() {
  if (screen==Screen::List) {
    if(listSelected<0 || listSelected>=int(rows.size()))return;
    const auto row=rows[listSelected];
    if(row.kind==game_store::presentation::Row::Kind::SD){openSD();return;}
    if(row.kind==game_store::presentation::Row::Kind::Catalog){beginNetwork(Operation::Catalog);return;}
    if(row.kind==game_store::presentation::Row::Kind::Updates){
      {RenderLock lock(*this);updatesOnly=true;listSelected=0;rebuildRows();}requestUpdate();return;
    }
    { RenderLock lock(*this); selected=int(row.gameIndex);action=0; screen=Screen::Detail; } requestUpdate(); return;
  }
  if (screen==Screen::ConfirmDelete) {
    if(deleteAction==2){screen=Screen::Detail;requestUpdate();return;}
    std::string error;
    const bool removeSaves=deleteAction==1;
    const bool ok=game_store::uninstall(games[selected],error,removeSaves);
    const bool localOnly=!sdMode && size_t(selected)>=catalogSize;
    if(localOnly && ok)reloadCatalog();
    else refreshPresentation();
    showMessage(ok ? (removeSaves ? "Игра и сохранения удалены." : "Игра удалена. Прогресс сохранён — после повторной установки можно продолжить.") : error,localOnly && ok?Screen::List:Screen::Detail);
    return;
  }
  if (screen==Screen::Detail && selected<int(games.size())) {
    const auto& game=games[selected];
    const bool exists=gameStates[selected].installed;
    if (!exists || action==1) {
      if(sdMode) installFromSD();
      else if(size_t(selected)>=catalogSize) openSD();
      else beginNetwork(Operation::Install);
      return;
    }
    if (action==2) { { RenderLock lock(*this); deleteAction=0; screen=Screen::ConfirmDelete; } requestUpdate(); return; }
    std::string error;
    if (!game_store::verifyInstalled(game,error)) { showMessage(error,Screen::Detail); return; }
    if (launcher) launcher(game_store::packagePath(game),game.title,game.language,game.runtime);
    else showMessage("Запуск игр недоступен в этой сборке.",Screen::Detail);
  }
}
void GameStoreActivity::loop() {
  if (pending!=Operation::None) { runNetwork(); return; }
  if (screen==Screen::Busy) return;
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if(screen==Screen::List && sdMode){
      reloadCatalog();
      { RenderLock lock(*this); listSelected=int(rows.size())-2; }
      requestUpdate();
    }else if(screen==Screen::List && updatesOnly){
      {RenderLock lock(*this);updatesOnly=false;listSelected=0;rebuildRows();}requestUpdate();
    }else if (screen==Screen::List) finish();
    else { { RenderLock lock(*this); screen=screen==Screen::Message ? messageReturn : screen==Screen::ConfirmDelete ? Screen::Detail : Screen::List; } requestUpdate(); }
    return;
  }
  if (screen==Screen::Message) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) { { RenderLock lock(*this); screen=messageReturn; } requestUpdate(); }
    return;
  }
  navigator.onNext([this] {
    { RenderLock lock(*this);
    if (screen==Screen::List) listSelected=ButtonNavigator::nextIndex(listSelected,rows.size());
    else if (screen==Screen::Detail && selected<int(gameStates.size()) && gameStates[selected].installed) action=ButtonNavigator::nextIndex(action,3);
    else if (screen==Screen::ConfirmDelete) deleteAction=ButtonNavigator::nextIndex(deleteAction,3);
    }
    requestUpdate();
  });
  navigator.onPrevious([this] {
    { RenderLock lock(*this);
    if (screen==Screen::List) listSelected=ButtonNavigator::previousIndex(listSelected,rows.size());
    else if (screen==Screen::Detail && selected<int(gameStates.size()) && gameStates[selected].installed) action=ButtonNavigator::previousIndex(action,3);
    else if (screen==Screen::ConfirmDelete) deleteAction=ButtonNavigator::previousIndex(deleteAction,3);
    }
    requestUpdate();
  });
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) activate();
}
void GameStoreActivity::hints(const char* back,const char* select,const char* up,const char* down) {
  const auto labels=mappedInput.mapLabels(back,select,up,down);
  GUI.drawButtonHints(renderer,labels.btn1,labels.btn2,labels.btn3,labels.btn4,true);
}
void GameStoreActivity::render(RenderLock&&) {
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  renderer.clearScreen();
  const auto& m=UITheme::getInstance().getMetrics();
  const int w=renderer.getScreenWidth(),h=renderer.getScreenHeight(),side=m.contentSidePadding;
  const int lh=renderer.getLineHeight(UI_10_FONT_ID);
  int y=m.topPadding+m.headerHeight+16;
  GUI.drawHeader(renderer,Rect{0,m.topPadding,w,m.headerHeight},sdMode?"Установка с SD-карты":screen==Screen::List && updatesOnly?"Обновления игр":"Магазин игр");
  const std::string firmware=std::string("Прошивка: ")+CROSSPOINT_VERSION;
  if(screen!=Screen::List) for(const auto& line:renderer.wrappedText(UI_HINT_FONT_ID,firmware.c_str(),w-2*side,2)){
    renderer.drawText(UI_HINT_FONT_ID,side,y,line.c_str());y+=renderer.getLineHeight(UI_HINT_FONT_ID);
  }
  if(screen!=Screen::List)y+=10;
  auto paragraph=[&](const std::string& text,int maxLines=6) {
    for (const auto& line:renderer.wrappedText(UI_10_FONT_ID,text.c_str(),w-2*side,maxLines)) {
      renderer.drawText(UI_10_FONT_ID,side,y,line.c_str()); y+=lh+4;
    }
  };
  if (screen==Screen::List) {
    const auto updateCount=game_store::presentation::countUpdates(gameStates);
    const int space=h-y-m.buttonHintsHeight-6;
    const int minimum=game_store::minimumRow(renderer);
    const auto sectionAt=[this](int i){
      const auto& r=rows[i];
      return r.kind==game_store::presentation::Row::Kind::Game?
        game_store::sectionFor(games[r.gameIndex]):game_store::Section::Tools;
    };
    const int heading=game_store::headingHeight(renderer);
    const int count=game_store::pageCapacity(space,minimum,heading,int(rows.size()),sectionAt);
    const int start=listSelected/count*count;
    const int end=std::min(int(rows.size()),start+count);
    const int row=std::min(126,(space-heading*game_store::headingCount(start,end,sectionAt))/std::max(1,end-start));
    for (int i=start;i<end;++i) {
      if(i==start || sectionAt(i)!=sectionAt(i-1)){
        game_store::drawHeading(renderer,sectionAt(i),side,y);
        y+=heading;
      }
      const bool focus=i==listSelected;
      if (focus) renderer.fillRoundedRect(side,y,w-side*2,row-6,8,Color::Black);
      const auto& entry=rows[i];
      const bool isGame=entry.kind==game_store::presentation::Row::Kind::Game;
      const bool sd=entry.kind==game_store::presentation::Row::Kind::SD;
      const bool catalog=entry.kind==game_store::presentation::Row::Kind::Catalog;
      const bool icon=isGame && hasGameIcon(games[entry.gameIndex]);
      if(icon)drawGameIcon(renderer,games[entry.gameIndex],side+8,y+(row-6-GAME_ICON_SIZE)/2,focus);
      const int textX=side+(icon?GAME_ICON_SIZE+24:10);
      const int textWidth=w-side-textX-10;
      const std::string title=isGame?games[entry.gameIndex].title:sd?"Установить с SD-карты >>":catalog?"Обновить каталог >>":
          "Обновление игр ("+std::to_string(updateCount)+") >>";
      const std::string detail=!isGame?(sd?"Пакеты .pgt и .pga в /games/install":catalog?"Проверить новые игры и обновления":"Показать игры с доступным обновлением"):
        std::string(gameStates[entry.gameIndex].update ? "Обновление / " : gameStates[entry.gameIndex].installed ? "Установлено / " : sdMode?"Установить / ":"Скачать / ")+
        (sdMode?games[entry.gameIndex].version+" / ":"")+game_store::packageInfo(games[entry.gameIndex].bytes,games[entry.gameIndex].language);
      game_store::drawGameText(renderer,textX,y,textWidth,row,title.c_str(),detail,focus);
      y+=row;
    }
    hints("Назад","Выбор","Вверх","Вниз");
  } else if (screen==Screen::Detail) {
    const auto& g=games[selected];
    const bool exists=gameStates[selected].installed;
    const int hintLine=renderer.getLineHeight(UI_HINT_FONT_ID);
    const int actionCount=exists?3:1;
    const int actionTop=h-m.buttonHintsHeight-actionCount*(lh+28)-hintLine*2-36;
    if(hasGameIcon(g)){
      drawGameIcon(renderer,g,side,y,false);
      const int textX=side+GAME_ICON_SIZE+16;
      const auto lines=renderer.wrappedText(UI_10_FONT_ID,g.title.c_str(),w-side-textX,2,EpdFontFamily::BOLD);
      int titleY=y;
      for(const auto& line:lines){renderer.drawText(UI_10_FONT_ID,textX,titleY,line.c_str(),true,EpdFontFamily::BOLD);titleY+=lh;}
      y+=std::max(GAME_ICON_SIZE,int(lines.size())*lh)+12;
    } else {paragraph(g.title,2);y+=8;}
    const int versionHeight=hintLine*(exists?2:1)+12;
    const int maxDescription=std::max(0,(actionTop-y-lh*2-versionHeight-32)/(lh+4));
    if (maxDescription>0) { paragraph(g.description,std::min(5,maxDescription)); y+=12; }
    paragraph(std::string("Язык: ")+(g.language=="ru" ? "русский" : "английский")+". Размер: "+std::to_string((g.bytes+1023)/1024)+" КБ.",2);
    y+=4;
    if(exists){
      const auto text=std::string("Установлено: ")+(gameStates[selected].version.empty()?"версия неизвестна":gameStates[selected].version);
      renderer.drawText(UI_HINT_FONT_ID,side,y,renderer.truncatedText(UI_HINT_FONT_ID,text.c_str(),w-2*side).c_str());y+=hintLine;
    }
    const auto available=sdMode?g.sdFile.substr(g.sdFile.rfind('/')+1)+" / "+g.version:size_t(selected)>=catalogSize?std::string("Локальная установка"):std::string("В магазине: ")+g.version;
    renderer.drawText(UI_HINT_FONT_ID,side,y,renderer.truncatedText(UI_HINT_FONT_ID,available.c_str(),w-2*side).c_str());y+=hintLine;
    y=std::max(y+12,actionTop);
    const char* options[]={"Играть >>",sdMode?"Переустановить с SD-карты":size_t(selected)>=catalogSize?"Выбрать пакет на SD-карте":gameStates[selected].update?"Обновить игру":"Скачать заново","Удалить игру"};
    for (int i=0;i<actionCount;++i) {
      if (i==action) renderer.fillRoundedRect(side,y,w-2*side,lh+20,8,Color::Black);
      renderer.drawText(UI_10_FONT_ID,side+10,y+8,exists ? options[i] : sdMode?"Установить с SD-карты":"Скачать игру",i!=action);
      y+=lh+28;
    }
    for (const auto& line:renderer.wrappedText(UI_HINT_FONT_ID,"При удалении можно оставить прогресс или удалить всё.",w-2*side,2)) {
      renderer.drawText(UI_HINT_FONT_ID,side,y,line.c_str()); y+=hintLine;
    }
    hints("Назад","Выбор","Вверх","Вниз");
  } else if (screen==Screen::ConfirmDelete) {
    paragraph("Удалить игру с SD-карты?",3); y+=16;
    const char* choices[]={"Удалить игру, оставить прогресс","Удалить игру и весь прогресс","Отмена"};
    for(int i=0;i<3;++i){
      const auto lines=renderer.wrappedText(UI_10_FONT_ID,choices[i],w-2*side-20,2);
      const int height=int(lines.size())*(lh+4)+16;
      if(i==deleteAction)renderer.fillRoundedRect(side,y,w-2*side,height,8,Color::Black);
      for(const auto& line:lines){renderer.drawText(UI_10_FONT_ID,side+10,y+8,line.c_str(),i!=deleteAction);y+=lh+4;}
      y+=24;
    }
    hints("Отмена","Выбор","Вверх","Вниз");
  } else if (screen==Screen::Busy) {
    paragraph(sdBusy?"Чтение SD-карты…":"Загрузка с GitHub…",2); y+=16;
    paragraph(total ? std::to_string(downloaded*100/total)+"%" : sdBusy?"Поиск пакетов…":"Подключение…",2);
    paragraph("Для отмены загрузки удерживайте «Назад».",3);
    hints("Отмена","","","");
  } else {
    paragraph(message,12); hints("Назад","Понятно","","");
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
#endif
