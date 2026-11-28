#include "GameStoreActivity.h"
#if FREEINK_DEVICE_X4CLASSIC
#include "GameStoreBackend.h"
#include <HalClock.h>
#include <WiFi.h>
#include <I18n.h>
#include "CrossPointSettings.h"
#include "activities/NetworkMemoryTrim.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "UiFonts.h"
#include "fontIds.h"
#include <algorithm>
#include <cstdio>

void GameStoreActivity::onEnter() {
  Activity::onEnter();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  game_store::loadCachedCatalog(games);
  requestUpdate();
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
    if (ok) { RenderLock lock(*this); games=std::move(fresh); selected=0; }
  } else if (op==Operation::Install && selected<int(games.size())) {
    ok=game_store::install(games[selected],error,[this](size_t n,size_t max){ return progress(n,max); });
  }
  closeNetwork();
  if (ok) showMessage(op==Operation::Catalog ? "Каталог обновлён." : "Игра установлена. Можно играть без Wi-Fi.",
                      op==Operation::Catalog ? Screen::List : Screen::Detail);
  else showMessage(error.empty() ? "Операция не выполнена." : error,op==Operation::Catalog ? Screen::List : Screen::Detail);
}
void GameStoreActivity::activate() {
  if (screen==Screen::List) {
    if (selected==int(games.size())) { beginNetwork(Operation::Catalog); return; }
    { RenderLock lock(*this); action=0; screen=Screen::Detail; } requestUpdate(); return;
  }
  if (screen==Screen::ConfirmDelete) {
    std::string error;
    const bool ok=game_store::uninstall(games[selected],error);
    showMessage(ok ? "Игра удалена. Прогресс сохранён — после повторной установки можно продолжить." : error,Screen::Detail);
    return;
  }
  if (screen==Screen::Detail && selected<int(games.size())) {
    const auto& game=games[selected];
    const bool exists=game_store::installed(game);
    if (!exists || action==1) { beginNetwork(Operation::Install); return; }
    if (action==2) { { RenderLock lock(*this); screen=Screen::ConfirmDelete; } requestUpdate(); return; }
    std::string error;
    if (!game_store::verifyInstalled(game,error)) { showMessage(error,Screen::Detail); return; }
    if (launcher) launcher(game_store::packagePath(game),game.title,game.language);
    else showMessage("Запуск приключений недоступен в этой сборке.",Screen::Detail);
  }
}
void GameStoreActivity::loop() {
  if (pending!=Operation::None) { runNetwork(); return; }
  if (screen==Screen::Busy) return;
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if (screen==Screen::List) finish();
    else { { RenderLock lock(*this); screen=screen==Screen::Message ? messageReturn : screen==Screen::ConfirmDelete ? Screen::Detail : Screen::List; } requestUpdate(); }
    return;
  }
  if (screen==Screen::Message) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) { { RenderLock lock(*this); screen=messageReturn; } requestUpdate(); }
    return;
  }
  navigator.onNext([this] {
    { RenderLock lock(*this);
    if (screen==Screen::List) selected=ButtonNavigator::nextIndex(selected,games.size()+1);
    else if (screen==Screen::Detail && game_store::installed(games[selected])) action=ButtonNavigator::nextIndex(action,3);
    }
    requestUpdate();
  });
  navigator.onPrevious([this] {
    { RenderLock lock(*this);
    if (screen==Screen::List) selected=ButtonNavigator::previousIndex(selected,games.size()+1);
    else if (screen==Screen::Detail && game_store::installed(games[selected])) action=ButtonNavigator::previousIndex(action,3);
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
  GUI.drawHeader(renderer,Rect{0,m.topPadding,w,m.headerHeight},"Магазин игр");
  auto paragraph=[&](const std::string& text,int maxLines=6) {
    for (const auto& line:renderer.wrappedText(UI_10_FONT_ID,text.c_str(),w-2*side,maxLines)) {
      renderer.drawText(UI_10_FONT_ID,side,y,line.c_str()); y+=lh+4;
    }
  };
  if (screen==Screen::List) {
    paragraph("Приключения на SD-карте. Скачайте один раз и играйте без интернета.",3);
    y+=12;
    const int row=lh*2+24;
    const int count=std::max(1,(h-y-m.buttonHintsHeight-48)/row);
    const int start=selected/count*count;
    for (int i=start;i<int(games.size())+1 && i<start+count;++i) {
      const bool focus=i==selected;
      if (focus) renderer.fillRoundedRect(side,y,w-side*2,row-6,8,Color::Black);
      const bool update=i==int(games.size());
      const std::string title=update ? "Обновить каталог >>" : games[i].title;
      const auto fitted=renderer.truncatedText(UI_10_FONT_ID,title.c_str(),w-2*side-20,EpdFontFamily::BOLD);
      renderer.drawText(UI_10_FONT_ID,side+10,y+5,fitted.c_str(),!focus,EpdFontFamily::BOLD);
      const std::string detail=update ? "Загрузить список игр с GitHub" :
        std::string(game_store::installed(games[i]) ? "Установлено · " : "Скачать · ")+std::to_string((games[i].bytes+1023)/1024)+" КБ · "+(games[i].language=="ru" ? "Русский" : "Английский");
      renderer.drawText(UI_HINT_FONT_ID,side+10,y+lh+9,detail.c_str(),!focus);
      y+=row;
    }
    hints("Назад","Выбор","Вверх","Вниз");
  } else if (screen==Screen::Detail) {
    const auto& g=games[selected];
    const bool exists=game_store::installed(g);
    const int hintLine=renderer.getLineHeight(UI_HINT_FONT_ID);
    const int actionCount=exists?3:1;
    const int actionTop=h-m.buttonHintsHeight-actionCount*(lh+28)-hintLine*2-36;
    paragraph(g.title,2); y+=8;
    const int maxDescription=std::max(0,(actionTop-y-lh*2-32)/(lh+4));
    if (maxDescription>0) { paragraph(g.description,std::min(5,maxDescription)); y+=12; }
    paragraph(std::string("Язык: ")+(g.language=="ru" ? "русский" : "английский")+". Размер: "+std::to_string((g.bytes+1023)/1024)+" КБ.",2);
    y=std::max(y+12,actionTop);
    const char* options[]={"Играть >>","Скачать заново","Удалить игру"};
    for (int i=0;i<actionCount;++i) {
      if (i==action) renderer.fillRoundedRect(side,y,w-2*side,lh+20,8,Color::Black);
      renderer.drawText(UI_10_FONT_ID,side+10,y+8,exists ? options[i] : "Скачать игру",i!=action);
      y+=lh+28;
    }
    for (const auto& line:renderer.wrappedText(UI_HINT_FONT_ID,"При удалении игры сохранённый прогресс остаётся на карте.",w-2*side,2)) {
      renderer.drawText(UI_HINT_FONT_ID,side,y,line.c_str()); y+=hintLine;
    }
    hints("Назад","Выбор","Вверх","Вниз");
  } else if (screen==Screen::ConfirmDelete) {
    paragraph("Удалить файл игры с SD-карты?",3); y+=16;
    paragraph("Сохранения останутся. Игру можно скачать снова и продолжить прохождение.",5);
    hints("Отмена","Удалить","","");
  } else if (screen==Screen::Busy) {
    paragraph("Загрузка с GitHub…",2); y+=16;
    paragraph(total ? std::to_string(downloaded*100/total)+"%" : "Подключение…",2);
    paragraph("Для отмены загрузки удерживайте «Назад».",3);
    hints("Отмена","","","");
  } else {
    paragraph(message,12); hints("Назад","Понятно","","");
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
#endif
