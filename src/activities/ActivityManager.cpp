#include "ActivityManager.h"

#include <Arduino.h>
#include <HalClock.h>
#if PAPERIO_X4_DISPLAY_TRACE
#include <HalStorage.h>
#include <cstdio>
#endif
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <Logging.h>
#include <esp_heap_caps.h>
#include <esp_system.h>

#include <algorithm>

#include "CrossPointState.h"
#include "OpdsServerStore.h"
#include "SdCardFontGlobals.h"
#include "UiFonts.h"
#include "boot_sleep/BootActivity.h"
#include "boot_sleep/SleepActivity.h"
#include "browser/OpdsBookBrowserActivity.h"
#include "games/GamesMenuActivity.h"
#if !FREEINK_DEVICE_X4CLASSIC
#include "games/sudoku/SudokuGameActivity.h"
#endif
#if !FREEINK_DEVICE_X4CLASSIC
#include "games/sokoban/SokobanGameActivity.h"
#endif
#include "games/kakuro/KakuroGameActivity.h"
#if !FREEINK_DEVICE_X4CLASSIC
#include "games/hangman/HangmanGameActivity.h"
#endif
#include "games/fifteen/FifteenGameActivity.h"
#if !FREEINK_DEVICE_X4CLASSIC
#include "games/pegsolitaire/PegSolitaireActivity.h"
#endif
#if !FREEINK_DEVICE_X4CLASSIC
#include "games/delve/DelveGameActivity.h"
#endif
#if !FREEINK_DEVICE_X4CLASSIC
#include "games/lamplighter/LamplighterActivity.h"
#endif
#if !FREEINK_DEVICE_X4CLASSIC
#include "games/casefiles/CaseFilesActivity.h"
#endif
#if FREEINK_DEVICE_X4CLASSIC
#include "games/textadv/TextAdventureActivity.h"
#include "games/apps/LuaGameActivity.h"
#endif
#include "home/FileBrowserActivity.h"
#include "home/GlobalBookmarksActivity.h"
#include "home/HomeActivity.h"
#include "home/RecentBooksActivity.h"
#include "network/BootHealth.h"
#include "network/CrossPointWebServerActivity.h"
#include "network/SerialTransferActivity.h"
#include "reader/KOReaderSyncActivity.h"
#include "reader/ReaderActivity.h"
#include "settings/ClockSettingsActivity.h"
#include "settings/KOReaderSettingsActivity.h"
#include "settings/OpdsServerListActivity.h"
#include "settings/SettingsActivity.h"
#include "util/FullScreenMessageActivity.h"
#include "weather/WeatherActivity.h"

#ifndef DEBUG_MEMORY_CONSUMPTION
#define DEBUG_MEMORY_CONSUMPTION 0
#endif

namespace {
bool shouldUseDarkModeFor(Activity* activity) {
  if (SETTINGS.darkMode == CrossPointSettings::DARK_MODE_OFF) return false;
  if (SETTINGS.darkMode == CrossPointSettings::DARK_MODE_EVERYWHERE) return true;
  return activity && activity->isReaderActivity();
}
}  // namespace

void ActivityManager::begin() {
  // Create FreeRTOS objects here rather than in the constructor: ActivityManager
  // is a global, and its constructor runs before the scheduler starts. Calling
  // xSemaphoreCreateMutex() that early corrupts the TLSF heap metadata.
  renderingMutex = xSemaphoreCreateMutex();
  assert(renderingMutex != nullptr && "Failed to create rendering mutex");

  // 10 KB: the render task runs the firmware's deepest call chains — page build/parse, CSS
  // resolve, image decode (JPEG/PNG) + dither — and its stack abuts the heap top, so an
  // overflow spills into the heap and surfaces as a corruption assert elsewhere (see the
  // documented hazard in EpubReaderActivity). Field high-water dipped to ~1.7 KB free of the
  // former 8 KB on a parse-on-render-task pass; +2 KB restores a safer margin. renderTaskLoop()
  // also warns (RENDER_STACK_WARN_BYTES) if the live margin ever gets thin again.
  xTaskCreate(&renderTaskTrampoline, "ActivityManagerRender",
              10240,             // Stack size (bytes)
              this,              // Parameters
              1,                 // Priority
              &renderTaskHandle  // Task handle
  );
  assert(renderTaskHandle != nullptr && "Failed to create render task");
}

#if DEBUG_MEMORY_CONSUMPTION
static void logActivityStackState(const char* stage, Activity* currentActivity, size_t stackSize) {
  const uint32_t freeHeap = esp_get_free_heap_size();
  const uint32_t contigHeap = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
  LOG_DBG("ACT", "%s: current=%s stackSize=%zu free=%lu contig=%lu", stage,
          currentActivity ? currentActivity->getName().c_str() : "<none>", stackSize, freeHeap, contigHeap);
}
#else
static inline void logActivityStackState(const char*, Activity*, size_t) {}
#endif

void ActivityManager::renderTaskTrampoline(void* param) {
  auto* self = static_cast<ActivityManager*>(param);
  self->renderTaskLoop();
}

