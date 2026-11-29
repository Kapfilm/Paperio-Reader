#pragma once

#if FREEINK_DEVICE_X4CLASSIC
#include <string>
#include <memory>
#include <map>
#include <vector>

#include "activities/Activity.h"
#include "activities/games/textadv/engine/ZMachine.h"
#include "CommandButtonPress.h"
#include "util/ButtonNavigator.h"

// Data-only story packages live on the SD card; the interpreter is released with
// the firmware. No code from a downloaded package is loaded as native firmware.
class TextAdventureActivity final : public Activity {
 public:
  TextAdventureActivity(GfxRenderer& renderer, MappedInputManager& input, std::string storyPath,
                        std::string title = "", std::string language = "en");
  ~TextAdventureActivity() override;
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool shouldSkipPeriodicUpdate() const override { return true; }
  bool preventAutoSleep() override { return busy && screen == Screen::Reading; }
  bool onLongBack() override;
  // USB diagnostic: exercises the actual SD loader and first reply without
  // changing the screen or touching saved progress.
  static std::string checkInstalledPackage(GfxRenderer& renderer, MappedInputManager& input);

 private:
  enum class Screen { Reading, Commands, Menu, Help, Restart, Error, Keyboard };
  struct Choice { std::string label; std::string word; };
  struct Locale;
  std::unique_ptr<Locale> locale;
  std::map<std::string, std::string> commandLabels;
  textadv::ZMachine machine;
  std::string storyPath, storyTitle, storyLanguage, savePath;
  std::string transcript, draft, lastCommand, statusLeft, statusRight, notice, errorMessage;
  std::vector<std::string> words;
  Screen screen = Screen::Reading;
  ButtonNavigator navigator;
  textadv_ui::CommandButtonPress commandConfirm, commandBack;
  int selected = 0, category = 0, page = 0, pageCount = 1, helpPage = 0;
  int keyboardRow = 0, keyboardColumn = 0;
  bool keyboardRussian = false, loaded = false, busy = false, saveFailed = false;
  bool jumpToReply = true, processingShown = false;
  size_t replyStart = 0;
  unsigned long processingSince = 0;

  bool loadStory();
  bool saveProgress();
  bool restoreProgress();
  void advance();
  void sendCommand(std::string command);
  void acceptOutput();
  void updateWords();
  void openKeyboard();
  void activateMenu();
  void activateCommand();
  void keyboardInput();
  std::vector<Choice> choices() const;
  std::vector<std::string> menuItems() const;
  std::vector<std::string> keyboardKeys() const;
  std::vector<std::string> wrapTranscript(int font, int width) const;
  void drawReading();
  void drawCommands();
  void drawMenu();
  void drawHelp();
  void drawKeyboard();
  void hints(const char*, const char*, const char*, const char*);
};
#endif
