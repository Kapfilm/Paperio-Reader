#include <Arduino.h>
#include <BoardConfig.h>
#include <CooperativeAbort.h>
#include <Epub.h>
#include <FontCacheManager.h>
#include <FontDecompressor.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalDisplay.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalSpiBus.h>
#include <HalStorage.h>
#include <HalSystem.h>
#include <HalTiltSensor.h>
#include <I18n.h>
#include <Logging.h>
#include <PowerButtonPolicy.h>
#include <Preferences.h>
#include <QuickWakePolicy.h>
#include <SPI.h>
#include <WiFi.h>
#include <builtinFonts/all.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <algorithm>
#include <esp_system.h>
#include <sys/time.h>

#include <cstring>
#include <vector>

#include "ButtonEventManager.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "activities/reader/ReaderIdleRefreshPolicy.h"
#include "GlobalBookmarkIndex.h"
#include "KOReaderCredentialStore.h"
#include "MappedInputManager.h"
#if FREEINK_DEVICE_X4CLASSIC
#include "activities/games/textadv/TextAdventureActivity.h"
#include "activities/games/apps/LuaGameActivity.h"
#include "util/ClassicCoverDiagnostic.h"
#endif
#include "OpdsServerStore.h"
#include "ReadingSessionTracker.h"
#include "ReadingStats.h"
#include "RecentBooksStore.h"
#include "SdCardFontSystem.h"
#include "SilentRestart.h"
#include "UiFonts.h"
#include "WeatherClient.h"
#include "WifiCredentialStore.h"
#include "activities/Activity.h"
#include "activities/ActivityManager.h"
#include "activities/NetworkMemoryTrim.h"
#include "activities/settings/SdFirmwareUpdateActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "images/LoadingIcon.h"
#include "network/BootHealth.h"
#include "util/ButtonNavigator.h"
#include "util/ReaderFontSizeOptions.h"
#include "util/ScreenshotUtil.h"

#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
#include <BootHeapProbe.h>
// Static-init heap probes bracketing this TU's globals (slots 4/5); see BootHeapProbe.h.
static BootHeapProbe s_probeMainFirst(4);
#endif
MappedInputManager mappedInputManager(gpio);
ButtonEventManager buttonEventManager(mappedInputManager);

// Lets lib-layer long tasks (image decoders) bail out mid-work so a queued button
// press is serviced on the next main-loop pass. Installed once in setup().
static bool hasPendingButtonInput() { return mappedInputManager.hasPendingInput(); }
ButtonEventManager& globalButtonEvents() { return buttonEventManager; }
GfxRenderer renderer(display);
ActivityManager activityManager(renderer, mappedInputManager);
FontDecompressor fontDecompressor;
SdCardFontSystem sdFontSystem;
FontCacheManager fontCacheManager(renderer.getFontMap(), renderer.getSdCardFonts());

// Reader font: Noto Sans in the four supported reading sizes.
EpdFont notosans12RegularFont(&notosans_12_regular);
EpdFont notosans12BoldFont(&notosans_12_bold);
EpdFont notosans12ItalicFont(&notosans_12_italic);
EpdFont notosans12BoldItalicFont(&notosans_12_bolditalic);
EpdFontFamily notosans12FontFamily(&notosans12RegularFont, &notosans12BoldFont, &notosans12ItalicFont,
                                   &notosans12BoldItalicFont);
EpdFont notosans14RegularFont(&notosans_14_regular);
EpdFont notosans14BoldFont(&notosans_14_bold);
EpdFont notosans14ItalicFont(&notosans_14_italic);
EpdFont notosans14BoldItalicFont(&notosans_14_bolditalic);
EpdFontFamily notosans14FontFamily(&notosans14RegularFont, &notosans14BoldFont, &notosans14ItalicFont,
                                   &notosans14BoldItalicFont);
EpdFont notosans16RegularFont(&notosans_16_regular);
EpdFont notosans16BoldFont(&notosans_16_bold);
EpdFont notosans16ItalicFont(&notosans_16_italic);
EpdFont notosans16BoldItalicFont(&notosans_16_bolditalic);
EpdFontFamily notosans16FontFamily(&notosans16RegularFont, &notosans16BoldFont, &notosans16ItalicFont,
                                   &notosans16BoldItalicFont);
EpdFont notosans18RegularFont(&notosans_18_regular);
EpdFont notosans18BoldFont(&notosans_18_bold);
EpdFont notosans18ItalicFont(&notosans_18_italic);
EpdFont notosans18BoldItalicFont(&notosans_18_bolditalic);
EpdFontFamily notosans18FontFamily(&notosans18RegularFont, &notosans18BoldFont, &notosans18ItalicFont,
                                   &notosans18BoldItalicFont);

// SilentRestart.h definitions. RTC_NOINIT survives ESP.restart() but not power loss.
RTC_NOINIT_ATTR uint32_t silentRebootMagic;
RTC_NOINIT_ATTR uint32_t silentRebootTarget;
RTC_NOINIT_ATTR uint32_t heapRecoveryRestartLatch;
constexpr uint32_t SLEEP_CALENDAR_SYNC_MAGIC = 0x53434e57;
RTC_NOINIT_ATTR uint32_t sleepCalendarSyncMarker;
static bool skipSleepCalendarSync = false;
// Single-shot latch for the boot-time heap integrity recovery restart.
// Prevents an infinite reset loop if the heap is still corrupt after one clean restart.
RTC_NOINIT_ATTR uint32_t heapCorruptionBootLatch;
constexpr uint32_t SILENT_REBOOT_MAGIC = 0xC1EAB007;
constexpr uint32_t SILENT_REBOOT_TARGET_HOME = 0;
constexpr uint32_t SILENT_REBOOT_TARGET_READER = 1;
// Boot straight back into the USB serial file-transfer activity. Armed (without
// restarting) while that activity is open, so the unavoidable C3 USB-Serial/JTAG
// reset that fires when a host opens the port lands back in the activity instead
// of Home — making the transfer reset-tolerant. See armSerialTransferReboot().
constexpr uint32_t SILENT_REBOOT_TARGET_SERIAL_TRANSFER = 2;
// Boot into the clock settings screen after a timezone-detection WiFi session
// (WiFi teardown fragments the heap; need a clean reboot before re-entering the UI).
constexpr uint32_t SILENT_REBOOT_TARGET_CLOCK_SETTINGS = 3;
// Sleep was requested while the display framebuffers were released (web server
// session frees both for WiFi heap). SleepActivity cannot render without a
// framebuffer, so reboot to reestablish it and finish the sleep transition right
// after setup(). Two targets so fromTimeout survives the reboot (it gates
// "Quick Resume on Timeout").
constexpr uint32_t SILENT_REBOOT_TARGET_SLEEP = 4;
constexpr uint32_t SILENT_REBOOT_TARGET_SLEEP_TIMEOUT = 5;
// Boot into the KOReader settings screen after an auth/register WiFi session, so
// the user lands back where they started instead of on Home.
constexpr uint32_t SILENT_REBOOT_TARGET_KOREADER_SETTINGS = 6;
// Upper bound for the cold-boot sanity check on silentRebootTarget (RTC_NOINIT is
// uninitialized on power-up). Must equal the highest target above — keep it in
// sync when adding one, or the new target silently reads as HOME.
constexpr uint32_t SILENT_REBOOT_TARGET_MAX = SILENT_REBOOT_TARGET_KOREADER_SETTINGS;
constexpr uint32_t HEAP_RECOVERY_RESTART_LATCH_MAGIC = 0x48EA9C01;

// How the device is coming back to life, resolved once at boot. Both resume
// flows suppress the splash and leave the panel holding its pre-boot frame; a
// plain boot shows the splash. See setup() for the resolution.
enum class BootResume : uint8_t {
  Splash,       // cold boot, flash, panic, or plain reboot
  Silent,       // heap-defrag ESP.restart() (RTC flag; lost on power loss)
  QuickResume,  // wake from a quick-resume deep sleep (SD flag; survives power loss)
};

// Latched true once enterDeepSleep() commits to sleeping, before it tears down
// the current activity. WiFi activities call silentRestart() in onExit() to
// clear heap fragmentation on the way out, but deep sleep is a full chip reset
// on wake and already clears the heap, so rebooting here would just power the
// device back up against the user's sleep gesture. Never cleared:
// startDeepSleep() does not return, so a set latch only ends at the wakeup reset.
static bool deepSleepInProgress = false;

#if FREEINK_DEVICE_X4CLASSIC
// Only a timer wake from an intentional clock-screen sleep may bypass Home.
// A reset or power-button wake consumes the marker and follows normal boot.
RTC_NOINIT_ATTR uint32_t flipClockSleepMarker;
constexpr uint32_t FLIP_CLOCK_SLEEP_MAGIC = 0xF11C10C2;
static bool flipClockTimerWake = false;

static void armFlipClockTimer() {
  if (!HalClock::isSynced()) {
    flipClockSleepMarker = 0;
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
    LOG_ERR("SLP", "Clock sleep has no valid time; minute wake disabled");
    return;
  }
  timeval now = {};
  gettimeofday(&now, nullptr);
  const uint64_t untilNextMinute = static_cast<uint64_t>(60 - now.tv_sec % 60) * 1000000ULL - now.tv_usec;
  const auto result = esp_sleep_enable_timer_wakeup(untilNextMinute);
  flipClockSleepMarker = result == ESP_OK ? FLIP_CLOCK_SLEEP_MAGIC : 0;
  if (result != ESP_OK) LOG_ERR("SLP", "Could not arm clock wake: %s", esp_err_to_name(result));
}
#endif

void silentRestart() {
  if (deepSleepInProgress) return;  // sleeping supersedes the heap-defrag reboot
  // ESP.restart() bypasses activity onExit(), so flush any in-flight reading
  // session manually — otherwise a heap-defrag reboot mid-read loses the session.
  globalReadingSessionTracker().end();
  silentRebootTarget = SILENT_REBOOT_TARGET_HOME;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
  LOG_DBG("MAIN", "Silent restart (target=home)");
  delay(50);
  ESP.restart();
}

void silentRestartToReader() {
  if (deepSleepInProgress) return;  // sleeping supersedes the heap-defrag reboot
  globalReadingSessionTracker().end();
  silentRebootTarget = SILENT_REBOOT_TARGET_READER;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
  LOG_DBG("MAIN", "Silent restart (target=reader)");
  delay(50);
  ESP.restart();
}

void silentRestartToClockSettings() {
  if (deepSleepInProgress) return;
  globalReadingSessionTracker().end();
  silentRebootTarget = SILENT_REBOOT_TARGET_CLOCK_SETTINGS;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
  LOG_DBG("MAIN", "Silent restart (target=clock-settings)");
  delay(50);
  ESP.restart();
}

void silentRestartToKOReaderSettings() {
  if (deepSleepInProgress) return;
  globalReadingSessionTracker().end();
  silentRebootTarget = SILENT_REBOOT_TARGET_KOREADER_SETTINGS;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
  LOG_DBG("MAIN", "Silent restart (target=koreader-settings)");
  delay(50);
  ESP.restart();
}

bool trySilentRestartToReaderForHeapRecovery() {
  if (deepSleepInProgress) return false;  // sleeping supersedes the heap-defrag reboot
  if (heapRecoveryRestartLatch == HEAP_RECOVERY_RESTART_LATCH_MAGIC) {
    LOG_ERR("MAIN", "Heap-recovery restart suppressed by safety latch");
    return false;
  }
  heapRecoveryRestartLatch = HEAP_RECOVERY_RESTART_LATCH_MAGIC;
  globalReadingSessionTracker().end();
  silentRebootTarget = SILENT_REBOOT_TARGET_READER;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
  LOG_ERR("MAIN", "Silent restart (target=reader, heap recovery)");
  delay(50);
  ESP.restart();
  return true;
}

