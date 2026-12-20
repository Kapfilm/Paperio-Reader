#pragma once

#include "activities/Activity.h"
#include "util/ButtonNavigator.h"
#if FREEINK_DEVICE_X4CLASSIC
#include "activities/games/store/GameStoreModel.h"
#endif

class GamesMenuActivity final : public Activity {
 public:
  GamesMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("GamesMenu", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
#if FREEINK_DEVICE_X4CLASSIC
  void refreshGames();
  std::vector<int> visibleGames;
  std::string launchError;
  size_t capsuleBytes=0;
  std::vector<game_store::Game> installedGames;
  void openStore(std::string focus = "");
  void launchStoreGame(const std::string& path,const std::string& title,const std::string& language,const std::string& runtime);
#endif
  int gameCount() const;
  int gameId(int index) const;
  int selected = 0;
  ButtonNavigator buttonNavigator;
};