void ActivityManager::renderTaskLoop() {
#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
  // The kernel's CONFIG_FREERTOS_WATCHPOINT_END_OF_STACK is OFF in the precompiled
  // arduino-esp32 IDF libs and can't be flipped without rebuilding IDF. The canary
  // (configCHECK_FOR_STACK_OVERFLOW==2) IS on but only fires at a context switch —
  // too late here, because a deep render excursion spills into the heap and the next
  // synchronous free trips multi_heap poisoning before any yield. Install the
  // end-of-stack hardware watchpoint ourselves on THIS task so an overflow faults at
  // the exact instruction that writes past the stack limit, yielding a backtrace at
  // the offending frame. Single-core C3: one set persists (the kernel does not re-arm
  // watchpoints on context switch when the Kconfig option is off), and the watched
  // address belongs only to this task's stack, so other tasks can't false-trigger it.
  vPortSetStackWatchpoint(pxTaskGetStackStart(nullptr));
#endif
  while (true) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    // Acquire the lock before reading currentActivity to avoid a TOCTOU race
    // where the main task deletes the activity between the null-check and render().
    RenderLock lock;
    if (currentActivity) {
      HalPowerManager::Lock powerLock;  // Ensure we don't go into low-power mode while rendering
      if (applyUiTextSize(renderer, SETTINGS.uiTextSize, SETTINGS.uiFontStyle == 1)) {
        UITheme::getInstance().reload();
        UITheme::getInstance().getMutableTheme().invalidateFrameCache();
        renderer.setNextDisplayRefreshMode(HalDisplay::HALF_REFRESH);
      }
      renderer.setDarkMode(shouldUseDarkModeFor(currentActivity.get()));
      // Publish "a pass is in flight" from INSIDE the lock, so a transition holding the mutex
      // can read it as proof that no pass can begin behind its back. It stays set across the
      // window where render() drops the mutex (renderContents' pre-waveform unlock), which is
      // exactly the window a plain RenderLock cannot see — see RenderLock(ExclusiveActivityAccess).
      renderPassActive.store(true, std::memory_order_release);
      const bool healthScreen = currentActivity->getName() != "Boot" && currentActivity->getName() != "Sleep" &&
                                currentActivity->getName() != "SdFirmwareUpdate";
#if PAPERIO_X4_DISPLAY_TRACE
      const std::string traceActivity = currentActivity->getName();
      const uint32_t traceStarted = millis();
      const uint32_t traceActivations = renderer.getActivationCounter();
#endif
      currentActivity->render(std::move(lock));
#if PAPERIO_X4_DISPLAY_TRACE
      // Still inside renderPassActive: transitions cannot destroy this activity.
      // Drain only on the render task before touching the SD/SPI bus for the log.
      if (gpio.deviceIsX4()) {
        if (renderer.isRefreshPending()) renderer.completeDisplay();
        static unsigned traceRecords = 0;
        static bool traceFileStarted = false;
        if (traceRecords < 200) {
          ++traceRecords;
          const bool first = !traceFileStarted;
          HalFile trace = Storage.open("/paperio-x4-display.log",
              O_WRONLY | O_CREAT | (first ? O_TRUNC : O_APPEND));
          if (trace) {
            if (first) {
              trace.print("# firmware=" CROSSPOINT_VERSION "\n");
              trace.print("time_ms,elapsed_ms,activity,requested,activation_hex,activation_count,activation_delta,secondary,inverted\n");
            }
            char row[224];
            const uint32_t count = renderer.getActivationCounter();
            const int length = snprintf(row, sizeof(row), "%lu,%lu,%s,%u,0x%02X,%lu,%lu,%u,%u\n",
                static_cast<unsigned long>(millis()), static_cast<unsigned long>(millis() - traceStarted),
                traceActivity.c_str(), static_cast<unsigned>(renderer.getLastRefreshMode()),
                static_cast<unsigned>(renderer.getLastActivationByte()), static_cast<unsigned long>(count),
                static_cast<unsigned long>(count - traceActivations), renderer.hasSecondaryBuffer() ? 1u : 0u,
                renderer.isDarkMode() ? 1u : 0u);
            if (length > 0 && length < static_cast<int>(sizeof(row))) trace.write(row, length);
            trace.close();
            traceFileStarted = true;
          }
        }
      }
#endif
      if (healthScreen) boot_health::rendered();
      // Cleared unconditionally on every exit path of render(): the call cannot throw
      // (-fno-exceptions) and every `return` inside it lands here.
      renderPassActive.store(false, std::memory_order_release);
      // Always-on guard (cheap; one read): warn once if the render task's stack high-water gets
      // dangerously thin. The render task's stack abuts the heap top — an overflow spills into
      // the heap and shows up as an unrelated corruption assert. Tracks the running minimum so
      // it only logs when a new low crosses the threshold (no per-pass spam). uxTaskGetStack...
      // returns bytes on the C3 (StackType_t == uint8_t).
      {
        static constexpr unsigned RENDER_STACK_WARN_BYTES = 1536;
        static unsigned lowestRenderStackFree = UINT_MAX;
        const unsigned stackFree = static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr));
        if (stackFree < lowestRenderStackFree) {
          lowestRenderStackFree = stackFree;
          if (stackFree < RENDER_STACK_WARN_BYTES) {
            LOG_ERR("MEM", "Render task stack LOW: %u bytes free (new min) — stack-into-heap overflow risk", stackFree);
          }
        }
      }