// Restart as part of an in-progress sleep transition: setup() reestablishes the
// framebuffers, then routes straight back into enterDeepSleep(). No
// deepSleepInProgress guard — this restart IS the sleep path, not a competing
// heap-defrag reboot.
static void silentRestartToSleep(bool fromTimeout) {
  globalReadingSessionTracker().end();
  silentRebootTarget = fromTimeout ? SILENT_REBOOT_TARGET_SLEEP_TIMEOUT : SILENT_REBOOT_TARGET_SLEEP;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
  LOG_INF("MAIN", "Silent restart (target=sleep, framebuffers released, fromTimeout=%d)", fromTimeout ? 1 : 0);
  delay(50);
  ESP.restart();
}

void armSerialTransferReboot() {
  // Does NOT restart — just arms the RTC target so that *if* the device resets
  // (the C3 hardware reset that fires when a host opens the USB serial port),
  // setup() routes straight back into the serial-transfer activity. Re-armed on
  // every entry into that activity (setup() read-and-clears the magic).
  silentRebootTarget = SILENT_REBOOT_TARGET_SERIAL_TRANSFER;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
}

void disarmSerialTransferReboot() {
  // Clear the arm on a clean exit so the next plain reboot shows Home as usual.
  if (silentRebootMagic == SILENT_REBOOT_MAGIC && silentRebootTarget == SILENT_REBOOT_TARGET_SERIAL_TRANSFER) {
    silentRebootMagic = 0;
    silentRebootTarget = 0;
  }
}

// ---- Quick Resume framebuffer persistence ----
//
// Quick Resume keeps the last reader page on screen during deep sleep (just overlaid with a moon
// icon) and skips the boot screen on wake by restoring the saved framebuffer + a loading icon.
// The buffer is persisted to SD only when the user actually enabled the feature.
constexpr char SLEEP_FRAME_FILE[] = "/.crosspoint/sleep_frame.bin";

// Gesture provenance survives X4's latch cutting MCU/RTC power and is read
// before SD init. It is independent of the selected sleep artwork.
// This records the actual previous sleep transition, not the selected setting.
constexpr char QUICK_WAKE_NAMESPACE[] = "cpwake";
constexpr char QUICK_WAKE_KEY[] = "quick";

static quick_wake::MarkerMode readQuickWakeMarker() {
  Preferences prefs;
  if (!prefs.begin(QUICK_WAKE_NAMESPACE, true)) return quick_wake::MarkerMode::None;
  const auto mode = quick_wake::decodeMarker(prefs.getUChar(QUICK_WAKE_KEY, 0));
  prefs.end();
  return mode;
}

static bool writeQuickWakeMarker(quick_wake::MarkerMode mode) {
  Preferences prefs;
  if (!prefs.begin(QUICK_WAKE_NAMESPACE, false)) return false;
  const bool saved = prefs.putUChar(QUICK_WAKE_KEY, static_cast<uint8_t>(mode)) == sizeof(uint8_t);
  prefs.end();
  return saved;
}

static quick_wake::BootCause earlyWakeCause() {
  if (esp_reset_reason() == ESP_RST_POWERON) return quick_wake::BootCause::PowerOn;
  if (esp_reset_reason() == ESP_RST_DEEPSLEEP && (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO ||
      (FREEINK_DEVICE_X4CLASSIC && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1))) {
    return quick_wake::BootCause::ButtonDeepSleep;
  }
  return quick_wake::BootCause::Other;
}

static void saveSleepFrameBuffer() {
  // SleepActivity just displayed the moon overlay and swapped the buffers.
  renderer.syncWriteBufferFromDisplayed();
  FsFile file;
  if (!Storage.openFileForWrite("SLP", SLEEP_FRAME_FILE, file)) {
    return;
  }
  const size_t bufferSize = renderer.getBufferSize();
  const size_t written = file.write(renderer.getFrameBuffer(), bufferSize);
  file.close();
  if (written != bufferSize) {
    LOG_DBG("MAIN", "Quick Resume frame save short write: %u/%u", static_cast<unsigned>(written),
            static_cast<unsigned>(bufferSize));
    Storage.remove(SLEEP_FRAME_FILE);
  }
}

// Restores the previously saved framebuffer into the display buffer. Returns false if the file is
// missing or the size does not match — in that case the caller should fall back to a boot screen.
// The file is always removed (success or failure) so a future cold boot does not see a stale frame.
static bool loadSleepFrameBuffer() {
  FsFile file;
  if (!Storage.openFileForRead("SLP", SLEEP_FRAME_FILE, file)) {
    return false;
  }
  const size_t bufferSize = display.getBufferSize();
  const size_t fileSize = file.size();
  const int bytesRead = file.read(display.getFrameBuffer(), bufferSize);
  file.close();
  Storage.remove(SLEEP_FRAME_FILE);
  if (fileSize != bufferSize || bytesRead < 0 || static_cast<size_t>(bytesRead) != bufferSize) {
    LOG_DBG("MAIN", "Quick Resume frame size mismatch (file=%u, read=%d, expected=%u)", static_cast<unsigned>(fileSize),
            bytesRead, static_cast<unsigned>(bufferSize));
    return false;
  }
  return true;
}

// Earliest millis() value at which a held-power-button press is allowed to trigger sleep.
// Set near the end of setup() so a wake-press held a bit too long does not bounce straight
// back into deep sleep before the user sees the page.
static unsigned long allowSleepAt = 0;
static bool gaugeSleepRetryPending = false;
static uint32_t gaugeSleepRetryAt = 0;

bool gaugeSleepRetryDue() {
  return !gaugeSleepRetryPending || static_cast<int32_t>(static_cast<uint32_t>(millis()) - gaugeSleepRetryAt) >= 0;
}
// Swallow the still-held wake press and its release bounce without delaying setup().
static bool bootPowerReleasePending = false;
static unsigned long bootPowerHighSince = 0;

static void logStartupMemory(const char* stage) {
  const uint32_t freeHeap = esp_get_free_heap_size();
  const uint32_t minFree = esp_get_minimum_free_heap_size();
  const uint32_t free8bit = heap_caps_get_free_size(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
  const uint32_t largest8bit = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
  const uint32_t freeInternal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  const uint32_t largestInternal = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);

  LOG_INF("MEM", "Startup[%s] free=%lu min=%lu 8bit=%lu largest8=%lu internal=%lu largestInternal=%lu", stage,
          static_cast<unsigned long>(freeHeap), static_cast<unsigned long>(minFree),
          static_cast<unsigned long>(free8bit), static_cast<unsigned long>(largest8bit),
          static_cast<unsigned long>(freeInternal), static_cast<unsigned long>(largestInternal));
}

// --- Boot phase trace ---------------------------------------------------------------
// millis() stamp per boot phase, summarized at the end of setup() and again whenever the
// serial link comes up. The wake gesture is only a ~400 ms gate (getPowerButtonDuration),
// but the splash lands seconds later because the settle waits, the SD mount, the config
// loads, the panel bring-up and the first (non-differential) waveform all sit between the
// two. Without per-phase stamps that gap is invisible in the log — every phase before
// Serial.begin() has no output at all — and "the power button feels unresponsive" reports
// cannot be attributed to a phase.
//
// The stamps stay live in .bss for the whole session precisely so they can be re-emitted:
// a wake from deep sleep re-enumerates USB, so a host monitor reconnecting mid-boot misses
// the first lines, and the RTC ring buffer (16 entries) has usually rolled past them by
// the time anyone looks.
//
// Cost is 2 bytes per phase of .bss plus one log line; no heap, no allocation. Stamps are
// clamped to 16 bits (a boot that reaches 65 s is pathological and reads as 65535).
enum class BootPhase : uint8_t {
  SetupEntry,      // first statement of setup()
  NvsSettings,     // startup settings read from NVS (precedes the wake gate)
  WakeGate,        // power-button wake gesture decided
  HwInit,          // system / SPI bus / GPIO / power / tilt brought up
  SerialUp,        // USB-CDC opened (only when USB is connected; earlier phases log nothing)
  RecoverySettle,  // 500 ms UP+POWER recovery-combo sample window
  SdMount,         // Storage.begin()
  ConfigLoad,      // settings, app state, i18n, KOReader, OPDS, weather, theme
  DisplayFonts,    // panel init + framebuffer alloc + font registration + SD font scan
  FirstPaint,      // splash / quick-resume frame handed to the panel (logo now visible)
  StoreLoad,       // clock, recent books, bookmarks, reading stats
  ActivityRoute,   // target activity entered (home / reader / recovery)
  PowerRelease,    // wake press released (stable), input sampler about to start
  Count,
};

static uint16_t bootPhaseMs[static_cast<uint8_t>(BootPhase::Count)] = {};
// Which phases were reached — a stamp of 0 is a legal millis() value, so "reached" cannot
// be inferred from the value. 13 phases fit a uint16_t mask with room to spare.
static uint16_t bootPhaseReached = 0;
// What the wake gate decided this boot. Kept for the whole session so it can be re-emitted
// alongside the phase trace; 4 bytes.
static HalGPIO::WakeCheck bootWakeCheck;
static_assert(static_cast<uint8_t>(BootPhase::Count) <= 16, "bootPhaseReached mask is 16 bits wide");

static void markBootPhase(BootPhase phase) {
  const unsigned long ms = millis();
  bootPhaseMs[static_cast<uint8_t>(phase)] = static_cast<uint16_t>(ms > UINT16_MAX ? UINT16_MAX : ms);
  bootPhaseReached |= static_cast<uint16_t>(1u << static_cast<uint8_t>(phase));
}

// Short labels so the whole trace fits one 256-byte ring-buffer entry (Logging.cpp).
static constexpr const char* BOOT_PHASE_NAMES[] = {"entry", "nvs",  "gate",  "hw",    "ser",   "recov", "sd",
                                                   "cfg",   "disp", "paint", "store", "route", "rel"};
static_assert(sizeof(BOOT_PHASE_NAMES) / sizeof(BOOT_PHASE_NAMES[0]) == static_cast<size_t>(BootPhase::Count),
              "BOOT_PHASE_NAMES must stay in sync with BootPhase");

// One "name+costMs" token per reached phase, then the two absolute numbers worth
// quoting. Deltas rather than absolutes because the cost of a phase is the actionable
// figure and absolutes are just their running sum — and because the whole line has to
// fit one 256-byte ring-buffer entry including logPrintf's timestamp/level prefix
// (Logging.cpp, MAX_ENTRY_LEN). Unreached phases are skipped (e.g. `ser` on battery,
// `recov` on a non-button boot), so a short trace is itself a signal about which path
// the boot took.
static void logBootTrace() {
  char line[160];
  size_t used = 0;
  uint16_t previous = 0;
  for (uint8_t i = 0; i < static_cast<uint8_t>(BootPhase::Count); i++) {
    if ((bootPhaseReached & (1u << i)) == 0) continue;
    const int written = snprintf(line + used, sizeof(line) - used, "%s%s+%u", used ? " " : "", BOOT_PHASE_NAMES[i],
                                 static_cast<unsigned>(bootPhaseMs[i] - previous));
    if (written < 0 || static_cast<size_t>(written) >= sizeof(line) - used) break;
    used += static_cast<size_t>(written);
    previous = bootPhaseMs[i];
  }
  // millis() excludes the ROM/2nd-stage bootloader (~200-300 ms), so time-to-logo as the
  // user experiences it is that much longer than `logo` reports.
  // Worst case (five-digit stamps throughout) still fits MAX_ENTRY_LEN: 29 prefix + 15
  // here + 160 line + 38 tail = 242 of 256. Keep that budget in mind when editing either.
  LOG_INF("BOOT", "phase cost ms: %s | logo=%u setup=%u (+bootloader)", line,
          bootPhaseMs[static_cast<uint8_t>(BootPhase::FirstPaint)], previous);
}

