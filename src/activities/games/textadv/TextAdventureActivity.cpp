#include "ZorkMapNavigation.h"
#include "ZorkRewards.h"
#include "TextAdventureActivity.h"
#include "BoundedBufferedReader.h"
#include "FastTranslationTableReader.h"
#include "ReplyPagination.h"
#include "DescribedMapExits.h"
#include "Zork2RoomShape.h"
#include "Zork2MapRenderer.h"
#include "TextAdventureSaveFiles.h"
#include "TextAdventureSleepView.h"
#include "TextAdventureSaveSlots.h"
#include "TextAdventureCommands.h"
#include "TextAdventureVocabulary.h"
#include "CommandChipLayout.h"
#include "TextAdventureChoiceOrder.h"
#include "PlanetfallOrder.h"
#include "ZorkCommandVocabulary.h"
#if FREEINK_DEVICE_X4CLASSIC
#include "ZorkMapRenderer.h"
#include "ZorkCommandScope.h"
#include "ZorkCommandActions.h"
#endif

#if FREEINK_DEVICE_X4CLASSIC
#include <HalStorage.h>
#include <ArduinoJson.h>
#include "TextAdventureLocale.h"
#include "ZorkPackageData.h"
#include <esp_heap_caps.h>
#include <I18n.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <cstring>
#include <utility>

#include "UiFonts.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr size_t MaxStoryBytes = 512 * 1024;
constexpr size_t MaxPackageBytes = 2 * 1024 * 1024;
constexpr size_t MaxSaveBytes = 1024 * 1024;
constexpr size_t MaxTranscriptBytes = 24000;
constexpr size_t MaxCommandBytes = 160;
constexpr int CommandFont = UI_10_FONT_ID;
using ExternalBytes = std::vector<uint8_t, textadv::ExternalAllocator<uint8_t>>;
template<class Bytes> uint32_t checksum(const Bytes& bytes, size_t length) {
  uint32_t value = 2166136261u;
  for (size_t i = 0; i < length; ++i) value = (value ^ bytes[i]) * 16777619u;
  return value;
}
template<class Bytes> void put(Bytes& bytes, uint32_t value) {
  for (int i = 0; i < 4; ++i) bytes.push_back(static_cast<uint8_t>(value >> (i * 8)));
}
template<class Bytes> uint32_t get(const Bytes& bytes, size_t at) {
  uint32_t result = 0;
  for (int i = 0; i < 4; ++i) result |= uint32_t(bytes[at + i]) << (i * 8);
  return result;
}
template<class Bytes> bool readFile(const std::string& path, Bytes& bytes, size_t limit) {
  HalFile file;
  if (!Storage.openFileForRead("TEXTADV", path.c_str(), file) || file.size() < 1 || file.size() > limit) return false;
  bytes.resize(static_cast<size_t>(file.size()));
  return file.read(bytes.data(), bytes.size()) == static_cast<int>(bytes.size());
}
void eraseLastCharacter(std::string& value) {
  if (value.empty()) return;
  size_t at = value.size() - 1;
  while (at && (static_cast<uint8_t>(value[at]) & 0xc0) == 0x80) --at;
  value.erase(at);
}
std::string storyId(const std::string& path) {
  const auto slash = path.find_last_of('/');
  auto id = path.substr(slash == std::string::npos ? 0 : slash + 1);
  const auto dot = id.find_last_of('.');
  if (dot != std::string::npos) id.resize(dot);
  if (id.empty() || id.size() > 48) return {};
  for (unsigned char c : id) if (!std::isalnum(c) && c != '_' && c != '-') return {};
  return id;
}
}

// Large locale resources and the translation index live in external RAM.
namespace {
struct ExternalJsonAllocator final : ArduinoJson::Allocator {
  void* allocate(size_t size) override { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
  void deallocate(void* ptr) override { heap_caps_free(ptr); }
  void* reallocate(void* ptr, size_t size) override { return heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
};
}
struct TextAdventureActivity::Locale {
  struct Entry { uint32_t address; uint32_t offset; };
  ExternalJsonAllocator allocator;
  JsonDocument document{&allocator};
  std::vector<Entry, textadv::ExternalAllocator<Entry>> entries;
  std::vector<char, textadv::ExternalAllocator<char>> text;
  const char* lookup(uint32_t address) const {
    const auto found = std::lower_bound(entries.begin(), entries.end(), address,
        [](const Entry& entry, uint32_t key) { return entry.address < key; });
    return found != entries.end() && found->address == address ? text.data() + found->offset : nullptr;
  }
};
TextAdventureActivity::~TextAdventureActivity() = default;

std::string TextAdventureActivity::checkInstalledPackage(GfxRenderer& renderer, MappedInputManager& input) {
  const auto previousData=textadv_ui::zorkpackage::snapshot();
  struct RestoreData { textadv_ui::zorkpackage::Snapshot data; ~RestoreData(){textadv_ui::zorkpackage::bind(std::move(data));} } restore{previousData};
  TextAdventureActivity probe(renderer, input, "/games/textadv/zork1-ru.pgt", "Зорк I", "ru");
  if (!probe.loadStory()) return "TEXTADV_CHECK:FAIL " + probe.errorMessage;
  for (unsigned slice = 0; slice < 1000; ++slice) {
    const auto state = probe.machine.run(2000);
    if (state == textadv::ZMachine::State::Running) { delay(1); continue; }
    if (state == textadv::ZMachine::State::Error) return "TEXTADV_CHECK:FAIL " + probe.machine.error();
    const auto output = probe.machine.takeOutput();
    if (state != textadv::ZMachine::State::Input || output.find("Вы стоите") == std::string::npos)
      return "TEXTADV_CHECK:FAIL unexpected initial reply";
    if(!probe.hasZorkAtlas() || textadv_ui::zorkcommands::Actions.empty() || textadv_ui::zorkscope::Nouns.empty())
      return "TEXTADV_CHECK:FAIL missing external resources";
    const auto scope=textadv_ui::zorkscope::currentScope(probe.machine);
    if(scope.words.empty())return "TEXTADV_CHECK:FAIL empty object scope";
    return "TEXTADV_CHECK:PASS resources=sd rooms="+std::to_string(textadv_ui::zork1atlas::PlaceCount)+
           " areas="+std::to_string(textadv_ui::zork1atlas::areaCount())+
           " map="+(textadv_ui::zork1atlas::schematic()?std::string("schematic"):std::string("legacy"))+
           " actions="+std::to_string(textadv_ui::zorkcommands::Actions.size())+
           " scope="+std::to_string(scope.words.size())+" locale=ru location=" + probe.machine.statusLeft() +
           " output_bytes=" + std::to_string(output.size());
  }
  return "TEXTADV_CHECK:FAIL instruction budget";
}

TextAdventureActivity::TextAdventureActivity(GfxRenderer& renderer, MappedInputManager& input,
                                             std::string path, std::string title, std::string language, std::string view)
    : Activity("TextAdventure", renderer, input), storyPath(std::move(path)),
      storyTitle(std::move(title)), storyLanguage(std::move(language)), sleepView(std::move(view)) {
  const auto id = storyId(storyPath);
  savePath = id.empty() ? "" : "/games/textadv/saves/" + id + ".save";
  if (storyTitle.empty()) {
    storyTitle = id == "zork1" ? "Zork I" : id == "zork2" ? "Zork II" : id == "zork3" ? "Zork III" : id;
  }
  keyboardRussian = storyLanguage == "ru";
}

std::string TextAdventureActivity::quickSleepView() const {
  if (!loaded || progressBlocked || busy || jumpToReply || screen != Screen::Reading) return {};
  auto view = textadv_ui::sleepview::encode(transcript, replyStart, page);
  if (!view.empty() && scene != 0) view = "AR" + std::string(1, char(64+scene)) + ":" + view;
  return view;
}

void TextAdventureActivity::onEnter() {
  Activity::onEnter();
  LOG_INF("TEXTADV", "Before load internal=%u largest=%u", unsigned(ESP.getFreeHeap()), unsigned(ESP.getMaxAllocHeap()));
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  const uint32_t started = millis();
  uint32_t loadMs = 0;
  if (loadStory()) {
    loadMs = millis() - started;
    uint8_t sleepingScene = 0;
    if (!art.entries.empty()) {
      const auto path = savePath + ".illustrations";
      illustrations = !Storage.exists(path.c_str()) || Storage.readFile(path.c_str()) != "0";
      fullscreen = illustrations && sleepView.empty() ? art.find(storyart::Cover,0) : 0;
      showCover = fullscreen != 0;
      if (sleepView.size()>4 && sleepView.compare(0,2,"AR")==0 && sleepView[3]==':') {
        if (art.inlineScene(sleepView[2]-64)) sleepingScene = sleepView[2]-64;
        sleepView.erase(0,4);
      }
    }
    if (!restoreProgress()) {
      if (textadv_save::automaticExists(savePath)) {
        progressBlocked = true; busy = false; screen = Screen::Menu;
        notice = "Не удалось восстановить игру. Выберите сохранение; прежние файлы не изменены.";
        LOG_ERR("TEXTADV", "Automatic continuation rejected; new game and overwrite blocked");
      } else {
        busy = true;
        processingSince = millis();
      }
    } else if (textadv_ui::sleepview::decode(sleepView, transcript, replyStart, page)) {
      if (illustrations) scene = sleepingScene;
      jumpToReply = false;
      LOG_INF("TEXTADV", "Quick sleep reading page restored=%d reply=%u", page, unsigned(replyStart));
    }
  }
  if (progressBlocked) showCover = false;
  sleepView.clear();
  LOG_INF("TEXTADV", "After load internal=%u largest=%u", unsigned(ESP.getFreeHeap()), unsigned(ESP.getMaxAllocHeap()));
  LOG_INF("TEXTADV", "Enter loaded=%d load=%ums restore=%ums total=%ums", loaded,
          loadMs, millis() - started - loadMs, millis() - started);
  requestUpdate();
}
void TextAdventureActivity::onExit() {
  if (loaded) saveProgress();
  textadv_ui::zorkpackage::clear();
  Activity::onExit();
}
bool TextAdventureActivity::loadStory() {
  const uint32_t started = millis();
  HalFile file;
  uint8_t header[12]{};
  if (savePath.empty() || storyPath != "/games/textadv/" + storyId(storyPath) + ".pgt" ||
      !Storage.openFileForRead("TEXTADV", storyPath.c_str(), file) ||
      file.size() < 76 || file.size() > MaxPackageBytes || file.read(header, sizeof(header)) != sizeof(header) ||
      header[0] != 'P' || header[1] != 'G' || header[2] != 'T' || (header[3] != '1' && header[3] != '2')) {
    errorMessage = "Не удалось открыть пакет истории на SD-карте. Вернитесь в каталог и установите её заново.";
    screen = Screen::Error;
    return false;
  }
  const auto read32 = [](const uint8_t* b) { return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24; };
  const auto storyBytes = read32(header + 4), localeBytes = read32(header + 8);
  if (storyBytes < 64 || storyBytes > MaxStoryBytes || localeBytes < 2 || localeBytes > 1024 * 1024 ||
      uint64_t(storyBytes) + localeBytes + 12 > file.size() ||
      (header[3]=='1' && storyBytes+localeBytes+12 != file.size())) {
    errorMessage = "Некорректный размер пакета истории"; screen = Screen::Error; return false;
  }
  // Keep enough external memory for the story, working copy and JSON tree before
  // their allocators run. The normal error screen is preferable to an OOM reset.
  const size_t externalBudget = size_t(storyBytes) * 2 + size_t(localeBytes) * 5 + 131072;
  if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < externalBudget ||
      heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) < storyBytes) {
    errorMessage = "Недостаточно свободной памяти для истории. Закройте игру и перезапустите ридер.";
    screen = Screen::Error; return false;
  }
  ExternalBytes bytes(storyBytes);
  if (file.read(bytes.data(), bytes.size()) != static_cast<int>(bytes.size()) || !machine.loadExternal(std::move(bytes))) {
    errorMessage = "Не удалось запустить историю: " + machine.error(); screen = Screen::Error; return false;
  }
  machine.setEchoInput(false);
  observedRestartGeneration = machine.restartGeneration();
  const uint32_t storyLoadedAt = millis();
  locale.reset(new Locale());
  textadv::BoundedBufferedReader reader{file, localeBytes};
  std::vector<char, textadv::ExternalAllocator<char>> json(localeBytes);
  if (reader.readBytes(json.data(), json.size()) != json.size()) {
    errorMessage = "Не удалось прочитать перевод истории"; screen = Screen::Error; return false;
  }
  art.entries.clear();
  if (header[3]=='2' && !art.load(file,12+storyBytes+localeBytes)) {
    errorMessage = "Повреждён раздел иллюстраций"; screen = Screen::Error; return false;
  }
  // Parsing thousands of unrelated strings into one ArduinoJson object makes
  // both duplicate-key lookup and string deduplication quadratic on PSRAM.
  // Retain the small metadata tree; decode translation values independently.
  JsonDocument filter;
  for (const auto* key : {"schema", "language", "commands", "app_data"}) filter[key] = true;
  const auto jsonError = deserializeJson(locale->document, json.data(), json.size(),
      DeserializationOption::Filter(filter), DeserializationOption::NestingLimit(10));
  JsonDocument scratch{&locale->allocator};
  std::string tableError;
  locale->text.reserve(localeBytes);
  locale->entries.reserve(4096);
  const bool tableValid = !jsonError && textadv::parseTranslations(json.data(), json.size(), scratch,
      [&](uint32_t address, const char* value, size_t size) {
        if (address >= storyBytes || size > 16384 || std::strlen(value) != size) return false;
        locale->entries.push_back({address, static_cast<uint32_t>(locale->text.size())});
        locale->text.insert(locale->text.end(), value, value + size);
        locale->text.push_back('\0');
        return true;
      }, tableError);
  if (!tableValid) {
    errorMessage = "Не удалось прочитать таблицу перевода"; screen = Screen::Error; return false;
  }
  std::sort(locale->entries.begin(), locale->entries.end(),
      [](const Locale::Entry& a, const Locale::Entry& b) { return a.address < b.address; });
  for (size_t i = 1; i < locale->entries.size(); ++i) {
    if (locale->entries[i - 1].address == locale->entries[i].address) {
      errorMessage = "Повторяющийся адрес перевода"; screen = Screen::Error; return false;
    }
  }
  // The independently validated table is represented by an empty object in the
  // metadata tree so the shared schema check continues to enforce its shape.
  locale->document["strings"].to<JsonObject>();
  const uint32_t jsonLoadedAt = millis();
  const auto& doc = locale->document;
  if (jsonError || !textadv::validLocaleRoot(doc, storyLanguage)) {
    LOG_ERR("TEXTADV", "Locale rejected: parse=%s remaining=%u object=%d language=%s",
            jsonError.c_str(), static_cast<unsigned>(reader.remaining()), doc.is<JsonObjectConst>(),
            doc["language"].as<const char*>() ? doc["language"].as<const char*>() : "?");
    errorMessage = "Не удалось прочитать перевод истории"; screen = Screen::Error; return false;
  }
  textadv_ui::zorkpackage::clear();
  if(doc["app_data"].is<JsonObjectConst>()){
    std::string packageError;
    if(!textadv_ui::zorkpackage::load(doc["app_data"],packageError)){
      errorMessage="Не удалось прочитать данные игры: "+packageError;screen=Screen::Error;return false;
    }
    if(!machine.matchesStory(textadv_ui::zork1atlas::StoryRelease,textadv_ui::zork1atlas::StorySerial,textadv_ui::zork1atlas::StoryChecksum)){
      textadv_ui::zorkpackage::clear();errorMessage="Данные приложения не соответствуют версии истории.";screen=Screen::Error;return false;
    }
  } else if(storyId(storyPath)=="zork1-ru"){
    errorMessage="Обновите Zork в магазине: этому пакету не хватает данных карты и команд.";screen=Screen::Error;return false;
  }
  commandLabels.clear();
  for (JsonPairConst pair : doc["commands"].as<JsonObjectConst>()) {
    const std::string token = pair.key().c_str();
    if (!pair.value().is<const char*>() || token.empty() || token.size() > 80) {
      errorMessage = "Некорректные команды в пакете"; screen = Screen::Error; return false;
    }
    std::string label = pair.value().as<const char*>();
    if (label.empty() || label.size() > 160 || commandLabels.size() >= 1024) {
      errorMessage = "Некорректные команды в пакете"; screen = Screen::Error; return false;
    }
    commandLabels.emplace(token, label);
  }
  if (storyLanguage == "ru" && storyId(storyPath) == "zork1-ru")
    textadv_ui::correctZorkCommandLabels(commandLabels);
  machine.setTranslationLookup([this](uint32_t address) {
    if (!art.entries.empty() && address) {
      const auto event = art.find(storyart::Event,address);
      if (event && !(exploration.seenEvents & (1u<<(event-1)))) {
        if (illustrations) pendingScene = event;
        exploration.seenEvents |= 1u<<(event-1);
      }
      if (illustrations && art.find(storyart::Ending,address)) exploration.finalEvent = address;
    }
    return locale->lookup(address);
  });
  loaded = true;
  LOG_INF("TEXTADV", "Package story=%ums json=%ums resources=%ums locale_bytes=%u sd_reads=%u translations=%u",
          storyLoadedAt - started, jsonLoadedAt - storyLoadedAt, millis() - jsonLoadedAt,
          static_cast<unsigned>(localeBytes), static_cast<unsigned>(reader.readCalls()),
          static_cast<unsigned>(locale->entries.size()));
  return true;
}