#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
      // Render runs the deepest call chains in the firmware (page build + image
      // decode + dither) on this task's fixed 8 KB stack, which is heap-allocated
      // at the top of RAM abutting the heap's top block. If a render pass overflows
      // it spills downward into that block, surfacing later as a lazy multi_heap
      // poisoning assert on an unrelated free (e.g. a JPEG cleanup). The high-water
      // mark is the MINIMUM free stack ever seen by this task, so sampling it right
      // after render() returns captures the deepest excursion of the pass just run.
      // bytes (StackType_t == uint8_t on the C3). Approaching 0 ⇒ overflow.
      // Emit the stack high-water on its own line BEFORE the heap walk: if the
      // corruption is a stack-into-heap spill, heap_caps_check_integrity_all() can
      // itself fault while chasing trampled TLSF pointers (see the warning on
      // checkHeapIntegrity in EpubReaderActivity), which would swallow this number.
      const unsigned stackFreeBytes = static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr));
      LOG_INF("MEM", "Render pass done [%s]: stack high-water=%u bytes free (min ever)",
              currentActivity->getName().c_str(), stackFreeBytes);
      if (!heap_caps_check_integrity_all(/*print_errors=*/true)) {
        LOG_ERR("MEM", "HEAP CORRUPT immediately after render pass <-- the render task is the writer");
      }
#endif
    }
    // Notify any task blocked in requestUpdateAndWait() that the render is done.
    TaskHandle_t waiter = nullptr;
    taskENTER_CRITICAL(&waitingTaskMux);
    waiter = waitingTaskHandle;
    waitingTaskHandle = nullptr;
    taskEXIT_CRITICAL(&waitingTaskMux);
    if (waiter) {
      xTaskNotify(waiter, 1, eIncrement);
    }
  }
}

