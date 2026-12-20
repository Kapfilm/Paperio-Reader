#pragma once
#include "TextAdventureLabels.h"

#if FREEINK_DEVICE_X4CLASSIC
#include <string>
#include <memory>
#include <map>
#include <vector>

#include "activities/Activity.h"
#include "activities/games/textadv/engine/ZMachine.h"
#include "CommandButtonPress.h"
#include "ExplorationMap.h"
#include "StoryArt.h"
#include "Zork2TravelPolicy.h"
#include "util/ButtonNavigator.h"

// Data-only story packages live on the SD card; the interpreter is released with
// the firmware. No code from a downloaded package is loaded as native firmware.
class TextAdventureActivity final : public Activity {
 public:
  TextAdventureActivity(GfxRenderer& renderer, MappedInputManager& input, std::string storyPath,
                        std::string title = "", std::string language = "en", std::string sleepView = "");
  ~TextAdventureActivity() override;
  const std::string& sleepStoryPath() const { return storyPath; }
  const std::string& sleepStoryTitle() const { return storyTitle; }
  const std::string& sleepStoryLanguage() const { return storyLanguage; }
  std::string quickSleepView() const;
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  void prepareFramebufferForCapture() override;
  bool shouldSkipPeriodicUpdate() const override { return true; }
  bool preventAutoSleep() override { return busy && screen == Screen::Reading; }
  bool onLongBack() override;
  // USB diagnostic: exercises the actual SD loader and first reply without
  // changing the screen or touching saved progress.
  static std::string checkInstalledPackage(GfxRenderer& renderer, MappedInputManager& input);

 private:
  enum class Screen { Reading, Commands, Menu, Help, Restart, Error, Keyboard, Map,
                      SaveSlots, RestoreSlots, SlotActions, SaveName, SlotConfirm, Settings };
  struct Choice { std::string label; std::string word; };
  struct Locale;
  std::unique_ptr<Locale> locale;
  textadv_ui::CommandLabels commandLabels;
  textadv::ZMachine machine;
  std::string storyPath, storyTitle, storyLanguage, savePath, sleepView;
  std::string transcript, draft, lastCommand, statusLeft, statusRight, notice, errorMessage;
  std::vector<std::string> words;
  textadv_ui::CommandLabels scopedLabels;
  std::vector<uint16_t> scopedObjectIds;
  std::vector<bool> scopedCarried;
  int actionPage = 0;
  int wordPage = 0;
  mutable int wordPageCount = 1;
  bool showLinks = false;
  bool rewardPending = false;
  bool descriptionSettingPending = false;
  int scoreBeforeCommand = 0;
  uint32_t rewardGeneration = 0;
  bool showCover = false, illustrations = true, cleanCover = false;
  storyart::Index art;
  uint8_t scene = 0, pendingScene = 0, fullscreen = 0;
  bool drawArt(uint8_t id, int top);
  Screen screen = Screen::Reading;
  textadv_ui::ExplorationMap exploration;
  Screen mapReturn = Screen::Commands;
  int mapSelected = 0, pendingDirection = -1;
  textadv_ui::zork2travel::State pendingMapState;
  uint32_t observedRestartGeneration = 0;
  void openMap(Screen from);
  bool mapZoomed = true;
  bool hasZorkAtlas() const;
  void moveMapSelection(int delta);
  void changeMapArea(int delta);
  void drawMap(bool tabs = false);
  void drawLegacyMap(bool tabs);
  ButtonNavigator navigator;
  textadv_ui::CommandButtonPress commandConfirm, commandBack;
  int selected = 0, category = 0, page = 0, pageCount = 1, helpPage = 0;
  int keyboardRow = 0, keyboardColumn = 0;
  bool keyboardRussian = false, loaded = false, busy = false, saveFailed = false;
  bool jumpToReply = true, processingShown = false;
  bool progressBlocked = false;
  struct SaveSlot { unsigned id; std::string name; uint64_t timestamp; bool legacy; };
  std::vector<SaveSlot> saveSlots;
  unsigned activeSaveSlot = 0;
  bool savingSlots = false, renamingSlot = false, deletingSlot = false, namingSlot = false;
  std::string saveName;
  Screen keyboardReturn = Screen::Commands;
  size_t replyStart = 0;
  unsigned long processingSince = 0;

  bool loadStory();
  bool saveProgress(bool manual = false, int slot = -1, const std::string& name = "", uint64_t timestamp = 0);
  bool restoreProgress(bool manual = false, int slot = -1);
  void openSaveSlots(bool saving);
  void activateSaveSlot();
  void finishSlotName();
  std::string defaultSaveName() const;
  std::string& keyboardText();
  void advance();
  void sendCommand(std::string command);
  void acceptOutput();
  void updateWords(bool rebuildFromHistory = false);
  void openKeyboard();
  void activateMenu();
  void openSettings();
  void setDescriptionMode(bool full);
  void activateCommand();
  void keyboardInput();
  int actionPageCount() const;
  std::vector<Choice> choices() const;
  std::vector<std::string> menuItems() const;
  std::vector<std::string> keyboardKeys() const;
  void drawFrame();
  void drawReading();
  void drawCommands();
  void drawMenu();
  void drawHelp();
  void drawKeyboard();
  void hints(const char*, const char*, const char*, const char*);
};
#endif