bool TextAdventureActivity::saveProgress(bool manual, int slot, const std::string& name, uint64_t timestamp) {
  if (!loaded || progressBlocked || savePath.empty() || machine.state() == textadv::ZMachine::State::Error) return false;
  textadv_save::trimTranscript(transcript, replyStart, MaxTranscriptBytes);
  const auto state = machine.snapshot();
  const auto mapBytes = exploration.encode();
  if (state.empty() || state.size() + transcript.size() + lastCommand.size() + mapBytes.size() > MaxSaveBytes - 32) {
    saveFailed = true;
    return false;
  }
  ExternalBytes bytes{'P','T','A','S',2};
  put(bytes, state.size()); put(bytes, transcript.size()); put(bytes, lastCommand.size()); put(bytes, mapBytes.size());
  bytes.insert(bytes.end(), state.begin(), state.end());
  bytes.insert(bytes.end(), transcript.begin(), transcript.end());
  bytes.insert(bytes.end(), lastCommand.begin(), lastCommand.end());
  bytes.insert(bytes.end(), mapBytes.begin(), mapBytes.end());
  put(bytes, checksum(bytes, bytes.size()));
  saveFailed = slot >= 1 ? !textadv_save::writeSlot(savePath, unsigned(slot), name, timestamp, bytes, MaxSaveBytes)
                         : !textadv_save::write(savePath, manual, bytes, MaxSaveBytes);
  return !saveFailed;
}

bool TextAdventureActivity::restoreProgress(bool manual, int slot) {
  const auto paths = textadv_save::candidates(savePath, manual);
  for (size_t candidate = 0; candidate < paths.size(); ++candidate) {
    if (slot >= 0 && candidate) break;
    const auto& path = paths[candidate];
    ExternalBytes bytes;
    const bool read = slot >= 0 ? textadv_save::readSlot(savePath, unsigned(slot), bytes, MaxSaveBytes)
                                : readFile(path, bytes, MaxSaveBytes);
    if (!read || bytes.size() < 21 ||
        bytes[0] != 'P' || bytes[1] != 'T' || bytes[2] != 'A' || bytes[3] != 'S' || (bytes[4] != 1 && bytes[4] != 2)) continue;
    const auto ns = get(bytes, 5), nt = get(bytes, 9), nc = get(bytes, 13);
    const size_t header = bytes[4] == 2 ? 21 : 17;
    if (bytes.size() < header + 4) continue;
    const auto nm = bytes[4] == 2 ? get(bytes, 17) : 0;
    if (ns > MaxSaveBytes || nt > MaxSaveBytes || nc > MaxCommandBytes ||
        uint64_t(ns) + nt + nc + nm + header + 4 != bytes.size() ||
        get(bytes, bytes.size() - 4) != checksum(bytes, bytes.size() - 4)) continue;
    textadv_ui::ExplorationMap restoredMap;
    if (nm && !restoredMap.decode(std::vector<uint8_t>(bytes.begin() + header + ns + nt + nc, bytes.end() - 4))) continue;
    const std::vector<uint8_t> state(bytes.begin() + header, bytes.begin() + header + ns);
    if (!machine.restore(state)) continue;
    scene = pendingScene = 0;
    exploration = std::move(restoredMap); pendingDirection = -1;
    observedRestartGeneration = machine.restartGeneration();
    if (machine.state() == textadv::ZMachine::State::Input)
      exploration.observe(machine.currentRoomId(), machine.statusLeft());
    textadv_ui::zork2travel::prune(exploration,textadv_ui::zork2travel::inspect(machine));
    transcript.assign(bytes.begin() + header + ns, bytes.begin() + header + ns + nt);
    lastCommand.assign(bytes.begin() + header + ns + nt, bytes.begin() + header + ns + nt + nc);
    statusLeft = machine.statusLeft(); statusRight = machine.statusRight();
    draft.clear(); showLinks = false; selected = 0; category = 0;
    busy = machine.state() == textadv::ZMachine::State::Running;
    processingSince = millis();
    page = 0;
    const auto lastReply = transcript.rfind("\n> ");
    replyStart = lastReply == std::string::npos ? 0 : lastReply;
    textadv_save::trimTranscript(transcript, replyStart, MaxTranscriptBytes);
    jumpToReply = true; progressBlocked = false; descriptionSettingPending = false;
    LOG_INF("TEXTADV", "Restored candidate=%u room=%u score=%d transcript=%u reply=%u",
            unsigned(candidate), unsigned(machine.currentRoomId()), machine.currentScore(),
            unsigned(transcript.size()), unsigned(replyStart));
    notice = "Продолжено с последнего сохранения";
    updateWords(true);
    return true;
  }
  return false;
}

