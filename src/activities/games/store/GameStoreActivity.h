#pragma once
#if FREEINK_DEVICE_X4CLASSIC
#include "activities/Activity.h"
#include "GameStoreModel.h"
#include "util/ButtonNavigator.h"
#include <functional>

class GameStoreActivity final : public Activity {
 public:
  using Launcher = std::function<void(const std::string&,const std::string&,const std::string&)>;
  GameStoreActivity(GfxRenderer& renderer,MappedInputManager& input,Launcher launcher)
    : Activity("GameStore",renderer,input), launcher(std::move(launcher)) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool shouldSkipPeriodicUpdate() const override { return true; }
  bool preventAutoSleep() override { return networking; }
 private:
  enum class Screen { List, Detail, ConfirmDelete, Busy, Message };
  enum class Operation { None, Catalog, Install };
  Screen screen=Screen::List, messageReturn=Screen::List;
  Operation pending=Operation::None;
  std::vector<game_store::Game> games;
  Launcher launcher;
  ButtonNavigator navigator;
  int selected=0,action=0;
  bool networking=false, trimmed=false, ownWifi=false;
  std::string message;
  size_t downloaded=0,total=0;
  int lastPercent=-1;
  void beginNetwork(Operation op);
  void runNetwork();
  void closeNetwork();
  bool progress(size_t done,size_t size);
  void showMessage(std::string text,Screen back);
  void activate();
  void hints(const char* back,const char* select,const char* up,const char* down);
};
#endif
