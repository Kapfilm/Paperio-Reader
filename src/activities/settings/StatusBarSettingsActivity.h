#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "activities/Activity.h"
#include "BookStatusBarSettings.h"
#include "util/ButtonNavigator.h"

// Reader status bar configuration activity
class StatusBarSettingsActivity final : public Activity {
 public:
  explicit StatusBarSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool overlayPanel = false)
      : Activity("StatusBarSettings", renderer, mappedInput), overlayPanel(overlayPanel) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  ButtonNavigator buttonNavigator;
  const bool overlayPanel;

  int selectedIndex = 0;
  BookStatusBarSettings values;
  bool perBook = false;

  void handleSelection();
};