void TextAdventureActivity::acceptOutput() {
  auto output = machine.takeOutput();
  transcript += output;
  textadv_save::trimTranscript(transcript, replyStart, MaxTranscriptBytes);
  statusLeft = machine.statusLeft(); statusRight = machine.statusRight();
}
void TextAdventureActivity::advance() {
  if (!busy) return;
  const auto state = machine.run(1500);
  acceptOutput();
  if (state == textadv::ZMachine::State::Running) {
    if (!processingShown && millis() - processingSince > 1200) { processingShown = true; requestUpdate(); }
    return;
  }
  busy = false;
  processingShown = false;
  if (state == textadv::ZMachine::State::Error) {
    errorMessage = "История остановлена: " + machine.error();
    screen = Screen::Error;
  } else {
    if (state == textadv::ZMachine::State::Input) {
      if (observedRestartGeneration != machine.restartGeneration()) {
        exploration = {}; pendingDirection = -1; words.clear();
        observedRestartGeneration = machine.restartGeneration();
      }
      const auto mapState=textadv_ui::zork2travel::inspect(machine);
      const int direction=textadv_ui::zork2travel::reliable(pendingMapState,mapState,pendingDirection)?pendingDirection:-1;
      if (illustrations && !art.entries.empty()) {
        const auto room = machine.currentRoomId();
        scene = pendingScene ? pendingScene : exploration.index(room)<0 ? art.find(storyart::Room,room) : 0;
        pendingScene = 0;
      }
      exploration.observe(machine.currentRoomId(), machine.statusLeft(), direction);
      if(!hasZorkAtlas()){
        const int at=exploration.index(exploration.current);
        if(at>=0)exploration.rooms[at].describedExits |= textadv_ui::describedMapExits(transcript.substr(std::min(replyStart,transcript.size())));
      }
      textadv_ui::zork2travel::prune(exploration,mapState);
      pendingDirection = -1;
    }
    if (rewardPending && textadv_ui::zorkscope::supported(machine) &&
        rewardGeneration == machine.restartGeneration()) {
      transcript += textadv_ui::zorkrewards::earned(scoreBeforeCommand,machine.currentScore());
    }
    rewardPending = false;
    updateWords();
    saveProgress();
  }
  if (descriptionSettingPending && !busy) {
    descriptionSettingPending = false;
    if (state == textadv::ZMachine::State::Input) openSettings();
  }
  requestUpdate();
}
void TextAdventureActivity::sendCommand(std::string command) {
  if (busy || command.empty() || command.size() > MaxCommandBytes) return;
  while (!command.empty() && command.back() == ' ') command.pop_back();
  if (command.empty()) return;
  if (command == draft && textadv_ui::zorkscope::supported(machine) &&
      textadv_ui::zorkcommands::awaitingObject(command)) {
    notice = "Выберите второй предмет";
    requestUpdate(); return;
  }
  std::string storyCommand;
  if (!textadv_ui::toStoryCommand(command, commandLabels, storyCommand)) {
    notice = "Нет такого слова в переводе. Выберите действие и предмет из списка.";
    screen = Screen::Reading;
    requestUpdate(); return;
  }
  if (storyId(storyPath)=="zork2-ru") storyCommand=textadv_ui::quotedSpeech(std::move(storyCommand));
  if (storyCommand.size()>MaxCommandBytes) { notice="Команда слишком длинная"; requestUpdate();return; }
  bool accepted = false;
  if (machine.state() == textadv::ZMachine::State::Character) {
    // Character prompts in classic adventures normally expect an ASCII key.
    accepted = machine.submitChar(static_cast<unsigned char>(storyCommand[0]));
  } else if (machine.state() == textadv::ZMachine::State::Input) {
    accepted = machine.submit(storyCommand);
  }
  if (!accepted) { notice = "История сейчас не ожидает команду"; requestUpdate(); return; }
  scoreBeforeCommand = machine.currentScore();
  rewardGeneration = machine.restartGeneration();
  rewardPending = textadv_ui::zorkscope::supported(machine) &&
                  storyCommand != "restore" && storyCommand != "restart";
  scene = pendingScene = 0;
  exploration.finalEvent = 0;
  pendingDirection = textadv_ui::ExplorationMap::direction(storyCommand);
  pendingMapState=textadv_ui::zork2travel::inspect(machine);
  replyStart = transcript.size();
  transcript += "\n> " + textadv_ui::displayCommand(command, commandLabels) + "\n";
  lastCommand = command; draft.clear(); notice.clear();showLinks=false;
  screen = Screen::Reading; page = 0; jumpToReply = true;
  busy = true; processingShown = false; processingSince = millis();
  requestUpdate();
}
void TextAdventureActivity::updateWords(bool rebuildFromHistory) {
  if(textadv_ui::zorkscope::supported(machine)){
    textadv_ui::zorkcommands::labels(commandLabels);
    words.clear();scopedLabels.clear();scopedObjectIds.clear();scopedCarried.clear();
    for(const auto& item:textadv_ui::zorkscope::currentScope(machine).words){
      auto label=item.label;
      if(label.empty()){
        const auto found=commandLabels.find(item.word);
        if(found==commandLabels.end())continue;
        label=found->second;
      }
      if(std::find(words.begin(),words.end(),item.word)!=words.end())continue;
      words.push_back(item.word);scopedObjectIds.push_back(item.id);scopedCarried.push_back(item.carried);scopedLabels[item.word]=label;
      if(!commandLabels.count(item.word))commandLabels[item.word]=label;
    }
    return;
  }

  const auto knows=[this](const std::string& token){return machine.knowsWord(token);};
  if(rebuildFromHistory){
    words=textadv_ui::rebuildObservedWords(transcript,commandLabels,knows);return;
  }
  const size_t recent=transcript.size()>5000?transcript.size()-5000:size_t(0);
  size_t start=std::max(std::min(replyStart,transcript.size()),recent);
  while(start<transcript.size() && (static_cast<unsigned char>(transcript[start])&0xc0)==0x80)++start;
  words=textadv_ui::observedWords(transcript.substr(start),commandLabels,words,knows);
}