// The whole boot story in two lines: what the power button was judged to be, and where the
// time went. Re-emitted on every serial (re)connect — see the note above the phase table.
static void logBootSummary() {
  LOG_INF("BOOT", "Wake gate: %s (decided at %u ms, gate saw the press for %u ms, required %u ms)",
          HalGPIO::wakeVerdictName(bootWakeCheck.verdict), bootWakeCheck.decidedAtMs, bootWakeCheck.heldMs,
          CrossPointSettings::getPowerWakeHoldDuration());
  logBootTrace();
}

static void serviceBootPowerRelease() {
  if (!bootPowerReleasePending) return;
  constexpr unsigned long RELEASE_STABLE_MS = 200;
  const unsigned long now = millis();
  if (digitalRead(InputManager::POWER_BUTTON_PIN) == HIGH) {
    if (bootPowerHighSince == 0) bootPowerHighSince = now;
  } else {
    bootPowerHighSince = 0;
  }
  buttonEventManager.drain();
  if (bootPowerHighSince != 0 && now - bootPowerHighSince >= RELEASE_STABLE_MS) {
    bootPowerReleasePending = false;
    markBootPhase(BootPhase::PowerRelease);
    LOG_DBG("MAIN", "Wake press released at %lu ms (boot was not blocked on it)", now);
  }
}

static void refreshSleepCalendar() {
  const bool withWeather =
      (SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::CALENDAR_WEATHER ||
       (gpio.deviceIsX4Classic() && SETTINGS.sleepScreen == CrossPointSettings::CALENDAR_WEATHER_CLOCK)) &&
      WEATHER_SETTINGS.hasLocation();
  if ((gpio.deviceIsX3() || gpio.deviceIsX4Classic()) && !HalClock::hasCurrentDate()) {
    HalClock::restoreExternalDate();
  }
  const bool needsDate = !HalClock::hasCurrentDate();

  time_t weatherFetchedAt = 0;
  if (withWeather) {
    const auto cached = WeatherClient::getWeather(WEATHER_SETTINGS);
    if (cached.valid) weatherFetchedAt = cached.fetchedAt;
  }
  const auto needsWeather = [withWeather, weatherFetchedAt]() {
    const time_t now = HalClock::now();
    return withWeather && (weatherFetchedAt <= 0 || now < weatherFetchedAt || now - weatherFetchedAt >= 30 * 60);
  };
  if (!needsDate && !needsWeather()) {
    return;
  }

  const WifiCredential* credential = nullptr;
  if (WiFi.status() != WL_CONNECTED) {
    // A disconnected station can reconnect. Leave an active hotspot alone.
    const auto mode = WiFi.getMode();
    if ((mode != WIFI_OFF && mode != WIFI_STA) || !WIFI_STORE.loadFromFile()) {
      return;
    }
    credential = WIFI_STORE.findCredential(WIFI_STORE.getLastConnectedSsid());
    if (!credential && !WIFI_STORE.getCredentials().empty()) {
      credential = &WIFI_STORE.getCredentials().back();
    }
    if (!credential) {
      return;
    }
  }

  // Like the Weather screen, release the secondary buffer before starting Wi-Fi
  // or TLS. X4 can still draw the final sleep frame in single-buffer mode.
  {
    RenderLock lock;
    trimMemoryForNetworkSession(renderer, "SLP");
  }

  if (credential) {
    WiFi.persistent(false);
    if (!WiFi.mode(WIFI_STA)) {
      return;
    }
    WiFi.setAutoReconnect(false);
    WiFi.config(IPAddress(), IPAddress(), IPAddress(), IPAddress());
    WiFi.begin(credential->ssid.c_str(), credential->password.empty() ? nullptr : credential->password.c_str());
    const auto started = millis();
    const unsigned long connectTimeout = needsDate ? 5000 : 2500;
    while (WiFi.status() != WL_CONNECTED && millis() - started < connectTimeout) {
      delay(50);
    }
    if (WiFi.status() != WL_CONNECTED) {
      return;
    }
  }

  if (needsDate && !HalClock::syncNtp(SETTINGS.ntpServer)) {
    return;
  }
  if (needsWeather()) {
    WeatherClient::refreshBeforeSleep(WEATHER_SETTINGS);
  }
}

// Enter deep sleep mode. fromTimeout=true marks an auto-sleep (gates "Quick Resume on Timeout").

void enterDeepSleep(bool fromTimeout = false) {
  if (!gaugeSleepRetryDue()) return;
  // Restore idle downclocking before waiting for rendering. Acquire a scoped
  // clock lock only after RenderLock below: PowerManager allows one owner, so
  // taking it while the render task still owns it would silently fail.
  powerManager.setPowerSaving(false);
  LOG_DBG("MAIN", "enterDeepSleep called at millis=%lu, powerBtn isPressed=%d, rawPin=%d", millis(),
          gpio.isPressed(HalGPIO::BTN_POWER), digitalRead(InputManager::POWER_BUTTON_PIN) == LOW);
  // The web server activity releases BOTH framebuffers for WiFi heap
  // (releaseFrameBuffers() nulls the renderer's pointer). SleepActivity would
  // render the sleep screen into nullptr and crash, so reboot instead: setup()
  // reallocates the buffers and routes straight back here to finish the sleep.
  if (renderer.getFrameBuffer() == nullptr) {
    silentRestartToSleep(fromTimeout);
    return;  // not reached — silentRestartToSleep() restarts the chip
  }
  // Keep the gauge transaction intact if its exit cannot yet be confirmed.
  // Check before tearing down the UI, clock, WiFi or input sampler.
  if (gpio.deviceIsX3()) {
    bool gaugeReady = false;
    {
      RenderLock lock;
      HalPowerManager::Lock gaugePowerLock;
      gaugeReady = powerManager.abandonGaugeCapacityLoad();
    }
    if (!gaugeReady) {
      // Keep the normal loop/idle governor running instead of repeatedly
      // spending five seconds on a failed cleanup on every auto-sleep pass.
      gaugeSleepRetryPending = true;
      gaugeSleepRetryAt = static_cast<uint32_t>(millis()) + 30000;
      LOG_ERR("PWR", "Sleep deferred: gauge configuration exit not confirmed; retry in 30s");
      return;
    }
    gaugeSleepRetryPending = false;
  }
  // Stop the background sampler before tearing down the display/power rails so no
  // ADC read races with that teardown. From here sleep prep reads the power pin
  // directly (HalGPIO::startDeepSleep / waitForStablePowerRelease).
  gpio.stopInputSampler();
  HalPowerManager::Lock powerLock;  // Normal CPU frequency for the remaining sleep preparation.
  APP_STATE.lastSleepFromReader = activityManager.isReaderActivity();
  // On X3 the DS3231 keeps time independently, so there's no need to keep the MCU
  // powered during deep sleep for LP timer preservation.
  const bool keepLpAlive = SETTINGS.useClock && !gpio.deviceIsX3() && !gpio.deviceIsX4Classic();
  const bool isQuickResumeSleep = quick_wake::isQuickSleep(
      SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::QUICK_RESUME, fromTimeout,
      SETTINGS.quickResumeSleepScreen == CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_AFTER_TIMEOUT);
  const bool flipClockSleep = !isQuickResumeSleep && gpio.deviceIsX4Classic() &&
                              (SETTINGS.sleepScreen == CrossPointSettings::WORD_CLOCK ||
                               SETTINGS.sleepScreen == CrossPointSettings::FLIP_CLOCK ||
                               SETTINGS.sleepScreen == CrossPointSettings::CALENDAR_WEATHER_CLOCK);
  APP_STATE.quickSleepHome = isQuickResumeSleep ? activityManager.captureHomeForQuickSleep() : HomeSleepState{};
  APP_STATE.quickSleepGame = isQuickResumeSleep ? activityManager.captureGameForQuickSleep() : GameSleepState{};
  const bool calendarSleep = !isQuickResumeSleep &&
                             (SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::CALENDAR ||
                              SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::CALENDAR_WEATHER ||
                              (gpio.deviceIsX4Classic() &&
                               SETTINGS.sleepScreen == CrossPointSettings::CALENDAR_WEATHER_CLOCK));
  if (calendarSleep) {
    if (!skipSleepCalendarSync) {
      sleepCalendarSyncMarker = SLEEP_CALENDAR_SYNC_MAGIC;
      refreshSleepCalendar();
    }
  } else if (SETTINGS.useClock && WiFi.status() == WL_CONNECTED) {
    HalClock::syncNtpIfDue(SETTINGS.ntpServer);
  }
  // The sleep clock remains available when the small status-bar clock is off.
  if (flipClockSleep && !HalClock::isSynced()) HalClock::restore();
  HalClock::saveBeforeSleep(keepLpAlive);
  // If sleeping from a running reader the book loaded successfully, so the boot-loop
  // guard count is no longer needed. Reset it now because onExit() is never called
  // on the reader activity during a sleep transition (only queued as a pending action).
  if (APP_STATE.lastSleepFromReader) {
    APP_STATE.readerActivityLoadCount = 0;
  }

  APP_STATE.showBootScreen = !isQuickResumeSleep;

  APP_STATE.saveToFile();
  // Tear down WiFi so the modem power domain isn't held alive across deep sleep.
  // Wake from deep sleep is effectively a chip reset, so no state needs to survive.
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }

  // Commit to sleeping before goToSleep() runs the outgoing activity's onExit():
  // a WiFi activity would otherwise silentRestart() here and reboot instead.
  deepSleepInProgress = true;
  activityManager.goToSleep(fromTimeout);

  // Persist the moon-icon-overlaid framebuffer after goToSleep() has painted it.
  if (isQuickResumeSleep) {
    saveSleepFrameBuffer();
  }

  halTiltSensor.deepSleep();
  display.deepSleep();
  LOG_DBG("MAIN", "Entering deep sleep (powerBtn isPressed=%d, rawPin=%d)", gpio.isPressed(HalGPIO::BTN_POWER),
          digitalRead(InputManager::POWER_BUTTON_PIN) == LOW);

  // Commit a one-shot gesture marker for every intentional short-wake sleep,
  // independently of whether the selected artwork preserves a framebuffer.
  // Long-wake sleep removes an older marker instead of borrowing its fast gate.
  if (!writeQuickWakeMarker(power_button::markerForSleep(SETTINGS.powerWakeMode, gpio.deviceIsX4() || gpio.deviceIsX4Classic()))) {
    LOG_ERR("SLP", "Could not save short-wake provenance; an already-released tap may be rejected");
  }
  sleepCalendarSyncMarker = 0;
#if FREEINK_DEVICE_X4CLASSIC
  if (flipClockSleep) {
    armFlipClockTimer();
  } else {
    flipClockSleepMarker = 0;
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
  }
#endif
  powerManager.startDeepSleep(gpio, keepLpAlive);
}