void ActivityManager::loop() {
  // Drain leftover input after an activity transition so that the button press/release
  // used to leave one activity cannot bleed into the next.  We consume events until
  // every button is released and no press/release edges remain.
  if (drainInput) {
    if (mappedInput.wasAnyPressed() || mappedInput.wasAnyReleased() ||
        mappedInput.isPressed(MappedInputManager::Button::Back) ||
        mappedInput.isPressed(MappedInputManager::Button::Confirm) ||
        mappedInput.isPressed(MappedInputManager::Button::Left) ||
        mappedInput.isPressed(MappedInputManager::Button::Right) ||
        mappedInput.isPressed(MappedInputManager::Button::Up) ||
        mappedInput.isPressed(MappedInputManager::Button::Down)) {
      // Still have pending input — skip the activity loop but continue with
      // the rest (pending-action processing, render flushing) so that
      // transitions and screen updates are not delayed.
    } else {
      drainInput = false;
    }
  }

  // A requested transition (especially sleep) must not run one more reader tick:
  // it could turn the page or start background work after the user stopped reading.
  if (!drainInput && currentActivity && pendingAction == PendingAction::None) {
    // Note: do not hold a lock here, the loop() method must be responsible for acquire one if needed
    currentActivity->loop();
  }

  if (SETTINGS.useClock && HalClock::isSynced()) {
    time_t now = HalClock::now();
    if (now > 0) {
      static time_t lastMinute = -1;
      time_t minute = now / 60;
      if (minute != lastMinute) {
        lastMinute = minute;
        if (!currentActivity || !currentActivity->shouldSkipPeriodicUpdate()) {
          requestUpdate();
        }
      }
    }
  }

  while (pendingAction != PendingAction::None) {
    if (pendingAction == PendingAction::Pop) {
      // Exclusive: this branch destroys currentActivity, so it must also outwait an
      // in-flight render pass, not just the mutex.
      RenderLock lock{RenderLock::ExclusiveActivityAccess{}};

      if (!currentActivity) {
        // Should never happen in practice
        LOG_ERR("ACT", "Pop set but currentActivity is null; ignoring pop request");
        pendingAction = PendingAction::None;
        continue;
      }

      const bool exitingReader = currentActivity->isReaderActivity();
      ActivityResult pendingResult = std::move(currentActivity->result);

      // Destroy the current activity
      exitActivity(lock);
      pendingAction = PendingAction::None;

      if (stackActivities.empty()) {
        LOG_DBG("ACT", "No more activities on stack, returning from child");
        if (exitingReader) {
          unloadSdFontIfLoaded();
        }
        lock.unlock();  // returnFromChild may acquire its own lock via replaceActivity
        returnFromChild();
        continue;  // Will launch the target activity immediately

      } else {
        currentActivity = std::move(stackActivities.back());
        stackActivities.pop_back();
        if (exitingReader && !currentActivity->isReaderActivity()) {
          unloadSdFontIfLoaded();
        }
        LOG_DBG("ACT", "Popped from activity stack, new size = %zu", stackActivities.size());
        // Handle result if necessary
        if (currentActivity->resultHandler) {
          LOG_DBG("ACT", "Handling result for popped activity");

          // Move it here to avoid the case where handler calling another startActivityForResult()
          auto handler = std::move(currentActivity->resultHandler);
          currentActivity->resultHandler = nullptr;
          lock.unlock();  // Handler may acquire its own lock
          handler(pendingResult);
        }

        // Arm input drain so the button that triggered the pop doesn't bleed into the
        // restored activity (or into a new activity the handler just pushed).
        drainInput = true;
        buttonEvents.drain();

        // Request an update to ensure the popped activity gets re-rendered
        if (pendingAction == PendingAction::None) {
          requestUpdate();
        }

        // Handler may request another pending action, we will handle it in the next loop iteration
        continue;
      }

    } else if (pendingActivity) {
      // Current activity has requested a new activity to be launched
      // Exclusive: the Replace path destroys currentActivity (and the Push path hands it to the
      // stack while the render task may still hold a pointer to it), so both need the render
      // pass to have finished, not merely the mutex to be free.
      RenderLock lock{RenderLock::ExclusiveActivityAccess{}};

      const bool enteringReader = pendingActivity->isReaderActivity();
      const bool exitingReader = currentActivity && currentActivity->isReaderActivity();
      const bool shouldUnloadSdFont = exitingReader && !enteringReader;

      if (pendingAction == PendingAction::Replace) {
#if DEBUG_MEMORY_CONSUMPTION
        logActivityStackState("replace_before", currentActivity.get(), stackActivities.size());
#endif
        // Destroy the current activity
        exitActivity(lock);
        // Clear the stack
        while (!stackActivities.empty()) {
          stackActivities.back()->onExit();
          stackActivities.pop_back();
        }
        if (shouldUnloadSdFont) {
          unloadSdFontIfLoaded();
        }
#if DEBUG_MEMORY_CONSUMPTION
        logActivityStackState("replace_after_clear", nullptr, stackActivities.size());
#endif
      } else if (pendingAction == PendingAction::Push) {
#if DEBUG_MEMORY_CONSUMPTION
        logActivityStackState("push_before", currentActivity.get(), stackActivities.size());
#endif
        // Move current activity to stack
        stackActivities.push_back(std::move(currentActivity));
#if DEBUG_MEMORY_CONSUMPTION
        LOG_DBG("ACT", "Pushed to activity stack, new size = %zu", stackActivities.size());
        logActivityStackState("push_after", currentActivity.get(), stackActivities.size());
#else
        LOG_DBG("ACT", "Pushed to activity stack, new size = %zu", stackActivities.size());
#endif
      }
      pendingAction = PendingAction::None;
      currentActivity = std::move(pendingActivity);

      renderer.setDarkMode(shouldUseDarkModeFor(currentActivity.get()));
      lock.unlock();  // onEnter may acquire its own lock
      currentActivity->onEnter();

      // Arm input drain so the button that triggered the transition doesn't bleed
      // into the new activity.
      drainInput = true;
      buttonEvents.drain();

      // onEnter may request another pending action, we will handle it in the next loop iteration
      continue;
    }
  }

  if (requestedUpdate.exchange(false, std::memory_order_acq_rel)) {
    // Using direct notification to signal the render task to update
    // Increment counter so multiple rapid calls won't be lost
    if (renderTaskHandle) {
      xTaskNotify(renderTaskHandle, 1, eIncrement);
    }
  }
}

void ActivityManager::exitActivity(const RenderLock& lock) {
  // Note: lock must be held by the caller
  if (currentActivity) {
    currentActivity->onExit();
    currentActivity.reset();
  }
}

void ActivityManager::replaceActivity(std::unique_ptr<Activity>&& newActivity) {
  // Note: no lock here, this is usually called by loop() and we may run into deadlock
  if (currentActivity) {
    // Defer launch if we're currently in an activity, to avoid deleting the current activity
    // leading to the "delete this" problem
#if DEBUG_MEMORY_CONSUMPTION
    LOG_DBG("ACT", "replaceActivity requested: current=%s stackSize=%zu", currentActivity->getName().c_str(),
            stackActivities.size());
#endif
    pendingActivity = std::move(newActivity);
    pendingAction = PendingAction::Replace;
  } else {
    // No current activity, safe to launch immediately
    currentActivity = std::move(newActivity);
    currentActivity->onEnter();
  }
}

void ActivityManager::goToFileTransfer() {
  replaceActivity(std::make_unique<CrossPointWebServerActivity>(renderer, mappedInput));
}

void ActivityManager::goToSerialTransfer(bool resumeSerial) {
  replaceActivity(std::make_unique<SerialTransferActivity>(renderer, mappedInput, resumeSerial));
}

void ActivityManager::goToSettings() { replaceActivity(std::make_unique<SettingsActivity>(renderer, mappedInput)); }

void ActivityManager::goToGames() { replaceActivity(std::make_unique<GamesMenuActivity>(renderer, mappedInput)); }