int TextAdventureActivity::actionPageCount() const {
  int count=1;for(const auto& action:textadv_ui::zorkcommands::Actions)count=std::max(count,action.page+1);
  return count;
}
std::vector<TextAdventureActivity::Choice> TextAdventureActivity::choices() const {
  std::vector<Choice> result{{"Отправить", "#send"}, {"Клавиатура", "#keys"},
                             {"Стереть слово", "#delete"}, {"Очистить", "#clear"}};

  if (category == 0) {
    result.push_back({"Ещё действия "+std::to_string(actionPage+1)+"/"+std::to_string(actionPageCount()),"#actions"});
    const auto actions = machine.isPlanetfall() ? textadv_ui::planetfall::actionsForPage(textadv_ui::zorkcommands::Actions, actionPage) : textadv_ui::choiceorder::actionsForPage(textadv_ui::zorkcommands::Actions, actionPage,
        [](const auto& action) { return std::string_view(action.word); },
        [](const auto& action) { return action.page; });
    for (const auto& action : actions) result.push_back({action.label, action.word});
    if(storyId(storyPath)=="zork1-ru" && machine.currentRoomId()==205)result.push_back({"Эхо","echo"});
  } else if (category == 1) {
    if(showLinks){
      result.push_back({"К предметам","#links"});
      for(const auto& link:textadv_ui::zorkcommands::Links)result.push_back({link.label,link.word});
    } else {
      const bool attackTarget=draft=="attack";
      const bool attackWeapon=draft.rfind("attack ",0)==0 && draft.find(" with")!=std::string::npos;
      std::vector<size_t> order;
      for (size_t i=0;i<words.size();++i) order.push_back(i);
      if (machine.isPlanetfall()) {
        std::vector<int> ranks;
        ranks.reserve(words.size());
        for(size_t i : order) ranks.push_back(textadv_ui::planetfall::wordPriority(
            words[i], i < scopedCarried.size() && scopedCarried[i], draft));
        std::stable_sort(order.begin(), order.end(), [&ranks](size_t a,size_t b){return ranks[a]<ranks[b];});
      } else if (textadv_ui::zorkscope::supported(machine))
        std::stable_sort(order.begin(), order.end(), [this](size_t a, size_t b) {
          const auto rank = [this](size_t i) {
            return textadv_ui::choiceorder::wordPriority(i < scopedObjectIds.size() ? scopedObjectIds[i] : 0,
                                                        i < scopedCarried.size() && scopedCarried[i], textadv_ui::zorkpackage::data().priorityObject);
          };
          return rank(a) < rank(b);
        });
      for (const size_t i : order) {
        const auto& word=words[i];
        if(textadv_ui::zorkscope::supported(machine) && (attackTarget || attackWeapon)){
          const auto id=i<scopedObjectIds.size()?scopedObjectIds[i]:0;
          if(!id)continue;
          if(attackTarget && !machine.objectFlag(id,textadv_ui::zorkscope::actorFlag()))continue;
          if(attackWeapon && (!machine.objectFlag(id,textadv_ui::zorkscope::weaponFlag()) || (i>=scopedCarried.size() || !scopedCarried[i])))continue;
        }
        const auto found=scopedLabels.find(word);
        const auto fallback=commandLabels.find(word);
        result.push_back({found!=scopedLabels.end()?found->second:fallback!=commandLabels.end()?fallback->second:word,word});
      }
      if(draft=="take" || draft=="drop")result.push_back({"Всё","all"});
      // Grammar words are available without filling the normal object list.
      result.push_back({"Связки: в, с помощью…","#links"});
    }
  } else {
    const char* labels[] = {"Север", "Юг", "Запад", "Восток", "Северо-восток", "Северо-запад", "Юго-восток", "Юго-запад", "Вверх", "Вниз", "Внутрь", "Наружу"};
    const char* en[] = {"north", "south", "west", "east", "northeast", "northwest", "southeast", "southwest", "up", "down", "in", "out"};
    for (int i = 0; i < 12; ++i) result.push_back({labels[i], en[i]});
    result.push_back({"К берегу","land"});
  }
  if (category == 1) {
    // Reserve the full two-line selection footer, so moving the selection
    // never changes page boundaries. Keep the action-card font on every page.
    const auto& m = UITheme::getInstance().getMetrics();
    const int width = renderer.getScreenWidth() - 32;
    const auto command = std::string("> ") + textadv_ui::displayCommand(draft, commandLabels);
    const int commandRows = std::max(1, int(renderer.wrappedText(CommandFont, command.c_str(), width - 20, 3).size()));
    const int top = m.topPadding + m.headerHeight + 10 + 48 +
                    renderer.getLineHeight(CommandFont) * commandRows + 20 + 12;
    const int height = std::max(1, renderer.getScreenHeight() - m.buttonHintsHeight -
                               renderer.getLineHeight(UI_HINT_FONT_ID) * 3 - 24 - top);
    const auto measured = [&](const std::vector<Choice>& pageItems) {
      std::vector<std::vector<int>> lines;
      for (const auto& item : pageItems) {
        std::vector<int> row;
        for (const auto& line : textadv_ui::chips::wrapLabel(item.label, width - 14,
            [&](const std::string& text) { return renderer.getTextWidth(UI_10_FONT_ID, text.c_str()); }))
          row.push_back(renderer.getTextWidth(UI_10_FONT_ID, line.c_str()));
        lines.push_back(std::move(row));
      }
      return textadv_ui::chips::multilineLayout(width, height, lines, renderer.getLineHeight(UI_10_FONT_ID));
    };
    auto pages = textadv_ui::chips::paginate(result, 4, Choice{"Ещё слова 999/999", "#words"},
        [&](const std::vector<Choice>& pageItems) { return measured(pageItems).fits; });
    wordPageCount = int(pages.size());
    const int index = wordPage % wordPageCount;
    result = std::move(pages[index]);
    if (wordPageCount > 1)
      result.insert(result.begin() + 4, {"Ещё слова " + std::to_string(index + 1) + "/" + std::to_string(wordPageCount), "#words"});
  }
  return result;
}
std::vector<std::string> TextAdventureActivity::menuItems() const {
  if (screen == Screen::SaveSlots || screen == Screen::RestoreSlots) {
    std::vector<std::string> rows;
    if (savingSlots) rows.push_back("Новое сохранение >>");
    for (const auto& slot : saveSlots) rows.push_back(slot.name + " >>");
    if (rows.empty()) rows.push_back("Нет ручных сохранений");
    return rows;
  }
  if (screen == Screen::SaveName) return {"Сохранить с датой и временем", "Ввести своё название >>"};
  if (screen == Screen::SlotConfirm) return {"Отмена", deletingSlot ? "Удалить сохранение" : "Перезаписать сохранение"};
  if (screen == Screen::SlotActions) {
    if (!activeSaveSlot) return {"Восстановить", "Удалить >>"};
    return {savingSlots ? "Перезаписать >>" : "Восстановить", "Переименовать >>", "Удалить >>"};
  }
  if (screen == Screen::Settings) {
    const auto mode = machine.descriptionMode();
    std::vector<std::string> rows{std::string(mode == textadv::ZMachine::DescriptionMode::Brief ? "> " : "") + "Краткие описания",
            std::string(mode == textadv::ZMachine::DescriptionMode::Verbose ? "> " : "") + "Полные описания"};
    if (!art.entries.empty()) rows.push_back(illustrations ? "Иллюстрации — вкл." : "Иллюстрации — выкл.");
    return rows;
  }
  if (screen == Screen::Restart) return {"Начать заново", "Отмена"};
  if (progressBlocked) return {"Восстановить прогресс", "Начать заново", "Вернуться в каталог"};
  return {"Продолжить", "Команды", "Карта", "Ввести команду", "Осмотреться", "Инвентарь", "Повторить команду",
          "Сохранить прогресс", "Восстановить прогресс", "Настройки игры", "Как играть", "Начать заново", "Очки и звание", "Вернуться в каталог"};
}
void TextAdventureActivity::activateCommand() {
  notice.clear();
  const auto items = choices();
  if (selected < 0 || selected >= int(items.size())) return;
  const auto word = items[selected].word;
  if(word=="#words"){wordPage=(wordPage+1)%wordPageCount;selected=4;requestUpdate();return;}
  if(word=="#actions"){actionPage=(actionPage+1)%actionPageCount();selected=4;requestUpdate();return;}
  if(word=="#links"){wordPage=0;showLinks=!showLinks;selected=4;requestUpdate();return;}
  if(category==0 && word.size() && word[0]!='#'){
    if (!word.empty() && word.back()==',') {
      draft=word;category=0;selected=4;notice="Выберите действие для персонажа";requestUpdate();return;
    }
    const auto comma=draft.find(',');
    const auto actor=comma==std::string::npos?std::string():draft.substr(0,comma+1)+" ";
    draft=actor+word;showLinks=false;wordPage=0;
    if(actor.empty() && (word=="look" || word=="inventory" || word=="wait" || word=="yes" || word=="no" || word=="diagnose" || word=="score" || word=="pray" || word=="echo")){
      sendCommand(draft);return;
    }
    category=word=="go"?2:1;selected=4;requestUpdate();return;
  }
  const bool choosingAttackTarget=category==1 && !showLinks && draft=="attack";
  const bool choosingLink=showLinks;
  if (word == "#send") { sendCommand(draft); return; }
  if (word == "#keys") { openKeyboard(); return; }
  if (word == "#delete") {
    textadv_ui::eraseLastCommandWord(draft, commandLabels);
  } else if (word == "#clear") draft.clear();
  else if (category == 2 && draft.empty()) { sendCommand(word); return; }
  else if (draft.size() + word.size() + 1 <= MaxCommandBytes) {
    textadv_ui::zorkcommands::appendObject(draft,word);
    if(choosingAttackTarget || textadv_ui::zorkcommands::awaitingObject(draft))selected=4;
    if(choosingLink){showLinks=false;wordPage=0;selected=4;}
    if (category == 0 && (word == "look" || word == "inventory" || word == "wait" || word == "осмотреться" || word == "инвентарь" || word == "ждать")) {
      sendCommand(draft); return;
    }
    if (category == 0) { category = 1; selected = 4; }
  }
  requestUpdate();
}
void TextAdventureActivity::openSettings() {
  screen = Screen::Settings;
  selected = machine.descriptionMode() == textadv::ZMachine::DescriptionMode::Verbose ? 1 : 0;
  notice = "Кратко: полное описание только при первом посещении. Полностью: при каждом входе.";
  requestUpdate();
}
void TextAdventureActivity::setDescriptionMode(bool full) {
  if (busy || machine.state() != textadv::ZMachine::State::Input) {
    notice = "Дождитесь окончания ответа игры"; requestUpdate(); return;
  }
  const auto desired = full ? textadv::ZMachine::DescriptionMode::Verbose : textadv::ZMachine::DescriptionMode::Brief;
  if (machine.descriptionMode() == desired) { openSettings(); return; }
  if (machine.descriptionMode() == textadv::ZMachine::DescriptionMode::Unsupported) {
    notice = "Эта история не поддерживает настройку описаний"; requestUpdate(); return;
  }
  // Use the story's own meta-command. It changes neither location nor turns,
  // and its flags are included in automatic and named VM snapshots.
  scene = pendingScene = 0;
  if (!machine.submit(full ? "verbose" : "brief")) {
    notice = "Не удалось изменить режим описаний"; requestUpdate(); return;
  }
  rewardPending = false; pendingDirection = -1;
  replyStart = transcript.size();
  transcript += full ? "\n> Полные описания\n" : "\n> Краткие описания\n";
  descriptionSettingPending = true; busy = true;
  processingShown = false; processingSince = millis();
  screen = Screen::Reading; page = 0; jumpToReply = true;
  requestUpdate();
}
void TextAdventureActivity::activateMenu() {
  if (screen == Screen::Settings) {
    if (selected == 2 && !art.entries.empty()) {
      if (Storage.writeFile((savePath + ".illustrations").c_str(), illustrations ? "0" : "1")) {
        illustrations = !illustrations;
        if (scene != 0) jumpToReply = true;
        scene = pendingScene = 0;
        notice = illustrations ? "Заставка и рисунки при первом посещении включены." : "Заставка и рисунки отключены.";
      } else notice = "Не удалось сохранить настройку на SD-карте";
      requestUpdate();
    } else setDescriptionMode(selected == 1);
    return;
  }
  if (screen == Screen::SaveSlots || screen == Screen::RestoreSlots || screen == Screen::SlotActions ||
      screen == Screen::SaveName || screen == Screen::SlotConfirm) { activateSaveSlot(); return; }
  if (screen == Screen::Restart) {
    if (selected == 0) {
      // Keep the old autosave until a new initial prompt has been reached.
      exploration = {}; pendingDirection = -1;
      scene = pendingScene = 0;
      loaded = false; descriptionSettingPending = false; transcript.clear(); lastCommand.clear(); draft.clear(); words.clear();
      if (loadStory()) { progressBlocked = false; busy = true; processingSince = millis(); screen = Screen::Reading; jumpToReply = true; replyStart = 0; }
    } else screen = Screen::Menu;
    selected = 0; requestUpdate(); return;
  }
  if (progressBlocked) {
    if (selected == 0) { openSaveSlots(false); return; }
    if (selected == 1) { screen = Screen::Restart; selected = 1; requestUpdate(); return; }
    finish(); return;
  }
  switch (selected) {
    case 0: screen = Screen::Reading; break;
    case 1: screen = Screen::Commands; selected = 0; notice.clear(); break;
    case 2: openMap(Screen::Menu); return;
    case 3: openKeyboard(); return;
    case 4: sendCommand("look"); return;
    case 5: sendCommand("inventory"); return;
    case 6: sendCommand(lastCommand); return;
    case 7: openSaveSlots(true); return;
    case 8: openSaveSlots(false); return;
    case 9: openSettings(); return;
    case 10: screen = Screen::Help; helpPage = 0; break;
    case 11: screen = Screen::Restart; selected = 1; break;
    case 12: sendCommand("score"); return;
    case 13: if (saveProgress() || !loaded) { finish(); return; } notice = "Не удалось сохранить. Назад — вернуться в игру."; break;
  }
  requestUpdate();
}
std::string& TextAdventureActivity::keyboardText() { return namingSlot ? saveName : draft; }
std::string TextAdventureActivity::defaultSaveName() const {
  const time_t now = time(nullptr); tm date{}; char stamp[40]{};
  if (now > 1577836800 && localtime_r(&now, &date)) strftime(stamp, sizeof(stamp), "%d.%m.%Y %H:%M:%S", &date);
  std::string name = stamp[0] ? stamp : "Сохранение " + std::to_string(activeSaveSlot);
  if (!statusLeft.empty()) name += " — " + statusLeft;
  while (name.size() > textadv_save::MaxNameBytes) eraseLastCharacter(name);
  return name;
}
void TextAdventureActivity::openSaveSlots(bool saving) {
  if (busy && saving) { screen = Screen::Reading; notice = "Дождитесь окончания ответа игры"; requestUpdate(); return; }
  savingSlots = saving; saveSlots.clear();
  for (const auto& slot : textadv_save::slots(savePath, MaxSaveBytes))
    saveSlots.push_back({slot.id, slot.name, slot.timestamp, slot.legacy});
  screen = saving ? Screen::SaveSlots : Screen::RestoreSlots;
  selected = 0; notice.clear(); requestUpdate();
}
void TextAdventureActivity::finishSlotName() {
  while (!saveName.empty() && saveName.back() == ' ') saveName.pop_back();
  const auto first = saveName.find_first_not_of(' ');
  if (first == std::string::npos) { notice = "Введите название сохранения"; requestUpdate(); return; }
  saveName.erase(0, first);
  bool saved = false;
  if (renamingSlot) {
    ExternalBytes bytes; textadv_save::Slot slot;
    saved = textadv_save::readSlot(savePath, activeSaveSlot, bytes, MaxSaveBytes, &slot) &&
            textadv_save::writeSlot(savePath, activeSaveSlot, saveName, slot.timestamp, bytes, MaxSaveBytes);
  } else {
    const auto now = time(nullptr);
    saved = saveProgress(false, int(activeSaveSlot), saveName, now > 0 ? uint64_t(now) : 0);
  }
  if (!saved) { notice = "Не удалось записать сохранение на SD"; requestUpdate(); return; }
  const bool renamed = renamingSlot; namingSlot = renamingSlot = false;
  openSaveSlots(savingSlots); notice = renamed ? "Название изменено" : "Прогресс сохранён";
}
void TextAdventureActivity::activateSaveSlot() {
  if (screen == Screen::SaveSlots || screen == Screen::RestoreSlots) {
    if (savingSlots && selected == 0) {
      activeSaveSlot = 1;
      while (activeSaveSlot <= textadv_save::MaxSlots && std::any_of(saveSlots.begin(), saveSlots.end(),
             [this](const auto& slot){ return slot.id == activeSaveSlot; })) ++activeSaveSlot;
      if (activeSaveSlot > textadv_save::MaxSlots) { notice = "Все 20 мест заняты. Выберите сохранение для замены."; requestUpdate(); return; }
      saveName = defaultSaveName(); renamingSlot = false; screen = Screen::SaveName; selected = 0;
      notice = saveName; requestUpdate(); return;
    }
    const int index = selected - (savingSlots ? 1 : 0);
    if (index < 0 || index >= int(saveSlots.size())) return;
    activeSaveSlot = saveSlots[index].id; saveName = saveSlots[index].name;
    screen = Screen::SlotActions; selected = 0; notice = saveName; requestUpdate(); return;
  }
  if (screen == Screen::SaveName) {
    if (selected == 0) { finishSlotName(); return; }
    saveName.clear(); namingSlot = true; renamingSlot = false; keyboardReturn = Screen::SaveName;
    keyboardRussian = true; keyboardRow = keyboardColumn = 0; screen = Screen::Keyboard;
    notice.clear(); requestUpdate(); return;
  }
  if (screen == Screen::SlotActions) {
    if (selected == 0) {
      if (savingSlots && activeSaveSlot) {
        deletingSlot = false; screen = Screen::SlotConfirm; selected = 0; notice = saveName;
      } else if (restoreProgress(false, int(activeSaveSlot))) {
        notice = saveProgress() ? "Прогресс восстановлен" : "Прогресс восстановлен; автосохранение не записано";
        screen = Screen::Reading;
      } else notice = "Не удалось прочитать сохранение";
    } else if (selected == 1 && activeSaveSlot) {
      namingSlot = renamingSlot = true; keyboardReturn = Screen::SlotActions;
      keyboardRussian = true; keyboardRow = keyboardColumn = 0; screen = Screen::Keyboard; notice.clear();
    } else { deletingSlot = true; screen = Screen::SlotConfirm; selected = 0; notice = saveName; }
    requestUpdate(); return;
  }
  if (screen == Screen::SlotConfirm) {
    if (selected == 0) { screen = Screen::SlotActions; selected = 0; requestUpdate(); return; }
    if (deletingSlot) {
      if (textadv_save::removeSlot(savePath, activeSaveSlot)) { openSaveSlots(savingSlots); notice = "Сохранение удалено"; }
      else { notice = "Не удалось удалить сохранение на SD"; requestUpdate(); }
    } else { renamingSlot = false; finishSlotName(); }
  }
}
void TextAdventureActivity::openKeyboard() {
  namingSlot = false; keyboardReturn = Screen::Commands;
  screen = Screen::Keyboard; keyboardRow = keyboardColumn = 0; requestUpdate();
}
std::vector<std::string> TextAdventureActivity::keyboardKeys() const {
  std::vector<std::string> keys;
  const std::string letters = keyboardRussian ? "абвгдеёжзийклмнопрстуфхцчшщъыьэюя" : "abcdefghijklmnopqrstuvwxyz";
  for (size_t i = 0; i < letters.size();) {
    const size_t length = static_cast<unsigned char>(letters[i]) < 128 ? 1 : 2;
    keys.push_back(letters.substr(i, length)); i += length;
  }
  for (char c : std::string("0123456789.,!?-")) keys.emplace_back(1, c);
  while (keys.size() % 10) keys.emplace_back("");
  return keys;
}
void TextAdventureActivity::keyboardInput() {
  auto& text = keyboardText();
  const auto limit = namingSlot ? textadv_save::MaxNameBytes : MaxCommandBytes;
  const auto keys = keyboardKeys();
  const int rows = int(keys.size()) / 10;
  if (mappedInput.wasPressed(MappedInputManager::Button::Left)) keyboardColumn = (keyboardColumn + 9) % 10;
  else if (mappedInput.wasPressed(MappedInputManager::Button::Right)) keyboardColumn = (keyboardColumn + 1) % 10;
  else if (mappedInput.wasPressed(MappedInputManager::Button::Up)) keyboardRow = (keyboardRow + rows) % (rows + 1);
  else if (mappedInput.wasPressed(MappedInputManager::Button::Down)) keyboardRow = (keyboardRow + 1) % (rows + 1);
  else if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    screen = keyboardReturn;
    if (namingSlot && !renamingSlot) saveName = defaultSaveName();
    if (namingSlot && renamingSlot) {
      const auto original = std::find_if(saveSlots.begin(), saveSlots.end(),
          [this](const auto& slot){ return slot.id == activeSaveSlot; });
      if (original != saveSlots.end()) saveName = original->name;
    }
    renamingSlot = false;
    namingSlot = false; selected = 0;
    notice = screen == Screen::SaveName || screen == Screen::SlotActions ? saveName : "";
  }
  else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (keyboardRow < rows) {
      const auto& key = keys[keyboardRow * 10 + keyboardColumn];
      if (text.size() + key.size() <= limit) text += key;
    } else switch (keyboardColumn / 2) {
      case 0: if (text.size() < limit) text += ' '; break;
      case 1: eraseLastCharacter(text); break;
      case 2: keyboardRussian = !keyboardRussian; keyboardRow = keyboardColumn = 0; break;
      case 3: if (namingSlot) finishSlotName(); else sendCommand(text); return;
      case 4: text.clear(); break;
    }
  } else return;
  requestUpdate();
}