void setupDisplayAndFonts(bool seamless = false, bool skipSdFontDiscovery = false) {
  display.begin(seamless);
  renderer.begin();
  activityManager.begin();
  LOG_DBG("MAIN", "Display initialized");

  // Initialize font decompressor for compressed reader fonts
  if (!fontDecompressor.init()) {
    LOG_ERR("MAIN", "Font decompressor init failed");
  }
  fontCacheManager.setFontDecompressor(&fontDecompressor);
  renderer.setFontCacheManager(&fontCacheManager);
  renderer.insertFont(NOTOSANS_12_FONT_ID, notosans12FontFamily);
  renderer.insertFont(NOTOSANS_14_FONT_ID, notosans14FontFamily);
  renderer.insertFont(NOTOSANS_16_FONT_ID, notosans16FontFamily);
  renderer.insertFont(NOTOSANS_18_FONT_ID, notosans18FontFamily);
  registerUiFonts(renderer);
  applyUiTextSize(renderer, SETTINGS.uiTextSize, SETTINGS.uiFontStyle == 1);

  // Discover SD card fonts (under /.crosspoint/fonts/) and load the family
  // currently selected in settings (if any). Safe to call without an SD card.
  // Skipped on the serial-transfer boot path: that activity only uses built-in
  // UI fonts, and it reboots on exit, so Home re-discovers fonts then. Saves an
  // SD directory scan on the reboot the host is waiting through.
  if (!skipSdFontDiscovery) {
    sdFontSystem.begin(renderer);
  }

  LOG_DBG("MAIN", "Fonts setup");
}

// Defined here to satisfy SdCardFontGlobals.h's extern declaration. Keeps
// activity-side callers out of SdCardFontSystem internals.
void ensureSdFontLoaded() { sdFontSystem.ensureLoaded(renderer); }

void unloadSdFontIfLoaded() { sdFontSystem.unload(renderer); }

void ensureSdFontLoadedForPath(const char* path) {
  if (!path) {
    ensureSdFontLoaded();
    return;
  }
  // Writing a not-yet-cached SD font into the flash partition stalls the open for a
  // moment; advertise it. Callers (goToReader/replaceWithReader) already hold a
  // RenderLock, so the lambda must not take one. Fires only on a genuine first load.
  const auto onColdFontLoad = [] { GUI.drawPopup(renderer, tr(STR_LOADING_FONT)); };

  const std::string_view filePath(path);
  const bool isTxtMd = static_cast<bool (*)(std::string_view)>(FsHelpers::hasTxtExtension)(filePath) ||
                       static_cast<bool (*)(std::string_view)>(FsHelpers::hasMarkdownExtension)(filePath);
  if (isTxtMd) {
    // TXT/MD has no per-book SD font override — use global settings directly.
    sdFontSystem.ensureLoaded(renderer, SETTINGS.txtSdFontFamilyName, SETTINGS.txtFontSize, onColdFontLoad);
    return;
  }

  // For EPUB: honour per-book SD font and/or size overrides. The book record
  // is available here — the reader activity hasn't started yet, but
  // RecentBooksStore already has the persisted overrides for this path.
  const RecentBook book = RECENT_BOOKS.getBookByPath(path);
  const uint8_t effectiveSize =
      book.fontPointSizeOverride
          ? reader_font_size::nearestNamedSize(book.fontPointSizeOverride)
          : ((book.fontSizeOverride >= 0) ? static_cast<uint8_t>(book.fontSizeOverride) : SETTINGS.fontSize);

  const uint8_t effectivePointSize = book.fontPointSizeOverride
                                         ? book.fontPointSizeOverride
                                         : (book.fontSizeOverride >= 0 ? 0 : SETTINGS.readerFontPointSize);

  if (!book.sdFontFamilyOverride.empty() && book.fontFamilyOverride < 0) {
    // Per-book SD font override: load that family at the effective size.
    sdFontSystem.ensureLoaded(renderer, book.sdFontFamilyOverride.c_str(), effectiveSize, onColdFontLoad,
                              effectivePointSize);
  } else if (book.fontFamilyOverride >= 0) {
    // Per-book built-in font override: no SD font needed; unload if one was active.
    sdFontSystem.ensureLoaded(renderer, "", effectiveSize, onColdFontLoad, effectivePointSize);
  } else {
    // No family override: use global SD font (if any) at the effective size.
    sdFontSystem.ensureLoaded(renderer, SETTINGS.sdFontFamilyName, effectiveSize, onColdFontLoad, effectivePointSize);
  }
}

// --- Temporary boot-phase heap-corruption bisect probes -------------------------------
// Field data shows the heap can already be corrupt at the existing setup() check even
// on the boot AFTER esp_restart()'s full DRAM re-init — i.e. the corruption is
// re-created during early init, not inherited from the crashed session. These probes
// record WHICH phase breaks it; results are logged once serial is up.
//   preCtors  — C constructor at priority 101, runs before all C++ global ctors
//               (default priority 65535). false here ⇒ IDF/Arduino SDK init.
//   setupEntry — first statement of setup(). false here (with preCtors true) ⇒ one of
//               OUR C++ global constructors.
//   (the existing post-OTA check then isolates the OTA/NVS block)
// Remove once the writer is found.
#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
static bool s_heapOkPreCtors = true;
static bool s_heapOkSetupEntry = true;
extern "C" __attribute__((constructor(101))) void heapProbePreCppCtors() {
  s_heapOkPreCtors = heap_caps_check_integrity_all(/*print_errors=*/false);
}
#endif

#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
// Last probe of this TU — constructed after every global declared above (slot 5).
static BootHeapProbe s_probeMainLast(5);
#endif

// Wake is independent of both sleep artwork and the actions assigned to Power.
// Read from NVS before SD init; an explicit long wake must never be bypassed by
// a framebuffer/quick-sleep marker from an earlier session.
static HalGPIO::WakeGestures wakeGestureFromSettings() {
  const bool shortWake = power_button::shortWakeSelected(SETTINGS.powerWakeMode);
  return {.shortAllowed = shortWake, .doubleClick = false, .longHold = !shortWake};
}