void ActivityManager::goToClockSettings() {
  replaceActivity(std::make_unique<ClockSettingsActivity>(renderer, mappedInput));
}

void ActivityManager::goToKOReaderSettings() {
  replaceActivity(std::make_unique<KOReaderSettingsActivity>(renderer, mappedInput));
}

void ActivityManager::goToFileBrowser(std::string path, std::string focusName) {
  replaceActivity(std::make_unique<FileBrowserActivity>(renderer, mappedInput, std::move(path), std::move(focusName)));
}

void ActivityManager::goToRecentBooks(int focusIndex) {
  replaceActivity(std::make_unique<RecentBooksActivity>(renderer, mappedInput, focusIndex));
}

void ActivityManager::goToGlobalBookmarks() { goToGlobalBookmarks({}); }

void ActivityManager::goToGlobalBookmarks(ReturnHint hint) {
  hasReturnHint = false;
  replaceActivity(std::make_unique<GlobalBookmarksActivity>(renderer, mappedInput, std::move(hint)));
}

void ActivityManager::goToBrowser() {
  const auto& servers = OPDS_STORE.getServers();
  // Skip the server picker when there's only one server configured
  if (servers.size() == 1) {
    replaceActivity(std::make_unique<OpdsBookBrowserActivity>(renderer, mappedInput, servers[0]));
  } else {
    replaceActivity(std::make_unique<OpdsServerListActivity>(renderer, mappedInput, true));
  }
}

void ActivityManager::goToBrowserWithSearch(std::string query) {
  const auto& servers = OPDS_STORE.getServers();
  if (servers.size() == 1) {
    replaceActivity(std::make_unique<OpdsBookBrowserActivity>(renderer, mappedInput, servers[0], std::move(query)));
  } else {
    replaceActivity(std::make_unique<OpdsServerListActivity>(renderer, mappedInput, true, std::move(query)));
  }
}

void ActivityManager::goToReader(std::string path) {
  RenderLock lock;
  ensureSdFontLoadedForPath(path.c_str());
  replaceActivity(std::make_unique<ReaderActivity>(renderer, mappedInput, std::move(path)));
}

void ActivityManager::goToKOReaderSync() {
  const auto& sync = APP_STATE.koReaderSyncSession;
  if (!sync.active || sync.epubPath.empty()) {
    LOG_ERR("ACT", "Cannot launch KOReader sync without an active EPUB handoff");
    goHome();
    return;
  }

  replaceActivity(std::make_unique<KOReaderSyncActivity>(renderer, mappedInput, sync.epubPath, sync.spineIndex,
                                                         sync.page, sync.totalPagesInSpine, sync.paragraphIndex,
                                                         sync.hasParagraphIndex, sync.xhtmlSeekHint, sync.intent));
}

void ActivityManager::replaceWithReader(std::string path, ReturnHint hint) {
  returnHint = std::move(hint);
  hasReturnHint = true;
  RenderLock lock;
  ensureSdFontLoadedForPath(path.c_str());
  replaceActivity(std::make_unique<ReaderActivity>(renderer, mappedInput, std::move(path)));
}

void ActivityManager::replaceWithFileBrowser(std::string path, ReturnHint hint, std::string focusName) {
  returnHint = std::move(hint);
  hasReturnHint = true;
  replaceActivity(std::make_unique<FileBrowserActivity>(renderer, mappedInput, std::move(path), std::move(focusName)));
}

void ActivityManager::replaceWithRecentBooks(ReturnHint hint) {
  returnHint = std::move(hint);
  hasReturnHint = true;
  replaceActivity(std::make_unique<RecentBooksActivity>(renderer, mappedInput, -1));
}

void ActivityManager::returnFromChild() {
  if (!hasReturnHint) {
    goHome();
    return;
  }
  ReturnHint hint = std::move(returnHint);
  returnHint = {};
  hasReturnHint = false;

  switch (hint.target) {
    case ReturnTo::FileBrowser:
      goToFileBrowser(std::move(hint.path), std::move(hint.selectName));
      break;
    case ReturnTo::RecentBooks:
      goToRecentBooks(hint.selectIndex);
      break;
    case ReturnTo::GlobalBookmarks:
      goToGlobalBookmarks(std::move(hint));
      break;
    case ReturnTo::Home:
    default:
      goHome(std::move(hint.selectName), hint.selectIndex);
      break;
  }
}

void ActivityManager::goToSleep(bool fromTimeout) {
  replaceActivity(std::make_unique<SleepActivity>(renderer, mappedInput, fromTimeout));
  loop();  // Important: sleep screen must be rendered immediately, the caller will go to sleep right after this returns
}

void ActivityManager::goToBoot() { replaceActivity(std::make_unique<BootActivity>(renderer, mappedInput)); }

void ActivityManager::goToFullScreenMessage(std::string message, EpdFontFamily::Style style) {
  replaceActivity(std::make_unique<FullScreenMessageActivity>(renderer, mappedInput, std::move(message), style));
}