bool TextAdventureActivity::onLongBack() {
  RenderLock lock(*this);
  if (screen != Screen::Commands || category == 3) return false;
  // Reserve this hold before main's configured global Back action.
  // Also handles a complete hold/release received while a redraw was busy.
  if (!commandBack.longHandled()) {
    textadv_ui::eraseLastCommandWord(draft, commandLabels);
    commandBack.consumeLong(); notice.clear(); requestUpdate();
  }
  return true;
}

void TextAdventureActivity::loop() {
  RenderLock lock(*this);
  if (showCover) {
    using B = MappedInputManager::Button;
    for (auto key : {B::Back,B::Confirm,B::Left,B::Right,B::Up,B::Down,B::PageBack,B::PageForward}) {
      if (mappedInput.wasReleased(key)) {
        if (art.entries[fullscreen-1].kind==storyart::Ending) {
          fullscreen = art.find(storyart::Ending, exploration.finalEvent, fullscreen);
          if (!fullscreen) exploration.finalEvent = 0;
        } else fullscreen = 0;
        showCover = fullscreen != 0;
        cleanCover = true;
        requestUpdate();
        break;
      }
    }
    if (busy) advance();
    if (screen == Screen::Error) showCover = false;
    return;
  }
  const auto confirm = commandConfirm.update(screen == Screen::Commands || screen == Screen::Map,
      mappedInput.wasPressed(MappedInputManager::Button::Confirm),
      mappedInput.isPressed(MappedInputManager::Button::Confirm),
      mappedInput.wasReleased(MappedInputManager::Button::Confirm), millis());
  const auto back = commandBack.update(screen == Screen::Commands && category != 3,
      mappedInput.wasPressed(MappedInputManager::Button::Back),
      mappedInput.isPressed(MappedInputManager::Button::Back),
      mappedInput.wasReleased(MappedInputManager::Button::Back), millis());
  if (confirm == textadv_ui::CommandButtonPress::Action::IgnoreRelease ||
      back == textadv_ui::CommandButtonPress::Action::IgnoreRelease) return;
  if (screen == Screen::Error) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Back) || mappedInput.wasReleased(MappedInputManager::Button::Confirm)) finish();
    return;
  }
  if (screen == Screen::Keyboard) { keyboardInput(); return; }
  if (screen == Screen::Reading) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) { screen = Screen::Menu; selected = 0; requestUpdate(); return; }
    if (busy) { advance(); return; }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) { screen = Screen::Commands; selected = 0; notice.clear(); requestUpdate(); return; }
    navigator.onNext([this] {
      if (page+1==pageCount && illustrations && exploration.finalEvent) {
        fullscreen = art.find(storyart::Ending,exploration.finalEvent);
        showCover = fullscreen != 0;
        cleanCover = true;
      }
      page = std::min(page + 1, pageCount - 1); jumpToReply = false; requestUpdate(); });
    navigator.onPrevious([this] { page = std::max(0, page - 1); jumpToReply = false; requestUpdate(); });
    return;
  }
  if (screen == Screen::Map || (screen == Screen::Commands && category == 3)) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      screen = mapReturn; if (screen == Screen::Commands) category = 2;
      requestUpdate(); return;
    }
    if (confirm == textadv_ui::CommandButtonPress::Action::Long) {
      mapSelected=std::max(0,exploration.index(exploration.current));requestUpdate();return;
    }
    if (confirm == textadv_ui::CommandButtonPress::Action::Short) {
      mapZoomed=!mapZoomed;
      requestUpdate();return;
    }
    if (screen == Screen::Commands && mappedInput.wasPressed(MappedInputManager::Button::Left)) {
      category = 2; selected = 0; requestUpdate(); return;
    }
    if (screen == Screen::Commands && mappedInput.wasPressed(MappedInputManager::Button::Right)) {
      category = 0; selected = 0; requestUpdate(); return;
    }
    if (!exploration.rooms.empty()) {
      if(screen==Screen::Map && mappedInput.wasPressed(MappedInputManager::Button::Left)){changeMapArea(-1);return;}
      if(screen==Screen::Map && mappedInput.wasPressed(MappedInputManager::Button::Right)){changeMapArea(1);return;}
      navigator.onPressAndContinuous({MappedInputManager::Button::Down},[this]{moveMapSelection(1);});
      navigator.onPressAndContinuous({MappedInputManager::Button::Up},[this]{moveMapSelection(-1);});
    }
    return;
  }
  if (screen == Screen::Help) {
    navigator.onNext([this] { ++helpPage; requestUpdate(); });
    navigator.onPrevious([this] { helpPage = std::max(0, helpPage - 1); requestUpdate(); });
    if (mappedInput.wasReleased(MappedInputManager::Button::Back) || mappedInput.wasReleased(MappedInputManager::Button::Confirm)) { screen = Screen::Menu; selected = 0; requestUpdate(); }
    return;
  }
  if (screen == Screen::Commands) {
    if (back == textadv_ui::CommandButtonPress::Action::Long) {
      textadv_ui::eraseLastCommandWord(draft, commandLabels);
      notice.clear(); requestUpdate(); return;
    }
    if (back == textadv_ui::CommandButtonPress::Action::Short) {
      if(category==1 && showLinks){showLinks=false;selected=4;}
      else screen = Screen::Reading;
      requestUpdate(); return;
    }
    if (confirm == textadv_ui::CommandButtonPress::Action::Long) {
      if (draft.empty()) { notice = "Сначала составьте команду"; requestUpdate(); }
      else sendCommand(draft);
      return;
    }
    if (mappedInput.wasPressed(MappedInputManager::Button::Left)) { category = (category + 3) % 4; selected = 0; notice.clear(); requestUpdate(); }
    else if (mappedInput.wasPressed(MappedInputManager::Button::Right)) { category = (category + 1) % 4; selected = 0; notice.clear(); requestUpdate(); }
    if (category == 3) { mapReturn = Screen::Reading; mapSelected = std::max(0, exploration.index(exploration.current)); return; }
    navigator.onPressAndContinuous({MappedInputManager::Button::Down}, [this] { selected = ButtonNavigator::nextIndex(selected, choices().size()); notice.clear(); requestUpdate(); });
    navigator.onPressAndContinuous({MappedInputManager::Button::Up}, [this] { selected = ButtonNavigator::previousIndex(selected, choices().size()); notice.clear(); requestUpdate(); });
    if (confirm == textadv_ui::CommandButtonPress::Action::Short) activateCommand();
    return;
  }
  const auto count = int(menuItems().size());
  navigator.onNext([this, count] { selected = ButtonNavigator::nextIndex(selected, count); requestUpdate(); });
  navigator.onPrevious([this, count] { selected = ButtonNavigator::previousIndex(selected, count); requestUpdate(); });
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if (screen == Screen::Settings) screen = Screen::Menu;
    else if (screen == Screen::SaveSlots || screen == Screen::RestoreSlots) screen = Screen::Menu;
    else if (screen == Screen::SlotActions || screen == Screen::SaveName) screen = savingSlots ? Screen::SaveSlots : Screen::RestoreSlots;
    else if (screen == Screen::SlotConfirm) screen = Screen::SlotActions;
    else if (progressBlocked) { finish(); return; }
    else screen = Screen::Reading;
    selected = 0; notice = screen == Screen::SlotActions ? saveName : ""; requestUpdate();
  } else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) activateMenu();
}