void setup() {
  // Capture a real press before NVS/boot-health work can outlast a short tap.
  // GPIO3 is the same active-low power input on both supported C3 boards.
  pinMode(InputManager::POWER_BUTTON_PIN, INPUT_PULLUP);
  const bool earlyPowerWasPressed = digitalRead(InputManager::POWER_BUTTON_PIN) == LOW;
#if FREEINK_DEVICE_X4CLASSIC
  flipClockTimerWake = flipClockSleepMarker == FLIP_CLOCK_SLEEP_MAGIC &&
                       esp_reset_reason() == ESP_RST_DEEPSLEEP &&
                       esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER && !earlyPowerWasPressed;
  flipClockSleepMarker = 0;
#endif
  skipSleepCalendarSync = sleepCalendarSyncMarker == SLEEP_CALENDAR_SYNC_MAGIC;
  sleepCalendarSyncMarker = 0;
  boot_health::begin();
  if (skipSleepCalendarSync) {
    LOG_ERR("SLP", "Previous calendar sleep preparation reset the device; skipping network refresh this boot");
  }
  markBootPhase(BootPhase::SetupEntry);
  // Load wake preference before any other init; this decision cannot require SD.
  SETTINGS.loadStartupFromNvs();
  markBootPhase(BootPhase::NvsSettings);
  const auto quickWakeMode = readQuickWakeMarker();
  const bool quickWakeArmed = quick_wake::armed(quickWakeMode);
  const auto wakeCause = earlyWakeCause();
  const bool trustedReleasedQuickWake =
      power_button::allowReleasedWake(SETTINGS.powerWakeMode, quickWakeMode, wakeCause) ||
      power_button::allowEarlyObservedWake(SETTINGS.powerWakeMode, quickWakeMode, wakeCause, earlyPowerWasPressed);
  HalGPIO::WakeGestures bootWakeGestures = wakeGestureFromSettings();
  bootWakeCheck = gpio.verifyPowerButtonWakeup(bootWakeGestures, CrossPointSettings::getPowerWakeHoldDuration(),
                                               trustedReleasedQuickWake);
  markBootPhase(BootPhase::WakeGate);

  // print_errors=true: the corrupt block's address and overwritten values go to the
  // boot console (USB-CDC on boot — the same channel the panic dumps reach), giving the
  // exact damaged block for THIS build so the written value can be symbolized.
#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
  s_heapOkSetupEntry = heap_caps_check_integrity_all(/*print_errors=*/true);
#else
  heap_caps_check_integrity_all(/*print_errors=*/true);
#endif

  // Heap integrity check — must run before any allocation.
  //
  // The ESP32-C3 does not zero DRAM on a soft/WDT reset, so the heap metadata
  // from the previous boot is still in place. If that boot ended with a watchdog
  // timeout while malloc/free was mid-flight, the TLSF free-block sentinel
  // (0xabba1234) will have been partially overwritten. Any subsequent heap walk
  // (malloc, free, getMaxAllocHeap, heap_caps_check_integrity) will then read
  // the corrupted sentinel and either crash or loop until the interrupt WDT fires,
  // producing another WDT reset — a self-perpetuating crash loop.
  //
  // Mitigation: detect corruption here and reset immediately via esp_restart().
  // esp_restart() triggers a SW_CPU_RESET which goes through the ROM bootloader,
  // re-initialises DRAM fully, and produces a clean heap on the following boot.
  // A RTC_NOINIT latch prevents infinite loops if the corruption re-appears.
  //
  // print_errors=true writes details to UART0 before Arduino Serial is open.
  {
    static constexpr uint32_t HEAP_CORRUPTION_BOOT_MAGIC = 0xBEEF4321;
    const bool alreadyAttempted = (heapCorruptionBootLatch == HEAP_CORRUPTION_BOOT_MAGIC);
    if (!alreadyAttempted && !heap_caps_check_integrity_all(/*print_errors=*/true)) {
      heapCorruptionBootLatch = HEAP_CORRUPTION_BOOT_MAGIC;
      esp_restart();  // clean DRAM reset — heap will be intact on next boot
    }
    heapCorruptionBootLatch = 0;  // clear latch on a clean-heap boot
  }
  const bool heapIntactAtBoot = heap_caps_check_integrity_all(/*print_errors=*/false);

  // Read-and-clear so a panic later in setup() doesn't loop into silent reboot.
  // Bound the target range too — RTC_NOINIT memory is uninitialized on cold boot.
  const bool isSilentReboot = (silentRebootMagic == SILENT_REBOOT_MAGIC);
  const uint32_t silentRebootTargetSnapshot =
      (isSilentReboot && silentRebootTarget <= SILENT_REBOOT_TARGET_MAX) ? silentRebootTarget : 0;
  silentRebootMagic = 0;
  silentRebootTarget = 0;
  if (!isSilentReboot) {
    heapRecoveryRestartLatch = 0;
  }

  // When rebooting back into the USB serial-transfer activity (after the host's
  // open-triggered reset), keep all boot LOG_* off the wire so the reconnecting
  // host sees a clean binary protocol stream, not interleaved boot logs. The
  // activity unmutes on exit; a plain boot is unaffected.
  if (silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_SERIAL_TRANSFER) {
    setSerialWireMuted(true);
  }

  HalSystem::begin();
  // Create the shared-SPI-bus mutex before anything can touch the panel or the
  // SD card, so no first-use allocation happens inside a refresh or read path.
  HalSpiBus::begin();
  gpio.begin();
  powerManager.begin();
  halTiltSensor.begin();
  gpio_deep_sleep_hold_dis();  // Release deep sleep GPIO hold state from previous sleep cycle
  markBootPhase(BootPhase::HwInit);

  auto wakeupReason = gpio.getWakeupReason();
  if (wakeupReason == HalGPIO::WakeupReason::AfterUSBPower &&
      power_button::observedPowerWake(gpio.deviceIsX3(), wakeCause, bootWakeCheck.accepted())) {
    wakeupReason = HalGPIO::WakeupReason::PowerButton;
  }

  if (!FREEINK_DEVICE_X4CLASSIC && wakeupReason == HalGPIO::WakeupReason::AfterUSBPower) {
    // If USB power caused a cold boot, go back to sleep immediately without initializing subsystems
    LOG_DBG("MAIN", "Wakeup reason: After USB Power => Deep sleep");
    halTiltSensor.deepSleep();
    powerManager.startDeepSleep(gpio);
    return;
  }

#ifdef ENABLE_SERIAL_LOG
  if (gpio.deviceIsX4Classic() || gpio.isUsbConnected()) {
    // Enlarge the USB-CDC RX buffer from the 256-byte default before begin().
    // The serial file-transfer protocol receives 2048-byte chunks in bursts; a
    // 256-byte ring drops bytes whenever the byte-by-byte drain stalls briefly,
    // which surfaces as "Timeout waiting for ACK" / failed uploads. 4096 matches
    // MicroReader's usb_serial_jtag rx_buffer_size. setRxBufferSize() recreates
    // the queue, so it takes effect even though CDC_ON_BOOT already ran begin().
    logSerial.setRxBufferSize(4096);
    // Enlarge the TX buffer too (default 256) so file downloads stream out in
    // larger bursts without the device having to block mid-chunk on a full ring
    // (a full ring that doesn't drain within HWCDC's tx timeout flips the link
    // to "disconnected" and silently drops TX).
    logSerial.setTxBufferSize(8192);
    Serial.begin(115200);
    const unsigned long start = millis();
    while (!Serial && (millis() - start) < 500) {
      delay(10);
    }
    markBootPhase(BootPhase::SerialUp);
  }
#endif

  LOG_INF("MAIN", "Hardware detect: %s", FREEINK_DEVICE_X4CLASSIC ? "X4 Classic" : gpio.deviceIsX3() ? "X3" : "X4");
  // The gate ran before Serial was open, so this is the first chance to report it. INF
  // level: a rejected wake leaves no other trace, and release builds must be able to
  // answer "why did nothing happen when I pressed power".
  LOG_INF("BOOT", "Wake gate: %s (decided at %u ms, gate saw the press for %u ms, required %u ms)",
          HalGPIO::wakeVerdictName(bootWakeCheck.verdict), bootWakeCheck.decidedAtMs, bootWakeCheck.heldMs,
          CrossPointSettings::getPowerWakeHoldDuration());
  LOG_DBG("MAIN", "Wakeup reason: %d, millis=%lu, rawPowerPin=%d", static_cast<int>(wakeupReason), millis(),
          digitalRead(InputManager::POWER_BUTTON_PIN) == LOW);
#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
  // Re-log the boot-time heap integrity results now that serial is open. The three
  // probes bracket the boot phases: preCtors CORRUPT ⇒ IDF/Arduino SDK init;
  // setupEntry CORRUPT (preCtors OK) ⇒ one of our C++ global constructors;
  // postOta CORRUPT (setupEntry OK) ⇒ the OTA-rollback/NVS block at the top of setup().
  LOG_INF("MEM", "Heap integrity at boot: preCtors=%s setupEntry=%s postOta=%s", s_heapOkPreCtors ? "OK" : "CORRUPT",
          s_heapOkSetupEntry ? "OK" : "CORRUPT", heapIntactAtBoot ? "OK" : "CORRUPT");
  {
    // Static-init bisect pairs (see BootHeapProbe.h). A CORRUPT slot whose paired "pre"
    // slot is OK convicts the global bracketed by that pair; all-OK pairs with
    // setupEntry=CORRUPT mean the writer is a global in an unprobed translation unit.
    const bool* s = bootHeapProbeSlots();
    LOG_INF(
        "MEM",
        "Static-init probes: preDisplay=%s postDisplay=%s preTheme=%s postTheme=%s mainFirst=%s mainLast=%s "
        "preHyphenation=%s postHyphenation=%s preGPIO=%s postGPIO=%s prePower=%s postPower=%s preTilt=%s postTilt=%s",
        s[0] ? "OK" : "CORRUPT", s[1] ? "OK" : "CORRUPT", s[2] ? "OK" : "CORRUPT", s[3] ? "OK" : "CORRUPT",
        s[4] ? "OK" : "CORRUPT", s[5] ? "OK" : "CORRUPT", s[6] ? "OK" : "CORRUPT", s[7] ? "OK" : "CORRUPT",
        s[8] ? "OK" : "CORRUPT", s[9] ? "OK" : "CORRUPT", s[10] ? "OK" : "CORRUPT", s[11] ? "OK" : "CORRUPT",
        s[12] ? "OK" : "CORRUPT", s[13] ? "OK" : "CORRUPT");
  }
  if (!s_heapOkSetupEntry) {
    // Corruption geometry: the bad head sits at SOC_ROM_STACK_START - 0x2000 across
    // builds — exactly 8 KB below the heap's top boundary, which abuts the ROM/startup
    // stack that static init runs on. Dump the words around the canary: a downward
    // stack spill leaves 0x42xxxxxx return addresses and 0x3fcdxxxx frame pointers;
    // anything else points at a different writer.
    const uintptr_t suspect = SOC_ROM_STACK_START - 0x2000;
    const uint32_t* base = reinterpret_cast<const uint32_t*>(suspect - 0x40);
    for (int row = 0; row < 8; row++) {
      LOG_INF("MEM", "dump %08x: %08lx %08lx %08lx %08lx", static_cast<unsigned>(suspect - 0x40 + row * 16),
              static_cast<unsigned long>(base[row * 4]), static_cast<unsigned long>(base[row * 4 + 1]),
              static_cast<unsigned long>(base[row * 4 + 2]), static_cast<unsigned long>(base[row * 4 + 3]));
    }
  }
#endif
  logStartupMemory("after_hw_init");

  if (wakeupReason == HalGPIO::WakeupReason::PowerButton && !bootWakeCheck.accepted()
#if FREEINK_DEVICE_X4CLASSIC
      && !flipClockTimerWake
#endif
  ) {
    LOG_INF("BOOT", "Wake gate rejected the press (%s), returning to deep sleep",
            HalGPIO::wakeVerdictName(bootWakeCheck.verdict));
    halTiltSensor.deepSleep();
    powerManager.startDeepSleep(gpio);
    return;
  }

  // The charger-only and rejected-wake paths above deliberately retain the
  // one-shot marker. A real accepted wake or an unrelated reboot consumes it.
  if (quickWakeArmed
#if FREEINK_DEVICE_X4CLASSIC
      && !flipClockTimerWake
#endif
      && !writeQuickWakeMarker(quick_wake::MarkerMode::None)) {
    LOG_ERR("SLP", "Could not consume quick-wake state");
  }

  // Recovery firmware mode: hold left side button (BTN_UP) together with the power button at
  // boot to skip directly to the SD-card firmware update screen. Useful on devices where USB
  // flashing has been locked down (e.g. recent X3 firmware).
  bool recoveryFirmwareMode = boot_health::recoveryRequired();
  if (wakeupReason == HalGPIO::WakeupReason::PowerButton) {
    // This window sits between the wake gesture and the splash, so every millisecond here
    // is dead time on a dark screen — it measured 501-508 ms across X3 and X4, roughly
    // 15% of time-to-logo, spent to answer one yes/no question.
    //
    // The combo itself is read from fresh ADC samples (isHeldNow), which need no warm-up.
    // The loop remains only to prime the cache that isPressed() reads, because the "hold
    // Back at boot to skip resuming the reader" check further down consumes that cache and
    // nothing calls update() in between. The 5 ms debounce means a handful of passes is
    // enough; the 500 ms this replaces was not backed by any documented HalGPIO contract.
    const unsigned long primeStart = millis();
    while (millis() - primeStart < 60) {
      gpio.update();
      delay(10);
    }
    const auto recoveryButton = FREEINK_DEVICE_X4CLASSIC ? HalGPIO::BTN_DOWN : HalGPIO::BTN_UP;
    if (gpio.isHeldNow(recoveryButton)) {
      recoveryFirmwareMode = true;
      LOG_INF("MAIN", "Recovery firmware mode (%s + POWER held at boot)",
              FREEINK_DEVICE_X4CLASSIC ? "DOWN" : "UP");
    }
    markBootPhase(BootPhase::RecoverySettle);
  }

  // SD Card Initialization
  // We need 6 open files concurrently when parsing a new chapter
  if (!Storage.begin()) {
    LOG_ERR("MAIN", "SD card initialization failed");
    setupDisplayAndFonts();
    markBootPhase(BootPhase::DisplayFonts);
    activityManager.goToFullScreenMessage("SD card error", EpdFontFamily::BOLD);
    markBootPhase(BootPhase::FirstPaint);
    logBootSummary();
    return;
  }
  markBootPhase(BootPhase::SdMount);
  powerManager.beginBatteryCalibration();
  logStartupMemory("after_storage_begin");

  SETTINGS.loadFromFile();
  // Apply the global scope before display initialization so the first frame has
  // the correct polarity; reader-only mode is selected per activity later.
  display.setDarkMode(SETTINGS.darkMode == CrossPointSettings::DARK_MODE_EVERYWHERE);
  // APP_STATE is needed before display init so Quick Resume can skip the on-wake resync
  // and so the seamless-wake path can paint the LoadingIcon over the restored framebuffer.
  APP_STATE.loadFromFile();

  HalSystem::checkPanic();
  HalSystem::clearPanic();  // TODO: move this to an activity when we have one to display the panic info
  HalClock::applyTimezone(SETTINGS.timeZone);
  I18N.loadSettings();
  KOREADER_STORE.loadFromFile();
  OPDS_STORE.loadFromFile();
  WEATHER_SETTINGS.loadFromFile();
  UITheme::getInstance().reload();
  ButtonNavigator::setMappedInputManager(mappedInputManager);
  // In LandscapeCounterClockwise the front-button strip runs bottom-to-top on screen, so the
  // logical Left/Right roles (and their hints) swap to keep "previous/Up" above "next/Down".
  // See MappedInputManager::setStripReversedPredicate and issue #87.
  MappedInputManager::setStripReversedPredicate(
      [] { return renderer.getOrientation() == GfxRenderer::Orientation::LandscapeCounterClockwise; });

  markBootPhase(BootPhase::ConfigLoad);
  // First serial output only here to avoid timing inconsistencies for power button press duration verification
  LOG_DBG("MAIN", "Starting CrossPoint version " CROSSPOINT_VERSION);
  logStartupMemory("before_display_fonts");

#if FREEINK_DEVICE_X4CLASSIC
  if (flipClockTimerWake && !recoveryFirmwareMode &&
      (SETTINGS.sleepScreen == CrossPointSettings::WORD_CLOCK ||
                               SETTINGS.sleepScreen == CrossPointSettings::FLIP_CLOCK ||
       SETTINGS.sleepScreen == CrossPointSettings::CALENDAR_WEATHER_CLOCK) &&
      digitalRead(InputManager::POWER_BUTTON_PIN) != LOW) {
    // Redraw only the selected sleep artwork. In particular, avoid boot artwork,
    // reader routing, progress saves and the per-sleep NVS writes on every tick.
    if (!HalClock::restoreExternalDate() && !HalClock::isSynced()) HalClock::restore();
    setupDisplayAndFonts(/*seamless=*/true, /*skipSdFontDiscovery=*/true);
    gpio.stopInputSampler();
    deepSleepInProgress = true;
    activityManager.goToSleep(false);
    halTiltSensor.deepSleep();
    display.deepSleep();
    armFlipClockTimer();
    powerManager.startDeepSleep(gpio);
    return;
  }
#endif

  // Resolve the single boot-presentation decision. Skipping the splash also
  // skips the panel-clearing pass and the X3 initial-full-sync arming (see
  // HalDisplay::begin), so the first paint is FAST_REFRESH (~500ms) over the
  // retained frame and input dispatches against a visible UI.
  const BootResume resume = isSilentReboot              ? BootResume::Silent
                            : !APP_STATE.showBootScreen ? BootResume::QuickResume
                                                        : BootResume::Splash;
  const HomeSleepState quickSleepHome = APP_STATE.quickSleepHome;
  const GameSleepState quickSleepGame = APP_STATE.quickSleepGame;
  if (resume == BootResume::QuickResume && SETTINGS.darkMode == CrossPointSettings::DARK_MODE_READER_ONLY) {
    // The saved framebuffer is logical; restore its previous page polarity before painting it.
    display.setDarkMode(APP_STATE.lastSleepFromReader);
  }

  // Booting straight into the USB serial-transfer activity? Skip SD-font
  // discovery (only built-in UI fonts are used there) to shorten the reboot the
  // host is waiting through. Safe because that activity reboots on exit.
  const bool bootToSerialTransfer = (silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_SERIAL_TRANSFER);
  setupDisplayAndFonts(resume != BootResume::Splash, bootToSerialTransfer);
  markBootPhase(BootPhase::DisplayFonts);
  logStartupMemory("after_display_fonts");

  switch (resume) {
    case BootResume::Silent:
      // After a silent reboot the panel still shows the previous session's pixels but
      // the SDK's RED-RAM diff buffer was cleared by begin(). A FAST refresh would only
      // flip pixels the SDK *thinks* changed, leaving the old screen visible. Force the
      // first paint to HALF_REFRESH so the panel cleanly repaints; subsequent paints
      // resume FAST as normal.
      renderer.setNextDisplayRefreshMode(HalDisplay::HALF_REFRESH);
      break;
    case BootResume::QuickResume:
      // One-shot flag: re-arm the splash for the next non-quick-resume boot. Save
      // before any painting so a hang in the blocking paint path can't strand
      // us in a quick-resume-with-no-frame loop on the next boot.
      APP_STATE.showBootScreen = true;
      APP_STATE.quickSleepHome = {};
      APP_STATE.quickSleepGame = {};
      APP_STATE.saveToFile();
      if (loadSleepFrameBuffer()) {
        // Frame restored: swap the sleep moon for the loading icon.
        const auto pageHeight = renderer.getScreenHeight();
        renderer.drawImage(LoadingIcon, 0, pageHeight - LOADINGICON_HEIGHT, LOADINGICON_WIDTH, LOADINGICON_HEIGHT);
        renderer.displayBuffer(HalDisplay::HALF_REFRESH);
      } else {
        activityManager.goToBoot();  // frame file missing, fall back to the splash
      }
      break;
    case BootResume::Splash:
      activityManager.goToBoot();
      break;
  }
  // The paints above are synchronous (BootActivity::onEnter -> displayBuffer), so this
  // stamp is the moment the panel finished the waveform — i.e. when the user actually
  // sees the logo. On a power-button boot it is also the first visible feedback of any
  // kind, which is what makes the gap back to `gate` the number that matters.
  markBootPhase(BootPhase::FirstPaint);

  HalClock::setMaintenanceEnabled(SETTINGS.useClock);
  // Split checkpoints: two boots of the same firmware differed by 14780 B of free heap and, far
  // more importantly, by largest8 65524 vs 26612 at after_activity_route — and the only thing
  // that differed was the reading-stats file (1 book / 110 s vs 36 books / 100788 s). Boot min
  // free was 30044 against 69932, so the load also peaks ~40 KB transiently. That contig gap is
  // what decides whether a big chapter's section build finishes or aborts, so it needs to be
  // attributable to one of these three stores rather than inferred across boots.
  logStartupMemory("before_stores");
  RECENT_BOOKS.loadFromFile();
  logStartupMemory("after_recent_books");
  GLOBAL_BOOKMARKS.load();
  logStartupMemory("after_bookmarks");
  // READING_STATS is deliberately NOT loaded here. Nothing on the reading path needs the history
  // — the session tracker accumulates in its own members and only touches the store at book exit
  // — while keeping it resident cost, measured on X4 with 36 books, ~15 KB of heap and dropped
  // largest8 from 65524 to 26612 before the first book was even opened. Consumers load it for
  // the duration they need it (ReadingStatsStore::ScopedLoad) and release it after.
  markBootPhase(BootPhase::StoreLoad);

  if (recoveryFirmwareMode) {
    // Skip normal home/reader routing: jump straight into the SD firmware picker.
    activityManager.replaceActivity(
        std::make_unique<SdFirmwareUpdateActivity>(renderer, mappedInputManager, /*recoveryMode=*/true));
  } else if (resume == BootResume::Silent && (silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_SLEEP ||
                                              silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_SLEEP_TIMEOUT)) {
    // Sleep was requested while the framebuffers were released (web server
    // session). They exist again now — finish the interrupted sleep transition.
    // The forced HALF_REFRESH from the Silent branch above cleanly repaints the
    // panel (still showing the old session's pixels) with the sleep screen.
    LOG_INF("MAIN", "Resuming sleep transition after framebuffer-recovery reboot");
    enterDeepSleep(/*fromTimeout=*/silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_SLEEP_TIMEOUT);
    return;  // not reached — enterDeepSleep() never returns
  } else if (resume == BootResume::Silent && silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_SERIAL_TRANSFER) {
    // Reset fired while the USB transfer screen was open (host opened the port):
    // land straight back in it so the host's retried command is served.
    activityManager.goToSerialTransfer(true);
  } else if (resume == BootResume::Silent && silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_READER &&
             !APP_STATE.openEpubPath.empty()) {
    activityManager.goToReader(APP_STATE.openEpubPath);
  } else if (resume == BootResume::Silent && silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_CLOCK_SETTINGS) {
    activityManager.goToClockSettings();
  } else if (resume == BootResume::Silent && silentRebootTargetSnapshot == SILENT_REBOOT_TARGET_KOREADER_SETTINGS) {
    activityManager.goToKOReaderSettings();
  } else if (resume == BootResume::Silent) {
    // target == home (or reader with no open book): land on home — don't fall
    // through to the sleep-wake "resume reader" logic, which fires on stale
    // openEpubPath + lastSleepFromReader from a prior session.
    activityManager.goHome();
  } else if (resume == BootResume::QuickResume &&
             !mappedInputManager.isPressed(MappedInputManager::Button::Back) &&
             activityManager.resumeGameFromQuickSleep(quickSleepGame)) {
    // The one-shot route was cleared above before constructing a game.
  } else if (APP_STATE.openEpubPath.empty() || !APP_STATE.lastSleepFromReader ||
             mappedInputManager.isPressed(MappedInputManager::Button::Back) || APP_STATE.readerActivityLoadCount > 0) {
    if (resume == BootResume::QuickResume && quickSleepHome.selectorIndex >= 0) {
      activityManager.resumeHomeFromQuickSleep(quickSleepHome);
    } else {
      activityManager.goHome();
    }
  } else {
    // Clear app state to avoid getting into a boot loop if the epub doesn't load
    const auto path = APP_STATE.openEpubPath;
    APP_STATE.openEpubPath = "";
    APP_STATE.readerActivityLoadCount++;
    APP_STATE.saveToFile();
    activityManager.goToReader(path);
  }

  markBootPhase(BootPhase::ActivityRoute);
  logStartupMemory("after_activity_route");

  // Keep the leftover wake press away from the normal event system, but do not
  // hold up the first visible page while waiting for the user to release it.
  // Skip on silent reboot: the firmware triggered the restart, so the button isn't held.
  if (!isSilentReboot) {
    bootPowerReleasePending = true;
    bootPowerHighSince = 0;
  }
  // All boot-time power-button handling (which drives inputMgr.update() directly)
  // is done — hand button sampling to the background sampler so presses are caught
  // on a steady ~10ms cadence even while the loop task is busy building sections.
  gpio.startInputSampler();
  // Now that the background sampler is live, let long lib-layer tasks (cover image
  // decoders) poll for queued presses and yield so button input keeps priority.
  CooperativeAbort::setLongTaskAbortPredicate(&hasPendingButtonInput);
  // Flush any pin state transitions that occurred during boot before entering the main loop
  mappedInputManager.update();
  buttonEventManager.drain();

  // Additional startup hold guard; stable-release draining above is the primary
  // protection against reusing the wake press as a remapped awake action.
  allowSleepAt = millis() + 2000;
  logBootSummary();
  logStartupMemory("setup_complete");
#if FREEINK_DEVICE_X4CLASSIC
  const auto controller = BoardConfig::ACTIVE.displayController;
  const char* panelDriver = controller == BoardConfig::DisplayController::UC8179 ? "UC8179"
                            : controller == BoardConfig::DisplayController::UC8279 ? "UC8279"
                                                                                  : "SSD1677";
  LOG_INF("EPD", "X4 Classic panel: %s, variant 0x%02x", panelDriver,
          static_cast<unsigned>(BoardConfig::ACTIVE.displayControllerVariant));
#endif
}