void ActivityManager::goToWeather() { replaceActivity(std::make_unique<WeatherActivity>(renderer, mappedInput)); }

void ActivityManager::goHome(std::string focusBookPath, int focusSelectorIndex) {
  hasReturnHint = false;
  replaceActivity(std::make_unique<HomeActivity>(renderer, mappedInput, std::move(focusBookPath), focusSelectorIndex));
}

HomeSleepState ActivityManager::captureHomeForQuickSleep() const {
  RenderLock lock;
  if (!currentActivity || currentActivity->getName() != "Home") return {};
  return static_cast<const HomeActivity&>(*currentActivity).getSleepState();
}

void ActivityManager::resumeHomeFromQuickSleep(const HomeSleepState& state) {
  hasReturnHint = false;
  replaceActivity(std::make_unique<HomeActivity>(renderer, mappedInput, state));
}

GameSleepState ActivityManager::captureGameForQuickSleep() const {
  RenderLock lock;
  if (!currentActivity) return {};
  GameSleepState state;
  state.activity = currentActivity->getName();
#if FREEINK_DEVICE_X4CLASSIC
  if(state.activity=="LuaGame"){
    const auto& game=static_cast<const LuaGameActivity&>(*currentActivity);
    state.path=game.sleepAppPath();state.title=game.sleepAppTitle();state.language=game.sleepAppLanguage();
  }
  if(state.activity=="TextAdventure") {
    const auto& game=static_cast<const TextAdventureActivity&>(*currentActivity);
    state.path=game.sleepStoryPath();state.title=game.sleepStoryTitle();state.language=game.sleepStoryLanguage();
    state.payload=game.quickSleepView();
  }
#endif
#if !FREEINK_DEVICE_X4CLASSIC
  if(state.activity=="Sokoban")state.payload=static_cast<const SokobanGameActivity&>(*currentActivity).quickSleepSnapshot();
#endif
#if !FREEINK_DEVICE_X4CLASSIC
  if(state.activity=="Fifteen")state.option=static_cast<const FifteenGameActivity&>(*currentActivity).sleepControlMode();
#endif
  return state.valid()?state:GameSleepState{};
}

bool ActivityManager::resumeGameFromQuickSleep(const GameSleepState& state) {
  if(!state.valid())return false;
  hasReturnHint=false;
#if !FREEINK_DEVICE_X4CLASSIC
  if(state.activity=="Sudoku")replaceActivity(std::make_unique<SudokuGameActivity>(renderer,mappedInput,SudokuBoard::Difficulty::Easy,true));
  else if(state.activity=="Sokoban")replaceActivity(std::make_unique<SokobanGameActivity>(renderer,mappedInput,state.payload));
#else
  if(state.activity=="Sudoku" || state.activity=="Sokoban" || state.activity=="Hangman"){
    const std::string id=state.activity=="Sudoku"?"sudoku":state.activity=="Sokoban"?"sokoban":"hangman";
    const std::string title=state.activity=="Sudoku"?"Судоку":state.activity=="Sokoban"?"Сокобан":"Виселица";
    const auto path="/games/apps/"+id+".pga";
    if(Storage.exists(path.c_str()))replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInput,path,title,"ru",true,state.activity=="Sokoban"?state.payload:std::string()));
    else goToGames();
  }
#endif
#if FREEINK_DEVICE_X4CLASSIC
  else if(state.activity=="Kakuro"){
    if(Storage.exists("/games/apps/kakuro.pga"))replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInput,"/games/apps/kakuro.pga","Какуро","ru",true));
    else goToGames();
  }
#else
  else if(state.activity=="Kakuro")replaceActivity(std::make_unique<KakuroGameActivity>(renderer,mappedInput,KakuroBoard::Difficulty::Easy,true));
#endif
#if !FREEINK_DEVICE_X4CLASSIC
  else if(state.activity=="Hangman")replaceActivity(std::make_unique<HangmanGameActivity>(renderer,mappedInput,true));
#endif
#if !FREEINK_DEVICE_X4CLASSIC
  else if(state.activity=="Fifteen")replaceActivity(std::make_unique<FifteenGameActivity>(renderer,mappedInput,static_cast<FifteenControlMode>(state.option),false));
#endif
#if FREEINK_DEVICE_X4CLASSIC
  else if(state.activity=="Fifteen"){
    if(Storage.exists("/games/apps/fifteen.pga"))replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInput,"/games/apps/fifteen.pga","Пятнашки","ru",true));
    else goToGames();
  }
  else if(state.activity=="PegSolitaire"){
    if(Storage.exists("/games/apps/yoga.pga"))replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInput,"/games/apps/yoga.pga","Йога","ru",true));
    else goToGames();
  }
#else
  else if(state.activity=="PegSolitaire")replaceActivity(std::make_unique<PegSolitaireActivity>(renderer,mappedInput,true));
#endif
#if FREEINK_DEVICE_X4CLASSIC
  else if(state.activity=="Delve"){
    if(Storage.exists("/games/apps/delve.pga"))replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInput,"/games/apps/delve.pga","Delve","ru",true));
    else goToGames();
  }