void TextAdventureActivity::hints(const char* a, const char* b, const char* c, const char* d) {
  const auto labels = mappedInput.mapLabels(a, b, c, d);
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4, true);
}
bool TextAdventureActivity::drawArt(uint8_t id,int top) {
  if (!id || id>art.entries.size()) return false;
  const auto& pic = art.entries[id-1];
  HalFile file;
  if (!Storage.openFileForRead("ART",storyPath.c_str(),file) || !file.seek(pic.offset)) return false;
  const auto n = pic.bytes();
  auto* bits = static_cast<uint8_t*>(heap_caps_malloc(n,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!bits) return false;
  const bool ok = file.read(bits,n)==int(n) && storyart::crc32(bits,n)==pic.crc;
  if (ok) {
    const int width=pic.width(), left=(renderer.getScreenWidth()-width)/2;
    for (unsigned i=0;i<n;++i) {
      if (bits[i]==255) continue;
      const int x=int(i*8)%width, y=int(i*8)/width;
      for (int b=0;b<8;++b) if (!(bits[i] & (128>>b))) renderer.drawPixel(left+x+b,top+y,true);
    }
  }
  heap_caps_free(bits);
  return ok;
}
void TextAdventureActivity::drawReading() {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth(), height = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, storyTitle.c_str());
  int y = metrics.topPadding + metrics.headerHeight + 8;
  const int statusHeight = renderer.getLineHeight(STATUS_LARGE_FONT_ID);
  const auto left = renderer.truncatedText(STATUS_LARGE_FONT_ID, statusLeft.c_str(), width / 2 - 24);
  auto localizedRight = statusRight;
  const auto replace = [&](const char* from, const char* to) {
    const auto at = localizedRight.find(from);
    if (at != std::string::npos) localizedRight.replace(at, std::char_traits<char>::length(from), to);
  };
  replace("Score:", "Счёт:"); replace("Moves:", "Ходы:");
  const auto right = renderer.truncatedText(STATUS_LARGE_FONT_ID, localizedRight.c_str(), width / 2 - 24);
  renderer.drawText(STATUS_LARGE_FONT_ID, 18, y, left.c_str());
  renderer.drawText(STATUS_LARGE_FONT_ID, width - 18 - renderer.getTextWidth(STATUS_LARGE_FONT_ID, right.c_str()), y, right.c_str());
  y += statusHeight + 7;
  renderer.drawLine(16, y, width - 16, y, 2, true); y += 12;
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID) + 3;
  const int footerHeight = renderer.getLineHeight(UI_HINT_FONT_ID) * 2 + 14;
  const int count = std::max(1, (height - metrics.buttonHintsHeight - footerHeight - y - 8) / lineHeight);
  auto layout = textadv_ui::wrapReplyTranscript(transcript, replyStart,
      [&](const std::string& paragraph) {
        return renderer.wrappedText(UI_10_FONT_ID, paragraph.c_str(), width - 40, 600);
      });
  // Reserve whole lines at the reply anchor. Never insert markers in saved text.
  const int artLines = (252 + 8 + lineHeight - 1) / lineHeight;
  if (scene != 0 && artLines < count)
    layout.lines.insert(layout.lines.begin() + layout.replyLine, artLines, std::string{});
  const auto& lines = layout.lines;
  const textadv_ui::ReplyPagination pagination(lines.size(), count, layout.replyLine);
  pageCount = static_cast<int>(pagination.pageCount());
  if (jumpToReply) {
    // Keep the anchor pending through intermediate processing renders: output
    // can still trim the old transcript and move replyStart before completion.
    page = static_cast<int>(pagination.pageForLine(layout.replyLine));
    if (!busy) jumpToReply = false;
  }
  page = std::clamp(page, 0, pageCount - 1);
  if (scene != 0 && artLines < count && pagination.firstLine(page) == layout.replyLine) {
    if (!drawArt(scene,y)) renderer.drawCenteredText(UI_HINT_FONT_ID,y+100,"Рисунок недоступен");
  }
  for (size_t i = pagination.firstLine(page); i < pagination.endLine(page); ++i) {
    renderer.drawText(UI_10_FONT_ID, 20, y, lines[i].c_str()); y += lineHeight;
  }
  const int foot = height - metrics.buttonHintsHeight - footerHeight;
  renderer.drawLine(16, foot, width - 16, foot, 1, true);
  std::string message = busy ? "Вычисление ответа..." : machine.state() == textadv::ZMachine::State::Finished ? "История завершена. Меню — начать заново." :
                        machine.state() == textadv::ZMachine::State::Character ? "История ждёт одну клавишу" : notice;
  if (illustrations && exploration.finalEvent && page+1==pageCount)
    message = "Далее — финальные иллюстрации";
  if (saveFailed) message = "Не удалось сохранить прогресс на SD-карте";
  if (message.empty()) message = storyLanguage == "ru" ? "История на русском" : "История на английском; команды составляются в меню";
  renderer.drawText(UI_HINT_FONT_ID, 18, foot + 5, renderer.truncatedText(UI_HINT_FONT_ID, message.c_str(), width - 36).c_str());
  char pages[32]; snprintf(pages, sizeof(pages), "%d / %d", page + 1, pageCount);
  renderer.drawCenteredText(UI_HINT_FONT_ID, foot + 7 + renderer.getLineHeight(UI_HINT_FONT_ID), pages);
  hints("Меню", busy ? "" : "Команда", "Пред.", "Далее");
}
void TextAdventureActivity::drawCommands() {
  const auto& m = UITheme::getInstance().getMetrics();
  const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, m.topPadding, w, m.headerHeight}, "Составить команду");
  int top = m.topPadding + m.headerHeight + 10;
  const char* tabs[] = {"Действия", "Слова", "Направления", "Карта"};
  constexpr int tabGap = 6;
  int tabWidths[4], total = 0;
  for (int i = 0; i < 4; ++i) { tabWidths[i] = renderer.getTextWidth(UI_HINT_FONT_ID, tabs[i]) + 16; total += tabWidths[i]; }
  const int extra = std::max(0, (w - 32 - tabGap * 3 - total) / 4);
  int tabX = 16;
  for (int i = 0; i < 4; ++i) {
    const int x = tabX, tabWidth = tabWidths[i] + extra;
    tabX += tabWidth + tabGap;
    const bool active = category == i;
    if (active) renderer.fillRect(x, top, tabWidth, 36, true);
    else renderer.drawRect(x, top, tabWidth, 36, 2, true);
    const auto text = renderer.truncatedText(UI_HINT_FONT_ID, tabs[i], tabWidth - 12);
    const int textWidth = renderer.getTextWidth(UI_HINT_FONT_ID, text.c_str());
    renderer.drawText(UI_HINT_FONT_ID, x + (tabWidth - textWidth) / 2,
                      top + (36 - renderer.getLineHeight(UI_HINT_FONT_ID)) / 2, text.c_str(), !active);
  }
  top += 48;
  if (category == 3) { drawMap(true); return; }
  const auto command = std::string("> ") + textadv_ui::displayCommand(draft, commandLabels);
  const auto commandLines = renderer.wrappedText(CommandFont, command.c_str(), w - 52, 3);
  const int boxHeight = renderer.getLineHeight(CommandFont) * std::max(1, int(commandLines.size())) + 20;
  renderer.drawRect(16, top, w - 32, boxHeight, 2, true);
  int y = top + 8;
  for (const auto& line : commandLines) {
    renderer.drawText(CommandFont, 26, y, line.c_str()); y += renderer.getLineHeight(CommandFont);
  }
  top += boxHeight + 12;
  const auto items = choices();
  selected = std::clamp(selected, 0, int(items.size()) - 1);
  const int hintHeight = renderer.getLineHeight(UI_HINT_FONT_ID);
  const int sendHintY = h - m.buttonHintsHeight - hintHeight - 6;
  const auto selectedLabel = notice.empty() ? "Выбрано: " + items[selected].label : notice;
  const auto selectedLines = renderer.wrappedText(UI_HINT_FONT_ID, selectedLabel.c_str(), w - 32, 2);
  const int selectedTop = sendHintY - hintHeight * std::max(1, int(selectedLines.size())) - 8;
  const int areaWidth = w - 32, areaHeight = std::max(1, selectedTop - 10 - top);
  int chipFont = UI_10_FONT_ID, paddingX = 7, paddingY = 3;
  textadv_ui::chips::Layout cards;
  std::vector<int> widths;
  const auto measure = [&](int font) {
    widths.clear();
    for (const auto& item : items) widths.push_back(renderer.getTextWidth(font, item.label.c_str()));
  };
  std::vector<textadv_ui::chips::FontMetrics> fonts;
  const std::vector<int> candidates = category == 1
      ? std::vector<int>{UI_10_FONT_ID}
      : std::vector<int>{UI_10_FONT_ID, STATUS_LARGE_FONT_ID, UI_HINT_FONT_ID};
  for (const int font : candidates) {
    measure(font); fonts.push_back({font, renderer.getLineHeight(font), widths});
  }
  auto fit = textadv_ui::chips::fitLargest(areaWidth, areaHeight, fonts);
  if (category == 1) {
    std::vector<textadv_ui::chips::MultilineFontMetrics> wrappedFonts;
    for (const int font : candidates) {
      textadv_ui::chips::MultilineFontMetrics option;
      option.id = font; option.lineHeight = renderer.getLineHeight(font);
      for (const auto& item : items) {
        std::vector<int> measured;
        for (const auto& line : textadv_ui::chips::wrapLabel(item.label, areaWidth - 14, [&](const std::string& line){ return renderer.getTextWidth(font, line.c_str()); }))
          measured.push_back(renderer.getTextWidth(font, line.c_str()));
        option.lineWidths.push_back(std::move(measured));
      }
      wrappedFonts.push_back(std::move(option));
    }
    fit = textadv_ui::chips::fitLargestMultiline(areaWidth, areaHeight, wrappedFonts);
  }
  if (fit.found) {
    chipFont = fit.font; paddingX = fit.paddingX; paddingY = fit.paddingY; cards = fit.cards;
  }
  if (!fit.found) {
    // Retain every choice on this page even for the largest possible word set.
    // Long dense labels are expanded in the dedicated selection line below.
    chipFont = UI_HINT_FONT_ID; paddingX = 3; paddingY = 1;
    measure(chipFont);
    const int maxRows = std::max(1, (areaHeight + 2) / (renderer.getLineHeight(chipFont) + 4));
    const int columns = std::max(1, (int(items.size()) + maxRows - 1) / maxRows);
    const int cap = std::max(1, (areaWidth - (columns - 1) * 2) / columns);
    cards = textadv_ui::chips::layout(areaWidth, areaHeight, widths,
                                      renderer.getLineHeight(chipFont), paddingX, paddingY, 2, cap);
  }
  for (size_t i = 0; i < cards.boxes.size(); ++i) {
    const auto& card = cards.boxes[i];
    const int x = 16 + card.x, y = top + card.y;
    const bool active = int(i) == selected;
    if (active) renderer.fillRect(x, y, card.width, card.height, true);
    else renderer.drawRect(x, y, card.width, card.height, 1, true);
    if (category == 1 && fit.found) {
      int lineY = y + paddingY;
      // Use the same wrapping width as measurement; the card itself can be
      // narrower when its longest resulting line is shorter than the screen.
      for (const auto& line : textadv_ui::chips::wrapLabel(items[i].label, areaWidth - 14, [&](const std::string& line){ return renderer.getTextWidth(chipFont, line.c_str()); })) {
        renderer.drawText(chipFont, x + paddingX, lineY, line.c_str(), !active);
        lineY += renderer.getLineHeight(chipFont);
      }
    } else {
      const auto label = renderer.truncatedText(chipFont, items[i].label.c_str(),
                                                 std::max(1, card.width - paddingX * 2));
      renderer.drawText(chipFont, x + paddingX, y + paddingY, label.c_str(), !active);
    }
  }
  renderer.drawLine(16, selectedTop - 5, w - 16, selectedTop - 5, 1, true);
  int labelY = selectedTop;
  for (const auto& line : selectedLines) {
    renderer.drawText(UI_HINT_FONT_ID, 16, labelY, line.c_str()); labelY += hintHeight;
  }
  renderer.drawText(UI_HINT_FONT_ID, 16, sendHintY, "Удерж.: Выбор — отправить, Назад — стереть");
  hints("Назад", "Выбор", "Вкладка <", "Вкладка >");
}
void TextAdventureActivity::openMap(Screen from) {
  mapReturn = from; screen = Screen::Map;
  mapSelected = std::max(0, exploration.index(exploration.current));
  requestUpdate();
}
bool TextAdventureActivity::hasZorkAtlas() const {
  return textadv_ui::zorkpackage::loaded() && !textadv_ui::zorkpackage::data().dynamicMap && machine.matchesStory(textadv_ui::zork1atlas::StoryRelease,textadv_ui::zork1atlas::StorySerial,
                              textadv_ui::zork1atlas::StoryChecksum);
}
void TextAdventureActivity::moveMapSelection(int delta) {
  if(exploration.rooms.empty())return;
  if(hasZorkAtlas()){
    const int next=textadv_ui::zorkmapnav::nextSelection(exploration,mapSelected,delta);
    if(next==mapSelected)return;
    mapSelected=next;
    requestUpdate();return;
  }
  std::vector<int> order;
  for(size_t i=0;i<exploration.rooms.size();++i)order.push_back(int(i));
  auto found=std::find(order.begin(),order.end(),mapSelected);
  const int index=found==order.end()?0:int(found-order.begin());
  mapSelected=order[(index+int(order.size())+delta)%order.size()];requestUpdate();
}
void TextAdventureActivity::changeMapArea(int delta) {
  if(!hasZorkAtlas() || exploration.rooms.empty()){moveMapSelection(delta);return;}
  const int next=textadv_ui::zorkmapnav::nextArea(exploration,mapSelected,delta);
  if(next==mapSelected)return;
  mapSelected=next;
  requestUpdate();
}
void TextAdventureActivity::drawMap(bool tabs) {
  namespace atlas=textadv_ui::zork1atlas;
  if(!hasZorkAtlas()){drawLegacyMap(tabs);return;}
  const auto& m=UITheme::getInstance().getMetrics();
  const int w=renderer.getScreenWidth(),h=renderer.getScreenHeight();
  const int lh=renderer.getLineHeight(UI_HINT_FONT_ID);
  if(!tabs)GUI.drawHeader(renderer,Rect{0,m.topPadding,w,m.headerHeight},"Карта — Зорк I");
  int top=m.topPadding+m.headerHeight+(tabs?62:12);
  if(exploration.rooms.empty()){
    renderer.drawCenteredText(UI_10_FONT_ID,top+40,"Карта откроется после первого хода");
    hints("Назад","Масштаб","Область","Область");return;
  }
  mapSelected=std::clamp(mapSelected,0,int(exploration.rooms.size())-1);
  if(!textadv_ui::zorkmapnav::sameLayer(exploration.current,exploration.rooms[mapSelected].id))
    mapSelected=std::max(0,exploration.index(exploration.current));
  const auto& room=exploration.rooms[mapSelected];
  const auto* place=atlas::find(room.id);
  if(!place){drawLegacyMap(tabs);return;}
  const auto subtitle=std::string(atlas::areaName(place->area))+(mapZoomed?" / крупно":" / обзор");
  renderer.drawCenteredText(UI_HINT_FONT_ID,top,subtitle.c_str());top+=lh+8;
  renderer.drawText(UI_HINT_FONT_ID,12,top,"З: запад");
  renderer.drawCenteredText(UI_HINT_FONT_ID,top,"С: север");
  const char* east="В: восток";
  renderer.drawText(UI_HINT_FONT_ID,w-12-renderer.getTextWidth(UI_HINT_FONT_ID,east),top,east);
  // A drawn north arrow remains visible regardless of glyph coverage.
  renderer.drawLine(w/2,top+lh+9,w/2,top+lh+1,2,true);
  renderer.drawLine(w/2,top+lh+1,w/2-4,top+lh+5,2,true);
  renderer.drawLine(w/2,top+lh+1,w/2+4,top+lh+5,2,true);
  top+=lh+16;
  const int panel=h-m.buttonHintsHeight-lh*7-22;
  const textadv_ui::atlasview::Rect canvas{12,top,w-24,std::max(40,panel-top-lh-8)};
  textadv_ui::atlasview::drawPlot(renderer,exploration,mapSelected,mapZoomed,canvas);
  renderer.drawCenteredText(UI_HINT_FONT_ID,canvas.y+canvas.h+4,"Ю: юг");
  renderer.drawLine(12,panel,w-12,panel,2,true);
  int y=panel+7;
  const auto order=textadv_ui::zorkmapnav::selectionOrder(exploration,mapSelected);
  const auto selectedAt=std::find(order.begin(),order.end(),mapSelected);
  const auto ordinal=selectedAt==order.end()?size_t{0}:size_t(selectedAt-order.begin())+1;
  const auto position=std::to_string(ordinal)+"/"+std::to_string(order.size());
  const int positionWidth=renderer.getTextWidth(UI_HINT_FONT_ID,position.c_str());
  const auto title=std::string(room.id==exploration.current?"Вы здесь: ":"Место: ")+place->label;
  renderer.drawText(UI_HINT_FONT_ID,16,y,renderer.truncatedText(UI_HINT_FONT_ID,title.c_str(),w-48-positionWidth).c_str());
  renderer.drawText(UI_HINT_FONT_ID,w-16-positionWidth,y,position.c_str());y+=lh;
  std::string landmark;
  if(room.id==64)landmark="Ориентиры: белый дом, почтовый ящик";
  else if(room.id==85)landmark="Ориентиры: белый дом, окно";
  else if(room.id==137 || room.id==209)landmark="Ориентир: белый дом";
  else if(room.id==238)landmark="Ориентир: большое дерево";
  else {
    const auto* currentPlace=atlas::find(exploration.current);
    if(currentPlace && currentPlace->area!=place->area)landmark="Вы сейчас: "+std::string(atlas::areaName(currentPlace->area));
    else landmark=room.id==exploration.current?"Вы здесь — чёрный квадрат":"Ваше место отмечено чёрным квадратом";
  }
  renderer.drawText(UI_HINT_FONT_ID,16,y,renderer.truncatedText(UI_HINT_FONT_ID,landmark.c_str(),w-32).c_str());y+=lh;
  std::vector<std::pair<uint16_t,std::string>> destinations;
  for(const auto& exit:exploration.exits)if(exit.from==room.id && atlas::find(exit.to)){
    auto found=std::find_if(destinations.begin(),destinations.end(),[&](const auto& entry){return entry.first==exit.to;});
    if(found==destinations.end())destinations.push_back({exit.to,textadv_ui::ExplorationMap::label(exit.direction)});
    else {found->second+="/";found->second+=textadv_ui::ExplorationMap::label(exit.direction);}
  }
  std::string routes="Пути: ";
  for(size_t i=0;i<destinations.size();++i){
    if(i)routes+="; ";
    const auto* target=atlas::find(destinations[i].first);
    routes+=destinations[i].second;routes+=": ";routes+=target->label;
    if(target->area!=place->area){routes+=" (";routes+=atlas::areaName(target->area);routes+=")";}
  }
  if(destinations.empty())routes+="ещё не пройдены";
  const auto lines=renderer.wrappedText(UI_HINT_FONT_ID,routes.c_str(),w-32,3);
  for(const auto& line:lines){renderer.drawText(UI_HINT_FONT_ID,16,y,line.c_str());y+=lh;}
  const int guideY=h-m.buttonHintsHeight-lh*2-8;
  renderer.drawText(UI_HINT_FONT_ID,16,guideY,"Боковые: места; удерж. Выбор: вы здесь");
  const auto hint=atlas::schematic()?"Линия: путь; стрелка: направление":"Стрелка — направление; пунктир — схема";
  renderer.drawText(UI_HINT_FONT_ID,16,guideY+lh,hint);
  if(tabs)hints("Назад","Масштаб","Вкладка","Вкладка");
  else hints("Назад","Масштаб","Область","Область");
}
void TextAdventureActivity::drawLegacyMap(bool tabs) {
  const auto& m = UITheme::getInstance().getMetrics();
  const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
  const auto heading = "Карта — " + storyTitle;
  if (!tabs) GUI.drawHeader(renderer, Rect{0, m.topPadding, w, m.headerHeight}, heading.c_str());
  const int top = m.topPadding + m.headerHeight + (tabs ? 62 : 12);
  const int lh = renderer.getLineHeight(UI_HINT_FONT_ID);
  const int bottom = h - m.buttonHintsHeight - lh * 4 - 20;
  if (exploration.rooms.empty()) {
    renderer.drawCenteredText(UI_10_FONT_ID, top + 40, "Карта откроется после первого хода");
  } else {
    mapSelected = std::clamp(mapSelected, 0, int(exploration.rooms.size()) - 1);
    const auto& center = exploration.rooms[mapSelected];
    const int bw = mapZoomed ? (w - 88) / 3 : (w - 144) / 5;
    const int bh = bw;
    const int sx = bw + 28, sy = bh + 36;
    const int cx = w / 2, cy = (top + bottom) / 2;
    const auto& package=textadv_ui::zorkpackage::data();
    const bool reference=package.referenceMap && machine.matchesStory(63,"860811",17554);
    const auto position=[&](const textadv_ui::ExplorationMap::Room& r){
      if(reference)for(const auto& p:package.places)if(p.id==r.id)return textadv_ui::zork2routes::Point{p.x,p.y};
      return textadv_ui::zork2routes::Point{r.x*2,r.y*2};
    };
    const auto origin=position(center);
    const auto px = [&](const textadv_ui::ExplorationMap::Room& r) { return cx + (position(r).x-origin.x)*sx/2; };
    const auto py = [&](const textadv_ui::ExplorationMap::Room& r) { return cy + (position(r).y-origin.y)*sy/2; };
    const auto visible = [&](const textadv_ui::ExplorationMap::Room& r) {
      return px(r)-bw/2>=8 && px(r)+bw/2<w-8 && py(r)-bh/2>=top && py(r)+bh/2<bottom;
    };
    std::vector<textadv_ui::zork2routes::Room> projectedRooms;
    projectedRooms.reserve(exploration.rooms.size());
    for (size_t i=0;i<exploration.rooms.size();++i) {
      const auto& r=exploration.rooms[i];
      const int x=px(r)-bw/2,y=py(r)-bh/2;
      auto shape=textadv_ui::zork2shape::forRoom(r.name);
      if(reference){const int kind=package.roomShape(r.id);if(kind>=0)shape=static_cast<textadv_ui::zork2shape::Shape>(kind);}
      projectedRooms.push_back({r.id,x,y,bw,bh,shape});
      if(!visible(r)) continue;
      renderer.fillRect(x,y,bw,bh,false);
      textadv_ui::zork2shape::draw(renderer,shape,x,y,bw,bh,int(i)==mapSelected?3:1);
      if(r.id==exploration.current) renderer.fillRect(x+bw/2-3,y+6,7,7,true);
      const int textWidth=shape==textadv_ui::zork2shape::Shape::Rectangle?bw-24:bw*7/10;
      const auto lines=renderer.wrappedText(UI_HINT_FONT_ID,r.name.c_str(),textWidth,mapZoomed?3:2);
      int ty=y+(bh-int(lines.size())*lh)/2;
      for(const auto& line:lines) {
        const auto text=renderer.truncatedText(UI_HINT_FONT_ID,line.c_str(),textWidth);
        renderer.drawText(UI_HINT_FONT_ID,x+(bw-renderer.getTextWidth(UI_HINT_FONT_ID,text.c_str()))/2,ty,text.c_str()); ty+=lh;
      }
    }
    textadv_ui::zork2mapview::draw(renderer,exploration,projectedRooms,
        textadv_ui::atlasview::Rect{8,top,w-16,bottom-top},UI_HINT_FONT_ID,mapZoomed);
    renderer.drawLine(12,bottom+4,w-12,bottom+4,1,true);
    const auto title=std::to_string(mapSelected+1)+"/"+std::to_string(exploration.rooms.size())+"  "+center.name;
    renderer.drawText(UI_HINT_FONT_ID,16,bottom+10,renderer.truncatedText(UI_HINT_FONT_ID,title.c_str(),w-32).c_str());
    std::string routes="Пройдено: ";
    unsigned shownDirections=0;
    bool any=false;
    for(const auto& e:exploration.exits) if(e.from==center.id && !(shownDirections & (1u<<e.direction))) {
      shownDirections |= 1u<<e.direction;
      const std::string label=textadv_ui::ExplorationMap::label(e.direction);
      if(any) routes+=", ";
      routes+=label; any=true;
    }
    if(!any) routes+="нет";
    const auto lines=renderer.wrappedText(UI_HINT_FONT_ID,routes.c_str(),w-32,1);
    int y=bottom+10+lh; for(const auto& line:lines){renderer.drawText(UI_HINT_FONT_ID,16,y,line.c_str());y+=lh;}
    renderer.fillRect(16,bottom+14+lh*2,7,7,true);
    const auto legend=renderer.truncatedText(UI_HINT_FONT_ID,"— вы здесь; поперечины — лестница",w-48);
    renderer.drawText(UI_HINT_FONT_ID,30,bottom+10+lh*2,legend.c_str());
    const auto travel=textadv_ui::zork2travel::inspect(machine);
    const bool randomExit=travel.supported &&
      ((center.id==144 && !travel.carouselStopped) || (center.id==187 && travel.carouselStopped) ||
       (textadv_ui::zork2travel::angled(center.id) && !travel.mazeSolved));
    renderer.drawText(UI_HINT_FONT_ID,16,bottom+10+lh*3,
        renderer.truncatedText(UI_HINT_FONT_ID,randomExit?"Случайные выходы не показаны":"Пунктир — связь; кружок — вход не проверен",w-32).c_str());
  }
  if (tabs) hints("Назад", "Масштаб", "Вкладка", "Вкладка");
  else hints("Назад", "Масштаб", "Пред. место", "След. место");
}