void loop() {
  static unsigned long maxLoopDuration = 0;
  const unsigned long loopStartTime = millis();
  static unsigned long lastMemPrint = 0;
  static int lastObservedBatteryPercent = -1;

  gpio.update();
  if (activityManager.currentOwnsStorageForUsbDrive()) {
    buttonEventManager.update(activityManager.hasFastBackExit());
    activityManager.loop();
    delay(10);
    return;
  }
  powerManager.pollBatteryPercentage();
  const int observedBatteryPercent = static_cast<int>(powerManager.getBatteryPercentage());
  const bool batteryPercentChanged =
      lastObservedBatteryPercent >= 0 && observedBatteryPercent != lastObservedBatteryPercent;
  lastObservedBatteryPercent = observedBatteryPercent;
  buttonEventManager.update(activityManager.hasFastBackExit());
  serviceBootPowerRelease();
  HalClock::updatePeriodic(SETTINGS.ntpServer);
  halTiltSensor.update(static_cast<CrossPointTiltPageTurn::Value>(SETTINGS.tiltPageTurn),
                       static_cast<CrossPointOrientation::Value>(SETTINGS.orientation),
                       activityManager.isReaderActivity(), SETTINGS.tiltDirection);

  renderer.setFadingFix(SETTINGS.fadingFix && !gpio.deviceIsX4Classic());
  // The active reader owns per-book darkness. Do not overwrite it from
  // the main loop while the render task is painting individual glyphs.

  // Re-emit the boot summary when the serial link comes up. A power-up from deep sleep
  // re-enumerates USB, so a monitor attached across the wake misses everything setup()
  // printed — including the trace itself, which is the one line worth having.
  //
  // Strictly bounded, because `Serial` is not a reliable connect signal: HWCDC flips
  // itself to "disconnected" whenever its TX ring doesn't drain within the tx timeout
  // (see the buffer-sizing comment in setup()), which on a busy boot flaps several times
  // a second and once produced eight copies of this summary. The cap keeps a flapping
  // link from spamming the log while still catching a monitor attached late; anything
  // later than that is what `CMD:BOOTLOG` is for.
  {
    // Seeded true because setup() just emitted the summary: if the link was already up
    // then, this must not fire again on the first tick. A battery boot clears it on that
    // same tick (Serial is false), so a cable plugged in later still produces the edge.
    static bool serialWasUp = true;
    static uint8_t bootSummaryRepeats = 0;
    constexpr uint8_t MAX_BOOT_SUMMARY_REPEATS = 2;
    const bool serialIsUp = static_cast<bool>(Serial);
    if (serialIsUp && !serialWasUp && bootSummaryRepeats < MAX_BOOT_SUMMARY_REPEATS) {
      bootSummaryRepeats++;
      logBootSummary();
    }
    serialWasUp = serialIsUp;
  }

  if (Serial && millis() - lastMemPrint >= 10000) {
    // Keep runtime log lightweight: ESP.getMaxAllocHeap() walks heap metadata
    // and has triggered interrupt WDTs under heavy allocation churn.
    // CPU MHz included so the power-saving state (10 = idle low-power /
    // waveform wait, 160 = normal) is visible in a steady-state log.
    LOG_INF("MEM", "Free: %d bytes, Total: %d bytes, Min Free: %d bytes, CPU: %lu MHz", ESP.getFreeHeap(),
            ESP.getHeapSize(), ESP.getMinFreeHeap(), static_cast<unsigned long>(getCpuFrequencyMhz()));
    // Right-sizing aid for the background button sampler task (2 KB allocated).
    // High-water is the min free stack ever seen; shrink the xTaskCreate size if
    // this stays comfortably high across a session.
    LOG_INF("MEM", "btnSampler stack high-water=%u bytes free (min ever)",
            static_cast<unsigned>(gpio.samplerStackHighWater()));
#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
    // loop() runs on the Arduino loopTask (8 KB stack), which also drives the reader's
    // sliced background section builds (serviceBackgroundWork → createSectionFile /
    // HTML parse / image dimension reads). That task is NOT covered by the render-task
    // stack instrumentation, yet is an equally plausible source of a stack-into-heap
    // spill (the original crash SP sat against SOC_ROM_STACK_START). High-water is the
    // minimum free stack ever seen by this task (bytes); a small/shrinking value here
    // would point the finger at the loop task rather than the render task.
    LOG_INF("MEM", "loopTask stack high-water=%u bytes free (min ever)",
            static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
#endif
    lastMemPrint = millis();
  }

  // Handle incoming serial commands,
  // nb: we use logSerial from logging to avoid deprecation warnings.
  // Skip while an activity owns the serial input (e.g. the USB serial
  // file-transfer activity): it drives a binary protocol on logSerial and this
  // line reader would otherwise steal bytes from its stream.
  if (logSerial.available() > 0 && !activityManager.currentOwnsSerialInput()) {
    String line = logSerial.readStringUntil('\n');
    if (line.startsWith("CMD:")) {
      String cmd = line.substring(4);
      cmd.trim();
      if (cmd == "SCREENSHOT") {
        RenderLock captureLock;
        activityManager.prepareFramebufferForCapture();
        uint8_t* buf = display.getFrameBuffer();
        if (buf) {
          const uint16_t width = display.getDisplayWidth();
          const uint16_t height = display.getDisplayHeight();
          const uint32_t bufferSize = display.getBufferSize();
          logSerial.printf("SCREENSHOT_START:%d:%d:%d\n", width, height, bufferSize);
          if (!display.isDarkMode()) {
            logSerial.write(buf, bufferSize);
          } else {
            uint8_t output[64];
            uint32_t sent = 0;
            while (sent < bufferSize) {
              const size_t chunk = std::min<uint32_t>(sizeof(output), bufferSize - sent);
              for (size_t i = 0; i < chunk; ++i) output[i] = static_cast<uint8_t>(~buf[sent + i]);
              logSerial.write(output, chunk);
              sent += chunk;
            }
          }
          logSerial.printf("SCREENSHOT_END\n");
        } else {
          // Framebuffers are released during the web server session — nothing to send.
          logSerial.printf("SCREENSHOT_ERROR:framebuffer released\n");
        }
      }
#if FREEINK_DEVICE_X4CLASSIC
      else if (cmd == "COVER_CHECK" && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        RenderLock coverDiagnosticLock;
        powerManager.setPowerSaving(false);
        logSerial.println(checkClassicRegressionCover().c_str());
      }
      else if (cmd == "LUA_INSTALL_TEST" && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        RenderLock appInstallDiagnosticLock;
        powerManager.setPowerSaving(false);
        logSerial.println(LuaGameActivity::installYogaForTest(renderer).c_str());
      }
      else if (cmd.startsWith("APP_INSTALL ") && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        const std::string id=cmd.substring(12).c_str();
        if(id=="sudoku" || id=="sokoban" || id=="hangman" || id=="delve" || id=="casefiles" || id=="lamplighter"){
          RenderLock appInstallDiagnosticLock;powerManager.setPowerSaving(false);
          logSerial.println(LuaGameActivity::installYogaForTest(renderer,id).c_str());
        }
      }
      else if (cmd.startsWith("APP_OPEN ") && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        const std::string id=cmd.substring(9).c_str();
        if(id=="sudoku" || id=="sokoban" || id=="hangman" || id=="delve" || id=="casefiles" || id=="lamplighter"){
          powerManager.setPowerSaving(false);
          const std::string title=id=="lamplighter"?"Электросеть":id=="casefiles"?"Дело №":id=="delve"?"Delve":id=="sudoku"?"Судоку":id=="sokoban"?"Сокобан":"Виселица";
          activityManager.replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInputManager,"/games/apps/"+id+".pga",title,"ru",true));
        }
      }
      else if (cmd == "LUA_INSTALL_KAKURO" && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        RenderLock appInstallDiagnosticLock;
        powerManager.setPowerSaving(false);
        logSerial.println(LuaGameActivity::installYogaForTest(renderer,"kakuro").c_str());
      }
      else if (cmd == "LUA_OPEN_KAKURO" && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        powerManager.setPowerSaving(false);
        activityManager.replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInputManager,"/games/apps/kakuro.pga","Какуро","ru",true));
      }
      else if (cmd == "LUA_INSTALL_FIFTEEN" && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        RenderLock appInstallDiagnosticLock;
        powerManager.setPowerSaving(false);
        logSerial.println(LuaGameActivity::installYogaForTest(renderer,"fifteen").c_str());
      }
      else if (cmd == "LUA_OPEN_FIFTEEN" && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        powerManager.setPowerSaving(false);
        activityManager.replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInputManager,"/games/apps/fifteen.pga","Пятнашки","ru",true));
      }
      else if (cmd == "LUA_OPEN_YOGA" && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        logSerial.println("LUA_OPEN:REQUEST");
        activityManager.replaceActivity(std::make_unique<LuaGameActivity>(renderer,mappedInputManager,"/games/apps/yoga.pga","Йога","ru",true));
      }
      else if (cmd == "LUA_CHECK" && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        RenderLock appDiagnosticLock;
        powerManager.setPowerSaving(false);
        logSerial.println(LuaGameActivity::checkInstalledYoga().c_str());
      }
      else if (cmd == "ZORK_INSTALL" && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        RenderLock storyInstallDiagnosticLock;
        powerManager.setPowerSaving(false);
        logSerial.println(LuaGameActivity::installYogaForTest(renderer,"zork1-ru").c_str());
      }
      else if (cmd == "ZORK_OPEN" && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        powerManager.setPowerSaving(false);
        activityManager.replaceActivity(std::make_unique<TextAdventureActivity>(renderer,mappedInputManager,"/games/textadv/zork1-ru.pgt","Зорк I: Великая подземная империя","ru"));
      }
      else if (cmd == "TEXTADV_CHECK" && std::strstr(CROSSPOINT_VERSION, "game-store-test")) {
        RenderLock storyDiagnosticLock;
        powerManager.setPowerSaving(false);
        logSerial.println(TextAdventureActivity::checkInstalledPackage(renderer, mappedInputManager).c_str());
      }