#else
  else if(state.activity=="Delve")replaceActivity(std::make_unique<DelveGameActivity>(renderer,mappedInput,true));
#endif
#if FREEINK_DEVICE_X4CLASSIC
  else if(state.activity=="Lamplighter"){
    if(Storage.exists("/games/apps/lamplighter.pga"))replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInput,"/games/apps/lamplighter.pga","Электросеть","ru",true));
    else goToGames();
  }
#else
  else if(state.activity=="Lamplighter")replaceActivity(std::make_unique<LamplighterActivity>(renderer,mappedInput,true));
#endif
#if FREEINK_DEVICE_X4CLASSIC
  else if(state.activity=="CaseFiles"){
    if(Storage.exists("/games/apps/casefiles.pga"))replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInput,"/games/apps/casefiles.pga","Дело №","ru",true));
    else goToGames();
  }
#else
  else if(state.activity=="CaseFiles")replaceActivity(std::make_unique<CaseFilesActivity>(renderer,mappedInput));
#endif
#if FREEINK_DEVICE_X4CLASSIC
  else if(state.activity=="LuaGame")replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInput,state.path,state.title,state.language,true));
  else if(state.activity=="TextAdventure")replaceActivity(std::make_unique<TextAdventureActivity>(renderer,mappedInput,state.path,state.title,state.language,state.payload));
#endif
  else return false;
  return true;
}

void ActivityManager::pushActivity(std::unique_ptr<Activity>&& activity) {
  if (pendingActivity) {
    // Should never happen in practice
    LOG_ERR("ACT", "pendingActivity while pushActivity is not expected");
    pendingActivity.reset();
  }
#if DEBUG_MEMORY_CONSUMPTION
  LOG_DBG("ACT", "pushActivity requested: current=%s stackSize=%zu",
          currentActivity ? currentActivity->getName().c_str() : "<none>", stackActivities.size());
#endif
  pendingActivity = std::move(activity);
  pendingAction = PendingAction::Push;
}

void ActivityManager::popActivity() {
  if (pendingActivity) {
    // Should never happen in practice
    LOG_ERR("ACT", "pendingActivity while popActivity is not expected");
    pendingActivity.reset();
  }
  pendingAction = PendingAction::Pop;
}

bool ActivityManager::preventAutoSleep() const { return currentActivity && currentActivity->preventAutoSleep(); }

bool ActivityManager::isReaderActivity() const {
  if (currentActivity && currentActivity->isReaderActivity()) return true;
  return std::any_of(stackActivities.begin(), stackActivities.end(),
                     [](const auto& activity) { return activity->isReaderActivity(); });
}

bool ActivityManager::skipLoopDelay() const { return currentActivity && currentActivity->skipLoopDelay(); }

bool ActivityManager::currentOwnsStorageForUsbDrive() const {
  return currentActivity && currentActivity->ownsStorageForUsbDrive();
}

bool ActivityManager::currentOwnsSerialInput() const { return currentActivity && currentActivity->ownsSerialInput(); }

void ActivityManager::prepareFramebufferForCapture() {
  if (currentActivity) {
    currentActivity->prepareFramebufferForCapture();
  }
}

void ActivityManager::dispatchButtonAction(const CrossPointSettings::BUTTON_ACTION action) {
  if (currentActivity && currentActivity->isReaderActivity()) {
    currentActivity->onButtonAction(action);
  }
}

bool ActivityManager::hasFastBackExit() const {
  return currentActivity && !drainInput && pendingAction == PendingAction::None && currentActivity->hasFastBackExit();
}

bool ActivityManager::handleLongBack() {
  return currentActivity && !drainInput && pendingAction == PendingAction::None && currentActivity->onLongBack();
}

void ActivityManager::requestUpdate(bool immediate) {
  if (immediate) {
    if (renderTaskHandle) {
      xTaskNotify(renderTaskHandle, 1, eIncrement);
    }
  } else {
    // Deferring the update until current loop is finished
    // This is to avoid multiple updates being requested in the same loop
    requestedUpdate.store(true, std::memory_order_release);
  }
}
void ActivityManager::requestUpdateAndWait() {
  if (!renderTaskHandle) {
    return;
  }

  // Atomic section to perform checks
  taskENTER_CRITICAL(&waitingTaskMux);
  auto currTaskHandler = xTaskGetCurrentTaskHandle();
  auto mutexHolder = xSemaphoreGetMutexHolder(renderingMutex);
  bool isRenderTask = (currTaskHandler == renderTaskHandle);
  bool alreadyWaiting = (waitingTaskHandle != nullptr);
  bool holdingRenderLock = (mutexHolder == currTaskHandler);
  if (!alreadyWaiting && !isRenderTask && !holdingRenderLock) {
    waitingTaskHandle = currTaskHandler;
  }
  taskEXIT_CRITICAL(&waitingTaskMux);

  // Render task cannot call requestUpdateAndWait() or it will cause a deadlock
  assert(!isRenderTask && "Render task cannot call requestUpdateAndWait()");

  // There should never be the case where 2 tasks are waiting for a render at the same time
  assert(!alreadyWaiting && "Already waiting for a render to complete");

  // Cannot call while holding RenderLock or it will cause a deadlock
  assert(!holdingRenderLock && "Cannot call requestUpdateAndWait() while holding RenderLock");

  xTaskNotify(renderTaskHandle, 1, eIncrement);
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}