void TextAdventureActivity::drawMenu() {
  const auto& m = UITheme::getInstance().getMetrics();
  const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
  const char* title = "Меню истории";
  if (screen == Screen::Settings) title = "Настройки игры";
  else if (screen == Screen::Restart) title = "Начать историю заново?";
  else if (screen == Screen::SaveSlots) title = "Сохранить прогресс";
  else if (screen == Screen::RestoreSlots) title = "Восстановить прогресс";
  else if (screen == Screen::SlotActions) title = "Сохранение";
  else if (screen == Screen::SaveName) title = "Новое сохранение";
  else if (screen == Screen::SlotConfirm) title = deletingSlot ? "Удалить сохранение?" : "Заменить сохранение?";
  GUI.drawHeader(renderer, Rect{0, m.topPadding, w, m.headerHeight}, title);
  int top = m.topPadding + m.headerHeight + 12;
  if (!notice.empty()) {
    const int lines = screen == Screen::Settings ? 4 : screen == Screen::SlotActions || screen == Screen::SaveName || screen == Screen::SlotConfirm ? 2 : 1;
    for (const auto& line : renderer.wrappedText(UI_HINT_FONT_ID, notice.c_str(), w - 36, lines)) {
      renderer.drawText(UI_HINT_FONT_ID, 18, top, line.c_str()); top += renderer.getLineHeight(UI_HINT_FONT_ID);
    }
    top += 10;
  }
  const auto items = menuItems();
  GUI.drawList(renderer, Rect{0, top, w, h - m.buttonHintsHeight - top - 8}, items.size(), selected, [&](int i) { return items[i]; });
  hints("Назад", "Выбор", "Вверх", "Вниз");
}
void TextAdventureActivity::drawHelp() {
  const auto& m = UITheme::getInstance().getMetrics();
  const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, m.topPadding, w, m.headerHeight}, "Как играть");
  const std::string text = "Это текстовое приключение: читайте описание места и задавайте действия.\n\n"
      "На странице: Вверх/Вниз или боковые кнопки перелистывают текст. Выбор открывает составление команды, Назад — меню.\n\n"
      "В окне команды: Влево/Вправо меняют вкладку, Вверх/Вниз выбирают карточку слева направо, затем на следующей строке. Выбор добавляет слово. Удерживайте Выбор одну секунду, чтобы отправить команду, или Назад — чтобы стереть последнее слово. Короткое нажатие Назад возвращает к истории. Направление отправляется сразу, если команда пуста.\n\n"
      "Карта — четвёртая вкладка в командах и отдельный пункт меню. Русская схема разделена на пять областей. Боковые кнопки перебирают посещённые места текущей области по порядку и останавливаются на краях. Выбор меняет масштаб; удержание Выбора возвращает к вашему месту. В окне карты Влево/Вправо меняют известную область, а во вкладках команд — вкладку. Стрелки обозначают команды направления, линии — связи между комнатами, поперечины — лестницы. Толстая рамка и чёрная метка показывают ваше место, двойная рамка — выбранное. Неизведанные места скрыты. Карта сохраняется вместе с историей.\n\n"
      "Слова показывают предметы текущего места и инвентаря. Закрытые непрозрачные ёмкости скрывают содержимое. Кнопка «Связки» открывает предлоги, а «Ещё действия» и «Ещё слова» меняют страницы соответствующего списка. Для удара выберите цель, затем оружие: «с помощью» добавится автоматически.\n\n"
      "Клавиатура позволяет вводить имена, числа и свободные фразы, например ответ персонажу. Клавиатура позволяет ввести любую команду. Боковые кнопки меняют ряд, Влево/Вправо — букву, Выбор вводит её. В нижнем ряду есть пробел, стирание, смена языка и отправка.\n\n"
      "Автоматическое продолжение сохраняется после каждого ответа. В «Сохранить прогресс» можно создать до 20 отдельных сохранений: оставить дату, время и место или ввести своё название. «Восстановить прогресс» открывает список точек для выбора. Старое ручное сохранение доступно отдельно как «Прежнее сохранение». Последующие ходы не изменяют ручные точки. Перезапись и удаление требуют подтверждения; название можно изменить. При удалении игры можно оставить все сохранения или удалить их вместе с игрой.\n\n"
      "В настройках игры можно выбрать краткие или полные описания локаций. Полные повторяются при каждом входе; краткие показывают подробности только при первом посещении. Настройка сохраняется с прогрессом. В начале каждой страницы действий закреплены «Взять», «Оставить», «Положить». Витрина и предметы инвентаря находятся в начале списка слов, если доступны здесь.\n\n"
      "Язык текста и принимаемых слов определяется самой историей. Русское меню не переводит английскую историю.";
  std::vector<std::string> lines;
  size_t at = 0;
  while (at <= text.size()) {
    auto end = text.find('\n', at); if (end == std::string::npos) end = text.size();
    const auto paragraph = text.substr(at, end - at);
    if (paragraph.empty()) lines.emplace_back("");
    else { const auto wrapped = renderer.wrappedText(UI_10_FONT_ID, paragraph.c_str(), w - 40, 100); lines.insert(lines.end(), wrapped.begin(), wrapped.end()); }
    if (end == text.size()) break;
    at = end + 1;
  }
  int y = m.topPadding + m.headerHeight + 16;
  const int lh = renderer.getLineHeight(UI_10_FONT_ID) + 4;
  const int count = std::max(1, (h - m.buttonHintsHeight - y - 10) / lh);
  helpPage = std::clamp(helpPage, 0, std::max(0, (int(lines.size()) - 1) / count));
  for (int i = helpPage * count; i < int(lines.size()) && i < (helpPage + 1) * count; ++i) {
    renderer.drawText(UI_10_FONT_ID, 20, y, lines[i].c_str()); y += lh;
  }
  hints("Назад", "Назад", "Пред.", "Далее");
}
void TextAdventureActivity::drawKeyboard() {
  const auto& m = UITheme::getInstance().getMetrics();
  const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, m.topPadding, w, m.headerHeight}, namingSlot ? "Название сохранения" : "Ввести команду");
  int y = m.topPadding + m.headerHeight + 20;
  const auto command = std::string("> ") + (namingSlot ? saveName : textadv_ui::displayCommand(draft, commandLabels));
  renderer.drawRect(16, y, w - 32, renderer.getLineHeight(CommandFont) * 4 + 20, 2, true);
  int textY = y + 8;
  for (const auto& line : renderer.wrappedText(CommandFont, command.c_str(), w - 52, 4)) { renderer.drawText(CommandFont, 26, textY, line.c_str()); textY += renderer.getLineHeight(CommandFont); }
  y += renderer.getLineHeight(CommandFont) * 4 + 44;
  if (namingSlot && !notice.empty()) renderer.drawText(UI_HINT_FONT_ID, 16, y - 30,
      renderer.truncatedText(UI_HINT_FONT_ID, notice.c_str(), w - 32).c_str());
  const auto keys = keyboardKeys();
  const int cols = 10, rows = keys.size() / cols, cellW = (w - 32) / cols;
  const int cellH = std::min(62, (h - m.buttonHintsHeight - y - 45) / (rows + 1));
  for (int row = 0; row < rows; ++row) for (int col = 0; col < cols; ++col) {
    const int x = 16 + col * cellW, ky = y + row * cellH;
    const bool active = keyboardRow == row && keyboardColumn == col;
    if (active) renderer.fillRect(x, ky, cellW - 3, cellH - 3, true);
    else renderer.drawRect(x, ky, cellW - 3, cellH - 3, 1, true);
    const auto& key = keys[row * cols + col];
    renderer.drawText(UI_12_FONT_ID, x + (cellW - renderer.getTextWidth(UI_12_FONT_ID, key.c_str())) / 2, ky + (cellH - renderer.getTextHeight(UI_12_FONT_ID)) / 2, key.c_str(), !active);
  }
  const char* actions[] = {"Пробел", "Стереть", keyboardRussian ? "EN" : "РУС", namingSlot ? "Готово" : "Ввод", "Очистить"};
  for (int col = 0; col < 5; ++col) {
    const int x = 16 + col * cellW * 2, ky = y + rows * cellH;
    const bool active = keyboardRow == rows && keyboardColumn / 2 == col;
    if (active) renderer.fillRect(x, ky, cellW * 2 - 3, cellH - 3, true);
    else renderer.drawRect(x, ky, cellW * 2 - 3, cellH - 3, 1, true);
    renderer.drawText(UI_HINT_FONT_ID, x + 5, ky + (cellH - renderer.getTextHeight(UI_HINT_FONT_ID)) / 2, actions[col], !active);
  }
  hints("Назад", "Ввод", "Буква <", "Буква >");
}
void TextAdventureActivity::drawFrame() {
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  renderer.clearScreen();
  if (showCover) {
    if (drawArt(fullscreen,0)) return;
    showCover = false;
  }
  if (screen == Screen::Reading) drawReading();
  else if (screen == Screen::Commands) drawCommands();
  else if (screen == Screen::Map) drawMap();
  else if (screen == Screen::Help) drawHelp();
  else if (screen == Screen::Keyboard) drawKeyboard();
  else if (screen == Screen::Error) {
    const auto& m = UITheme::getInstance().getMetrics();
    const int w = renderer.getScreenWidth();
    GUI.drawHeader(renderer, Rect{0, m.topPadding, w, m.headerHeight}, "Не удалось запустить");
    int y = m.topPadding + m.headerHeight + 24;
    for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, errorMessage.c_str(), w - 40, 12)) { renderer.drawText(UI_10_FONT_ID, 20, y, line.c_str()); y += renderer.getLineHeight(UI_10_FONT_ID) + 4; }
    hints("Каталог", "Каталог", "", "");
  } else drawMenu();
}
void TextAdventureActivity::render(RenderLock&&){
  drawFrame();
  renderer.displayBuffer(cleanCover ? HalDisplay::FULL_REFRESH : HalDisplay::FAST_REFRESH);
  cleanCover = false;
}
void TextAdventureActivity::prepareFramebufferForCapture(){drawFrame();}
#endif