#endif
      else if (cmd == "BOOTLOG") {
        // On-demand replay of this session's boot summary, for when the monitor was
        // attached too late to catch it and the automatic repeats are used up.
        logBootSummary();
      }
    }
  }

  // Check for any user activity (button press or release) or active background work
  static unsigned long lastActivityTime = millis();
  // isAnyPressed() alongside the edge checks: a button that is DOWN produces no press/release
  // edges, so an edge-only test reads a held finger as an idle device. With IDLE_DOWNCLOCK_MS at
  // 500 ms and ButtonEventManager's long-press at 1000 ms, every long press used to cross the
  // idle threshold mid-hold — the CPU dropped to 10 MHz and the action the long press triggered
  // then ran there. Harmless for most actions, fatal for one: a long press that brings WiFi up
  // (reader -> KOReader sync) reached WiFi.begin() at 10 MHz and wedged. Holding a button is
  // user activity by any reasonable reading, so count it as such.
  if (gpio.wasAnyPressed() || gpio.wasAnyReleased() || gpio.isAnyPressed() || halTiltSensor.hadActivity() ||
      activityManager.preventAutoSleep()) {
    lastActivityTime = millis();         // Reset inactivity timer
    powerManager.setPowerSaving(false);  // Restore normal CPU frequency on user activity
  }

  static bool screenshotButtonsReleased = true;
  if (gpio.isPressed(HalGPIO::BTN_POWER) && gpio.isPressed(HalGPIO::BTN_DOWN)) {
    if (screenshotButtonsReleased) {
      screenshotButtonsReleased = false;
      {
        RenderLock lock;
        // The reader may have left a pre-rendered next page in the frame buffer; ask the
        // current activity to redraw the visible page first so the screenshot matches the screen.
        activityManager.prepareFramebufferForCapture();
        ScreenshotUtil::takeScreenshot(renderer);
      }
      // Discard the POWER+DOWN presses so they don't fire Short/Long events
      // (e.g. page turn, sleep) once the user releases the combo.
      buttonEventManager.drain();
    }
    return;
  } else {
    screenshotButtonsReleased = true;
  }

  const unsigned long sleepTimeoutMs = SETTINGS.getSleepTimeoutMs();
  if (millis() - lastActivityTime >= sleepTimeoutMs && gaugeSleepRetryDue()) {
    LOG_DBG("SLP", "Auto-sleep triggered after %lu ms of inactivity", sleepTimeoutMs);
    enterDeepSleep(/*fromTimeout=*/true);
    // This should never be hit as `enterDeepSleep` calls esp_deep_sleep_start
    return;
  }

  // Refresh the battery icon when USB is plugged or unplugged.
  // Placed after sleep guards so we never queue a render that won't be processed.
  if (gpio.wasUsbStateChanged()) {
    activityManager.requestUpdate();
  } else if (batteryPercentChanged && SETTINGS.statusBarBattery &&
             ReaderIdleRefreshPolicy::redrawOnBatteryChange(gpio.deviceIsX4(), gpio.deviceIsX4Classic())) {
    // X4/Classic battery changes must not repaint an idle page every few seconds.
    // Cached battery readings still update; UI values refresh on user actions.
    activityManager.requestUpdate();
  }

  // Dispatch globally-configured button actions before handing control to the activity.
  // Only non-Default actions are intercepted here; Default falls through to the activity.
  {
    using BA = CrossPointSettings::BUTTON_ACTION;
    using B = MappedInputManager::Button;
    auto actionFor = [&](const ButtonEventManager::ButtonEvent& ev) -> uint8_t {
      switch (ev.button) {
        case B::Back:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return SETTINGS.btnShortBack;
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoubleBack;
            case ButtonEventManager::PressType::Long:
              return SETTINGS.btnLongBack;
          }
          break;
        case B::Confirm:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return SETTINGS.btnShortConfirm;
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoubleConfirm;
            case ButtonEventManager::PressType::Long:
              return SETTINGS.btnLongConfirm;
          }
          break;
        case B::Left:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return SETTINGS.btnShortLeft;
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoubleLeft;
            case ButtonEventManager::PressType::Long:
              return SETTINGS.btnLongLeft;
          }
          break;
        case B::Right:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return SETTINGS.btnShortRight;
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoubleRight;
            case ButtonEventManager::PressType::Long:
              return SETTINGS.btnLongRight;
          }
          break;
        case B::PageBack:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return SETTINGS.btnShortPageBack;
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoublePageBack;
            case ButtonEventManager::PressType::Long:
              return SETTINGS.btnLongPageBack;
          }
          break;
        case B::PageForward:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return SETTINGS.btnShortPageForward;
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoublePageForward;
            case ButtonEventManager::PressType::Long:
              return SETTINGS.btnLongPageForward;
          }
          break;
        case B::Power:
          switch (ev.type) {
            case ButtonEventManager::PressType::Short:
              return CrossPointSettings::resolvedPowerAction(SETTINGS.btnShortPower);
            case ButtonEventManager::PressType::Double:
              return SETTINGS.btnDoublePower;
            case ButtonEventManager::PressType::Long:
              return CrossPointSettings::resolvedPowerAction(SETTINGS.btnLongPower);
          }
          break;
        default:
          break;  // Up/Down are the PageBack/PageForward buttons under their list-navigation
                  // names. The FSM emits both names for one press, and the PageBack/PageForward
                  // event above already carries the configured action — so these fall through
                  // to the activity, which is what list-style activities match on.
      }
      return BA::BTN_DEFAULT;
    };
    // Reader-scoped actions are only meaningful inside the reader (they funnel through
    // dispatchButtonAction(), a no-op elsewhere). When such an action is configured on a
    // button but we are NOT in the reader, intercepting it would silently SWALLOW the
    // event — shadowing the current activity's own built-in handling for that button
    // (e.g. RecentBooks long-Left=remove / long-Right=info, which defaulted to
    // BTN_PREV_SECTION / BTN_NEXT_SECTION). Outside the reader we must let the original
    // (button, pressType) event fall through to the activity instead.
    auto isReaderScopedAction = [](uint8_t a) {
      switch (static_cast<BA>(a)) {
        case BA::BTN_PAGE_FORWARD:
        case BA::BTN_PAGE_BACK:
        case BA::BTN_PAGE_FORWARD_10:
        case BA::BTN_PAGE_BACK_10:
        case BA::BTN_OPEN_TOC:
        case BA::BTN_STAR_PAGE:
        case BA::BTN_FOOTNOTES:
        case BA::BTN_NEXT_SECTION:
        case BA::BTN_PREV_SECTION:
        case BA::BTN_EXIT_READER:
        case BA::BTN_READER_MENU:
        case BA::BTN_TOGGLE_BIONIC_READING:
        case BA::BTN_KOREADER_SYNC:
        case BA::BTN_KOREADER_PULL:
        case BA::BTN_KOREADER_PUSH:
        case BA::BTN_CYCLE_FONT_SIZE:
        case BA::BTN_CYCLE_ORIENTATION:
        case BA::BTN_QUICK_OVERRIDES:
        case BA::BTN_CREATE_CLIPPING:
        case BA::BTN_DICTIONARY_LOOKUP:
        case BA::BTN_DICTIONARY_SELECT:
          return true;
        default:  // BTN_GO_HOME / BTN_SLEEP / BTN_FORCE_*_REFRESH / BTN_OPEN_BOOKMARKS / BTN_IGNORE are global
          return false;
      }
    };
    ButtonEventManager::ButtonEvent ev;
    std::vector<ButtonEventManager::ButtonEvent> defaultEvents;
    defaultEvents.reserve(8);
    while (buttonEventManager.consumeEvent(ev)) {
      // The wake press is drained until stable release. Retain the startup
      // hold guard as well, including when a custom action replaces Sleep.
      if (ev.button == B::Power && ev.type == ButtonEventManager::PressType::Long && millis() < allowSleepAt) continue;
      if (ev.button == B::Back && ev.type == ButtonEventManager::PressType::Long && activityManager.handleLongBack())
        continue;
      const uint8_t action = actionFor(ev);
      // Fall through to the activity when the event has no global effect here: either an
      // explicit Default mapping, or a reader-scoped action while not in the reader.
      if (action == BA::BTN_DEFAULT || (isReaderScopedAction(action) && !activityManager.isReaderActivity())) {
        defaultEvents.push_back(ev);
        continue;
      }

      switch (static_cast<BA>(action)) {
        case BA::BTN_PAGE_FORWARD:
          activityManager.dispatchButtonAction(BA::BTN_PAGE_FORWARD);
          break;
        case BA::BTN_PAGE_BACK:
          activityManager.dispatchButtonAction(BA::BTN_PAGE_BACK);
          break;
        case BA::BTN_PAGE_FORWARD_10:
          activityManager.dispatchButtonAction(BA::BTN_PAGE_FORWARD_10);
          break;
        case BA::BTN_PAGE_BACK_10:
          activityManager.dispatchButtonAction(BA::BTN_PAGE_BACK_10);
          break;
        case BA::BTN_GO_HOME:
          activityManager.goHome();
          break;
        case BA::BTN_SLEEP:
          enterDeepSleep();
          return;  // enterDeepSleep() never returns, but return here to stop processing
        case BA::BTN_FORCE_REFRESH: {
          // In the reader, route through the activity so it re-displays the CURRENT page in
          // the requested mode (a raw displayBuffer() here can flush a Background-A pre-render
          // of the next page, which looks like a page turn). Elsewhere, raw-flush is correct.
          if (activityManager.isReaderActivity()) {
            activityManager.dispatchButtonAction(BA::BTN_FORCE_REFRESH);
          } else {
            RenderLock lock;
            renderer.displayBuffer(HalDisplay::HALF_REFRESH);
          }
          break;
        }
        case BA::BTN_FORCE_FAST_REFRESH: {
          if (activityManager.isReaderActivity()) {
            activityManager.dispatchButtonAction(BA::BTN_FORCE_FAST_REFRESH);
          } else {
            RenderLock lock;
            renderer.displayBuffer(HalDisplay::FAST_REFRESH);
          }
          break;
        }
        case BA::BTN_OPEN_TOC:
          activityManager.dispatchButtonAction(BA::BTN_OPEN_TOC);
          break;
        case BA::BTN_OPEN_BOOKMARKS:
          activityManager.goToGlobalBookmarks();
          break;
        case BA::BTN_STAR_PAGE:
          activityManager.dispatchButtonAction(BA::BTN_STAR_PAGE);
          break;
        case BA::BTN_FOOTNOTES:
          activityManager.dispatchButtonAction(BA::BTN_FOOTNOTES);
          break;
        case BA::BTN_NEXT_SECTION:
          activityManager.dispatchButtonAction(BA::BTN_NEXT_SECTION);
          break;
        case BA::BTN_PREV_SECTION:
          activityManager.dispatchButtonAction(BA::BTN_PREV_SECTION);
          break;
        case BA::BTN_EXIT_READER:
          activityManager.dispatchButtonAction(BA::BTN_EXIT_READER);
          break;
        case BA::BTN_READER_MENU:
          activityManager.dispatchButtonAction(BA::BTN_READER_MENU);
          break;
        case BA::BTN_KOREADER_SYNC:
          activityManager.dispatchButtonAction(BA::BTN_KOREADER_SYNC);
          break;
        case BA::BTN_KOREADER_PULL:
          activityManager.dispatchButtonAction(BA::BTN_KOREADER_PULL);
          break;
        case BA::BTN_KOREADER_PUSH:
          activityManager.dispatchButtonAction(BA::BTN_KOREADER_PUSH);
          break;
        case BA::BTN_TOGGLE_BIONIC_READING:
          activityManager.dispatchButtonAction(BA::BTN_TOGGLE_BIONIC_READING);
          break;
        case BA::BTN_CYCLE_FONT_SIZE:
          activityManager.dispatchButtonAction(BA::BTN_CYCLE_FONT_SIZE);
          break;
        case BA::BTN_CYCLE_ORIENTATION:
          activityManager.dispatchButtonAction(BA::BTN_CYCLE_ORIENTATION);
          break;
        case BA::BTN_QUICK_OVERRIDES:
          activityManager.dispatchButtonAction(BA::BTN_QUICK_OVERRIDES);
          break;
        case BA::BTN_CREATE_CLIPPING:
          activityManager.dispatchButtonAction(BA::BTN_CREATE_CLIPPING);
          break;
        case BA::BTN_DICTIONARY_LOOKUP:
          activityManager.dispatchButtonAction(BA::BTN_DICTIONARY_LOOKUP);
          break;
        case BA::BTN_DICTIONARY_SELECT:
          activityManager.dispatchButtonAction(BA::BTN_DICTIONARY_SELECT);
          break;
        case BA::BTN_IGNORE:
          // Explicit "do nothing": swallow the event so neither a global action nor the
          // activity's built-in behaviour fires. A press that produced a Long emits no
          // Short, so a long-press mapped to Ignore is fully inert — the release cannot
          // leak through as a page turn.
          break;
        default:
          break;
      }
    }

    for (auto it = defaultEvents.rbegin(); it != defaultEvents.rend(); ++it) {
      buttonEventManager.pushEventFront(it->button, it->type);
    }
  }

  // Optional X3 gauge work follows global commands. In particular a queued
  // sleep must not start a fresh configuration step only to cancel it below.
  // Already-started gauge changes still go through enterDeepSleep's verified
  // cleanup before the device can sleep.
  if (gpio.deviceIsX3() && powerManager.isGaugeCapacityLoadPending() && !RenderLock::peek() &&
      !gpio.isPressed(HalGPIO::BTN_POWER) && !buttonEventManager.isShortPending(MappedInputManager::Button::Power)) {
    RenderLock lock;
    powerManager.loadGaugeCapacity();
  }

  const unsigned long activityStartTime = millis();
  activityManager.loop();
  boot_health::tick(activityManager.isRenderActive());
  const unsigned long activityDuration = millis() - activityStartTime;

  const unsigned long loopDuration = millis() - loopStartTime;
  if (loopDuration > maxLoopDuration) {
    maxLoopDuration = loopDuration;
    if (maxLoopDuration > 50) {
      LOG_DBG("LOOP", "New max loop duration: %lu ms (activity: %lu ms)", maxLoopDuration, activityDuration);
    }
  }

  // Add delay at the end of the loop to prevent tight spinning
  // When an activity requests skip loop delay (e.g., webserver running), use yield() for faster response
  // Otherwise, use longer delay to save power
  if (activityManager.skipLoopDelay()) {
    powerManager.setPowerSaving(false);  // Make sure we're at full performance when skipLoopDelay is requested
    yield();                             // Give FreeRTOS a chance to run tasks, but return immediately
  } else {
    if (millis() - lastActivityTime >= HalPowerManager::IDLE_POWER_SAVING_MS) {
      // If we've been inactive for a while, increase the delay to save power
      powerManager.setPowerSaving(true);  // Lower CPU frequency after extended inactivity
      delay(50);
    } else {
      // Short delay to prevent tight loop while still being responsive
      delay(10);
    }
  }
}