bool ActivityManager::isUpdateSuperseded() const {
  // Requested on the loop task but not yet converted into a task notification (that happens
  // at the end of ActivityManager::loop()).
  if (requestedUpdate) {
    return true;
  }
  if (!renderTaskHandle) {
    return false;
  }
  // renderTaskLoop() takes its wake-up with ulTaskNotifyTake(pdTRUE, ...), which zeroes the
  // notification value before render() is entered. Anything counted here was therefore posted
  // by a requestUpdate() that landed *during* the current render. Clearing no bits (mask 0)
  // makes this a pure read.
  return ulTaskNotifyValueClear(renderTaskHandle, 0) > 0;
}

// RenderLock

RenderLock::RenderLock() {
  xSemaphoreTake(activityManager.renderingMutex, portMAX_DELAY);
  isLocked = true;
}

RenderLock::RenderLock([[maybe_unused]] Activity&) {
  xSemaphoreTake(activityManager.renderingMutex, portMAX_DELAY);
  isLocked = true;
}

RenderLock::RenderLock(ExclusiveActivityAccess) {
  // This waits for the render task to leave render(). Called FROM the render task it would wait
  // on itself forever, so state the invariant rather than leaving a future misuse to present as
  // an unexplained freeze — which is the exact class of bug this constructor exists to remove.
  assert(xTaskGetCurrentTaskHandle() != activityManager.renderTaskHandle &&
         "RenderLock(ExclusiveActivityAccess) must not be taken on the render task");

  // See the header for why the mutex alone is not enough. Take it, and only keep it if no
  // render pass is in flight; otherwise hand it straight back so the render task can finish.
  constexpr TickType_t RETRY_DELAY_TICKS = 1;
  constexpr unsigned long SLOW_WAIT_WARN_MS = 5000;
  const unsigned long start = millis();
  bool warned = false;
  bool waited = false;
  while (true) {
    xSemaphoreTake(activityManager.renderingMutex, portMAX_DELAY);
    if (!activityManager.renderPassActive.load(std::memory_order_acquire)) {
      isLocked = true;
      // Only ever logged when we actually had to wait, so it is silent on the common path and
      // one line per genuinely-overlapping transition otherwise. That line IS the evidence this
      // guard exists for: it marks a transition that arrived while the render task was inside
      // render() — the interleaving that used to run the activity's destructor (or race
      // endBackgroundBorrow()) out from under a pass still using the object. Compiled out at
      // LOG_LEVEL=0, so it costs nothing in a release build.
      if (waited) {
        LOG_DBG("ACT", "Transition waited %lums for an in-flight render pass (activity teardown deferred)",
                millis() - start);
      }
      return;
    }
    waited = true;
    // The render task is in its mid-pass unlocked window and wants the mutex back. Give it up
    // and yield: a plain retry at equal priority could re-win the mutex before the render task
    // is scheduled, so the vTaskDelay is load-bearing, not a politeness.
    xSemaphoreGive(activityManager.renderingMutex);
    vTaskDelay(RETRY_DELAY_TICKS);
    // A pass that never ends means a wedged panel or a stuck build slice, not lock contention.
    // Say so once rather than looking like an unexplained freeze — this wait blocks activity
    // transitions, so it is the first thing a "device hung on Back" report would land on.
    if (!warned && millis() - start > SLOW_WAIT_WARN_MS) {
      warned = true;
      LOG_ERR("ACT", "Activity transition waiting >%lums for the in-flight render pass to finish", SLOW_WAIT_WARN_MS);
    }
  }
}

RenderLock::~RenderLock() {
  if (isLocked) {
    xSemaphoreGive(activityManager.renderingMutex);
    isLocked = false;
  }
}

void RenderLock::unlock() {
  if (isLocked) {
    xSemaphoreGive(activityManager.renderingMutex);
    isLocked = false;
  }
}

/**
 *
 * Checks if renderingMutex is busy.
 *
 * @return true if renderingMutex is busy, otherwise false.
 *
 * Asks the mutex for its holder rather than peeking it as a queue. xQueuePeek() is not defined
 * for mutex-type queues: it reinterprets the holder/recursion union as queue pointers, and on a
 * free mutex it also pops a task off xTasksWaitingToReceive — waking a waiter that then finds
 * the mutex still unavailable. It happened to be harmless for a plain (non-recursive) mutex,
 * but it is unsupported API use in the reader's hottest polling path, and the holder query
 * answers exactly the same question legally.
 */
bool RenderLock::isHeldByCurrentTask() {
  return xSemaphoreGetMutexHolder(activityManager.renderingMutex) == xTaskGetCurrentTaskHandle();
}

bool RenderLock::peek() { return xSemaphoreGetMutexHolder(activityManager.renderingMutex) != nullptr; };
