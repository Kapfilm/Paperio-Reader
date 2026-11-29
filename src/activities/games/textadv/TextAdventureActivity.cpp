#include "TextAdventureActivity.h"
#include "TextAdventureCommands.h"
#include "CommandChipLayout.h"
#include "ZorkCommandVocabulary.h"

#if FREEINK_DEVICE_X4CLASSIC
#include <HalStorage.h>
#include <ArduinoJson.h>
#include "TextAdventureLocale.h"
#include <esp_heap_caps.h>
#include <I18n.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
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

// ArduinoJson's tree and string pool live in external RAM. The large Russian
// locale is streamed from SD, never copied into the small internal heap.
namespace {
struct ExternalJsonAllocator final : ArduinoJson::Allocator {
  void* allocate(size_t size) override { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
  void deallocate(void* ptr) override { heap_caps_free(ptr); }
  void* reallocate(void* ptr, size_t size) override { return heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
};
struct BoundedReader {
  HalFile& file;
  size_t remaining;
  int read() { if (!remaining) return -1; uint8_t c; if (file.read(&c, 1) != 1) { remaining = 0; return -1; } --remaining; return c; }
  size_t readBytes(char* buffer, size_t count) {
    count = std::min(count, remaining);
    const int got = file.read(reinterpret_cast<uint8_t*>(buffer), count);
    if (got <= 0) { remaining = 0; return 0; }
    remaining -= static_cast<size_t>(got); return static_cast<size_t>(got);
  }
};
}
struct TextAdventureActivity::Locale {
  ExternalJsonAllocator allocator;
  JsonDocument document{&allocator};
};
TextAdventureActivity::~TextAdventureActivity() = default;

std::string TextAdventureActivity::checkInstalledPackage(GfxRenderer& renderer, MappedInputManager& input) {
  TextAdventureActivity probe(renderer, input, "/games/textadv/zork1-ru.pgt", "Зорк I", "ru");
  if (!probe.loadStory()) return "TEXTADV_CHECK:FAIL " + probe.errorMessage;
  for (unsigned slice = 0; slice < 1000; ++slice) {
    const auto state = probe.machine.run(2000);
    if (state == textadv::ZMachine::State::Running) { delay(1); continue; }
    if (state == textadv::ZMachine::State::Error) return "TEXTADV_CHECK:FAIL " + probe.machine.error();
    const auto output = probe.machine.takeOutput();
    if (state != textadv::ZMachine::State::Input || output.find("Вы стоите") == std::string::npos)
      return "TEXTADV_CHECK:FAIL unexpected initial reply";
    return "TEXTADV_CHECK:PASS locale=ru location=" + probe.machine.statusLeft() +
           " output_bytes=" + std::to_string(output.size());
  }
  return "TEXTADV_CHECK:FAIL instruction budget";
}

TextAdventureActivity::TextAdventureActivity(GfxRenderer& renderer, MappedInputManager& input,
                                             std::string path, std::string title, std::string language)
    : Activity("TextAdventure", renderer, input), storyPath(std::move(path)),
      storyTitle(std::move(title)), storyLanguage(std::move(language)) {
  const auto id = storyId(storyPath);
  savePath = id.empty() ? "" : "/games/textadv/saves/" + id + ".save";
  if (storyTitle.empty()) {
    storyTitle = id == "zork1" ? "Zork I" : id == "zork2" ? "Zork II" : id == "zork3" ? "Zork III" : id;
  }
  keyboardRussian = storyLanguage == "ru";
}

void TextAdventureActivity::onEnter() {
  Activity::onEnter();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  if (loadStory()) {
    if (!restoreProgress()) {
      busy = true;
      processingSince = millis();
    }
  }
  requestUpdate();
}
void TextAdventureActivity::onExit() {
  if (loaded) saveProgress();
  Activity::onExit();
}
bool TextAdventureActivity::loadStory() {
  HalFile file;
  uint8_t header[12]{};
  if (savePath.empty() || storyPath != "/games/textadv/" + storyId(storyPath) + ".pgt" ||
      !Storage.openFileForRead("TEXTADV", storyPath.c_str(), file) ||
      file.size() < 76 || file.size() > MaxPackageBytes || file.read(header, sizeof(header)) != sizeof(header) ||
      header[0] != 'P' || header[1] != 'G' || header[2] != 'T' || header[3] != '1') {
    errorMessage = "Не удалось открыть пакет истории на SD-карте. Вернитесь в каталог и установите её заново.";
    screen = Screen::Error;
    return false;
  }
  const auto read32 = [](const uint8_t* b) { return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24; };
  const auto storyBytes = read32(header + 4), localeBytes = read32(header + 8);
  if (storyBytes < 64 || storyBytes > MaxStoryBytes || localeBytes < 2 || localeBytes > 1024 * 1024 ||
      uint64_t(storyBytes) + localeBytes + 12 != file.size()) {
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
  std::vector<uint8_t> bytes(storyBytes);
  if (file.read(bytes.data(), bytes.size()) != static_cast<int>(bytes.size()) || !machine.load(std::move(bytes))) {
    errorMessage = "Не удалось запустить историю: " + machine.error(); screen = Screen::Error; return false;
  }
  machine.setEchoInput(false);
  locale.reset(new Locale());
  BoundedReader reader{file, localeBytes};
  const auto jsonError = deserializeJson(locale->document, reader, DeserializationOption::NestingLimit(6));
  const auto& doc = locale->document;
  if (jsonError || !textadv::validLocaleRoot(doc, storyLanguage)) {
    LOG_ERR("TEXTADV", "Locale rejected: parse=%s remaining=%u object=%d language=%s",
            jsonError.c_str(), static_cast<unsigned>(reader.remaining), doc.is<JsonObjectConst>(),
            doc["language"].as<const char*>() ? doc["language"].as<const char*>() : "?");
    errorMessage = "Не удалось прочитать перевод истории"; screen = Screen::Error; return false;
  }
  size_t stringCount = 0;
  for (JsonPairConst pair : doc["strings"].as<JsonObjectConst>()) {
    const auto key = pair.key();
    uint32_t address = 0;
    if (!key.size() || key.size() > 6 || !pair.value().is<const char*>() || ++stringCount > 8192) {
      errorMessage = "Некорректная таблица перевода"; screen = Screen::Error; return false;
    }
    for (size_t i = 0; i < key.size(); ++i) {
      if (key.c_str()[i] < '0' || key.c_str()[i] > '9') {
        errorMessage = "Некорректный адрес перевода"; screen = Screen::Error; return false;
      }
      address = address * 10 + key.c_str()[i] - '0';
    }
    const JsonString value = pair.value().as<JsonString>();
    if (address >= storyBytes || value.size() > 16384 || std::strlen(value.c_str()) != value.size()) {
      errorMessage = "Некорректный текст перевода"; screen = Screen::Error; return false;
    }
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
  commandLabels["turn on"] = "включить";
  commandLabels["turn off"] = "выключить";
  commandLabels["inventory"] = "инвентарь";
  if (storyLanguage == "ru" && storyId(storyPath) == "zork1-ru")
    textadv_ui::correctZorkCommandLabels(commandLabels);
  machine.setTranslationLookup([this](uint32_t address) {
    const auto key = std::to_string(address);
    const char* translated = locale->document["strings"][key].as<const char*>();
    return translated;
  });
  loaded = true;
  return true;
}

bool TextAdventureActivity::saveProgress() {
  if (!loaded || savePath.empty() || machine.state() == textadv::ZMachine::State::Error) return false;
  const auto state = machine.snapshot();
  if (state.empty() || state.size() + transcript.size() + lastCommand.size() > MaxSaveBytes - 32) {
    saveFailed = true;
    return false;
  }
  if (!Storage.ensureDirectoryExists("/games/textadv/saves")) { saveFailed = true; return false; }
  ExternalBytes bytes{'P','T','A','S',1};
  put(bytes, state.size()); put(bytes, transcript.size()); put(bytes, lastCommand.size());
  bytes.insert(bytes.end(), state.begin(), state.end());
  bytes.insert(bytes.end(), transcript.begin(), transcript.end());
  bytes.insert(bytes.end(), lastCommand.begin(), lastCommand.end());
  put(bytes, checksum(bytes, bytes.size()));
  const auto temporary = savePath + ".tmp", backup = savePath + ".bak";
  HalFile file;
  if (!Storage.openFileForWrite("TEXTADV", temporary.c_str(), file)) { saveFailed = true; return false; }
  const bool written = file.write(bytes.data(), bytes.size()) == bytes.size();
  file.flush();
  const bool closed = file.close();
  ExternalBytes verify;
  if (!written || !closed || !readFile(temporary, verify, MaxSaveBytes) || verify != bytes) {
    saveFailed = true; return false;
  }
  if (Storage.exists(savePath.c_str())) {
    if (Storage.exists(backup.c_str()) && !Storage.remove(backup.c_str())) { saveFailed = true; return false; }
    if (!Storage.rename(savePath.c_str(), backup.c_str())) { saveFailed = true; return false; }
  }
  if (!Storage.rename(temporary.c_str(), savePath.c_str())) {
    if (!Storage.exists(savePath.c_str()) && Storage.exists(backup.c_str())) Storage.rename(backup.c_str(), savePath.c_str());
    saveFailed = true; return false;
  }
  saveFailed = false;
  return true;
}

bool TextAdventureActivity::restoreProgress() {
  for (const auto& path : {savePath, savePath + ".bak", savePath + ".tmp"}) {
    ExternalBytes bytes;
    if (!readFile(path, bytes, MaxSaveBytes) || bytes.size() < 21 ||
        bytes[0] != 'P' || bytes[1] != 'T' || bytes[2] != 'A' || bytes[3] != 'S' || bytes[4] != 1) continue;
    const auto ns = get(bytes, 5), nt = get(bytes, 9), nc = get(bytes, 13);
    if (ns > MaxSaveBytes || nt > MaxTranscriptBytes || nc > MaxCommandBytes ||
        uint64_t(ns) + nt + nc + 21 != bytes.size() ||
        get(bytes, bytes.size() - 4) != checksum(bytes, bytes.size() - 4)) continue;
    const std::vector<uint8_t> state(bytes.begin() + 17, bytes.begin() + 17 + ns);
    if (!machine.restore(state)) continue;
    transcript.assign(bytes.begin() + 17 + ns, bytes.begin() + 17 + ns + nt);
    lastCommand.assign(bytes.begin() + 17 + ns + nt, bytes.end() - 4);
    statusLeft = machine.statusLeft(); statusRight = machine.statusRight();
    busy = machine.state() == textadv::ZMachine::State::Running;
    processingSince = millis();
    page = 0;
    const auto lastReply = transcript.rfind("\n> ");
    replyStart = lastReply == std::string::npos ? 0 : lastReply;
    jumpToReply = true;
    notice = "Продолжено с последнего сохранения";
    updateWords();
    return true;
  }
  return false;
}

void TextAdventureActivity::acceptOutput() {
  auto output = machine.takeOutput();
  transcript += output;
  if (transcript.size() > MaxTranscriptBytes) {
    size_t erase = transcript.size() - MaxTranscriptBytes;
    auto newline = transcript.find('\n', erase);
    if (newline != std::string::npos) erase = newline + 1;
    while (erase < transcript.size() && (static_cast<uint8_t>(transcript[erase]) & 0xc0) == 0x80) ++erase;
    transcript.erase(0, erase);
    replyStart = replyStart > erase ? replyStart - erase : 0;
  }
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
    updateWords();
    saveProgress();
  }
  requestUpdate();
}
void TextAdventureActivity::sendCommand(std::string command) {
  if (busy || command.empty() || command.size() > MaxCommandBytes) return;
  while (!command.empty() && command.back() == ' ') command.pop_back();
  if (command.empty()) return;
  std::string storyCommand;
  if (!textadv_ui::toStoryCommand(command, commandLabels, storyCommand)) {
    notice = "Нет такого слова в переводе. Выберите действие и предмет из списка.";
    screen = Screen::Reading;
    requestUpdate(); return;
  }
  bool accepted = false;
  if (machine.state() == textadv::ZMachine::State::Character) {
    // Character prompts in classic adventures normally expect an ASCII key.
    accepted = machine.submitChar(static_cast<unsigned char>(storyCommand[0]));
  } else if (machine.state() == textadv::ZMachine::State::Input) {
    accepted = machine.submit(storyCommand);
  }
  if (!accepted) { notice = "История сейчас не ожидает команду"; requestUpdate(); return; }
  replyStart = transcript.size();
  transcript += "\n> " + textadv_ui::displayCommand(command, commandLabels) + "\n";
  lastCommand = command; draft.clear(); notice.clear();
  screen = Screen::Reading; page = 0; jumpToReply = true;
  busy = true; processingShown = false; processingSince = millis();
  requestUpdate();
}
void TextAdventureActivity::updateWords() {
  words.clear();
  auto remember = [&](const std::string& token) {
    if (token.size() < 2 || token.size() >= 48 || !machine.knowsWord(token)) return;
    const auto found = commandLabels.find(token);
    const auto label = textadv_ui::lower(found == commandLabels.end() ? token : found->second);
    for (auto& existing : words) {
      const auto entry = commandLabels.find(existing);
      if (textadv_ui::lower(entry == commandLabels.end() ? existing : entry->second) == label) {
        // Prefer a complete dictionary token over its six-letter Z3 alias.
        if (token.size() > existing.size()) existing = token;
        return;
      }
    }
    if (words.size() < 70) words.push_back(token);
  };
  const size_t start = std::max(std::min(replyStart, transcript.size()), transcript.size() > 5000 ? transcript.size() - 5000 : size_t(0));
  std::string word;
  auto add = [&] {
    remember(word);
    word.clear();
  };
  for (size_t i = start; i < transcript.size(); ++i) {
    const auto c = static_cast<unsigned char>(transcript[i]);
    if (std::isalpha(c) || c >= 128 || c == '\'') word.push_back(c < 128 ? std::tolower(c) : c);
    else add();
  }
  add();
  const auto description = textadv_ui::lower(transcript.substr(start));
  for (const auto& entry : commandLabels) {
    if (textadv_ui::containsPhrase(description, textadv_ui::lower(entry.second))) remember(entry.first);
  }
}

std::vector<TextAdventureActivity::Choice> TextAdventureActivity::choices() const {
  std::vector<Choice> result{{"Отправить", "#send"}, {"Клавиатура", "#keys"},
                             {"Стереть слово", "#delete"}, {"Очистить", "#clear"}};

  if (category == 0) {
    const char* labels[] = {"Осмотреться", "Инвентарь", "Взять", "Оставить", "Положить", "Осмотреть", "Открыть", "Закрыть",
                            "Прочитать", "Включить", "Выключить", "Дать", "Ждать", "Да", "Нет"};
    const char* en[] = {"look", "inventory", "take", "drop", "put", "examine", "open", "close", "read", "turn on", "turn off", "give", "wait", "yes", "no"};
    for (size_t i = 0; i < sizeof(en) / sizeof(en[0]); ++i) result.push_back({labels[i], en[i]});
  } else if (category == 1) {
    for (const auto& word : words) {
      const auto found = commandLabels.find(word);
      result.push_back({found == commandLabels.end() ? word : found->second, word});
    }
    for (const auto* word : {"in", "on", "from", "with", "to", "all"}) {
      const auto found = commandLabels.find(word);
      const std::string label = found == commandLabels.end() ? word : found->second;
      if (std::none_of(result.begin(), result.end(), [&](const Choice& c) {
            return textadv_ui::lower(c.label) == textadv_ui::lower(label);
          })) result.push_back({label, word});
    }
  } else {
    const char* labels[] = {"Север", "Юг", "Запад", "Восток", "Северо-восток", "Северо-запад", "Юго-восток", "Юго-запад", "Вверх", "Вниз", "Внутрь", "Наружу"};
    const char* en[] = {"north", "south", "west", "east", "northeast", "northwest", "southeast", "southwest", "up", "down", "in", "out"};
    for (int i = 0; i < 12; ++i) result.push_back({labels[i], en[i]});
  }
  return result;
}
std::vector<std::string> TextAdventureActivity::menuItems() const {
  if (screen == Screen::Restart) return {"Начать заново", "Отмена"};
  return {"Продолжить", "Действия и направления", "Ввести команду", "Осмотреться", "Инвентарь", "Повторить команду",
          "Сохранить прогресс", "Восстановить прогресс", "Как играть", "Начать заново", "Вернуться в каталог"};
}
void TextAdventureActivity::activateCommand() {
  notice.clear();
  const auto items = choices();
  if (selected < 0 || selected >= int(items.size())) return;
  const auto word = items[selected].word;
  if (word == "#send") { sendCommand(draft); return; }
  if (word == "#keys") { openKeyboard(); return; }
  if (word == "#delete") {
    textadv_ui::eraseLastCommandWord(draft, commandLabels);
  } else if (word == "#clear") draft.clear();
  else if (category == 2 && draft.empty()) { sendCommand(word); return; }
  else if (draft.size() + word.size() + 1 <= MaxCommandBytes) {
    if (!draft.empty()) draft += ' ';
    draft += word;
    if (category == 0 && (word == "look" || word == "inventory" || word == "wait" || word == "осмотреться" || word == "инвентарь" || word == "ждать")) {
      sendCommand(draft); return;
    }
    if (category == 0) { category = 1; selected = 4; }
  }
  requestUpdate();
}
void TextAdventureActivity::activateMenu() {
  if (screen == Screen::Restart) {
    if (selected == 0) {
      // Keep the old autosave until a new initial prompt has been reached.
      loaded = false; transcript.clear(); lastCommand.clear(); draft.clear(); words.clear();
      if (loadStory()) { busy = true; processingSince = millis(); screen = Screen::Reading; jumpToReply = true; replyStart = 0; }
    } else screen = Screen::Menu;
    selected = 0; requestUpdate(); return;
  }
  switch (selected) {
    case 0: screen = Screen::Reading; break;
    case 1: screen = Screen::Commands; selected = 0; notice.clear(); break;
    case 2: openKeyboard(); return;
    case 3: sendCommand("look"); return;
    case 4: sendCommand("inventory"); return;
    case 5: sendCommand(lastCommand); return;
    case 6: notice = saveProgress() ? "Прогресс сохранён" : "Не удалось сохранить прогресс на SD"; break;
    case 7: notice = restoreProgress() ? "Прогресс восстановлен" : "Нет подходящего сохранения"; screen = Screen::Reading; break;
    case 8: screen = Screen::Help; helpPage = 0; break;
    case 9: screen = Screen::Restart; selected = 1; break;
    case 10: if (saveProgress() || !loaded) { finish(); return; } notice = "Не удалось сохранить. Назад — вернуться в игру."; break;
  }
  requestUpdate();
}
void TextAdventureActivity::openKeyboard() {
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
  const auto keys = keyboardKeys();
  const int rows = int(keys.size()) / 10;
  if (mappedInput.wasPressed(MappedInputManager::Button::Left)) keyboardColumn = (keyboardColumn + 9) % 10;
  else if (mappedInput.wasPressed(MappedInputManager::Button::Right)) keyboardColumn = (keyboardColumn + 1) % 10;
  else if (mappedInput.wasPressed(MappedInputManager::Button::Up)) keyboardRow = (keyboardRow + rows) % (rows + 1);
  else if (mappedInput.wasPressed(MappedInputManager::Button::Down)) keyboardRow = (keyboardRow + 1) % (rows + 1);
  else if (mappedInput.wasReleased(MappedInputManager::Button::Back)) { screen = Screen::Commands; selected = 0; }
  else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (keyboardRow < rows) {
      const auto& key = keys[keyboardRow * 10 + keyboardColumn];
      if (draft.size() + key.size() <= MaxCommandBytes) draft += key;
    } else switch (keyboardColumn / 2) {
      case 0: if (draft.size() < MaxCommandBytes) draft += ' '; break;
      case 1: eraseLastCharacter(draft); break;
      case 2: keyboardRussian = !keyboardRussian; keyboardRow = keyboardColumn = 0; break;
      case 3: sendCommand(draft); return;
      case 4: draft.clear(); break;
    }
  } else return;
  requestUpdate();
}

bool TextAdventureActivity::onLongBack() {
  RenderLock lock(*this);
  if (screen != Screen::Commands) return false;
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
  const auto confirm = commandConfirm.update(screen == Screen::Commands,
      mappedInput.wasPressed(MappedInputManager::Button::Confirm),
      mappedInput.isPressed(MappedInputManager::Button::Confirm),
      mappedInput.wasReleased(MappedInputManager::Button::Confirm), millis());
  const auto back = commandBack.update(screen == Screen::Commands,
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
    navigator.onNext([this] { page = std::min(page + 1, pageCount - 1); jumpToReply = false; requestUpdate(); });
    navigator.onPrevious([this] { page = std::max(0, page - 1); jumpToReply = false; requestUpdate(); });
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
      screen = Screen::Reading; requestUpdate(); return;
    }
    if (confirm == textadv_ui::CommandButtonPress::Action::Long) {
      if (draft.empty()) { notice = "Сначала составьте команду"; requestUpdate(); }
      else sendCommand(draft);
      return;
    }
    if (mappedInput.wasPressed(MappedInputManager::Button::Left)) { category = (category + 2) % 3; selected = 0; notice.clear(); requestUpdate(); }
    else if (mappedInput.wasPressed(MappedInputManager::Button::Right)) { category = (category + 1) % 3; selected = 0; notice.clear(); requestUpdate(); }
    navigator.onPressAndContinuous({MappedInputManager::Button::Down}, [this] { selected = ButtonNavigator::nextIndex(selected, choices().size()); notice.clear(); requestUpdate(); });
    navigator.onPressAndContinuous({MappedInputManager::Button::Up}, [this] { selected = ButtonNavigator::previousIndex(selected, choices().size()); notice.clear(); requestUpdate(); });
    if (confirm == textadv_ui::CommandButtonPress::Action::Short) activateCommand();
    return;
  }
  const auto count = int(menuItems().size());
  navigator.onNext([this, count] { selected = ButtonNavigator::nextIndex(selected, count); requestUpdate(); });
  navigator.onPrevious([this, count] { selected = ButtonNavigator::previousIndex(selected, count); requestUpdate(); });
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) { screen = Screen::Reading; requestUpdate(); }
  else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) activateMenu();
}

void TextAdventureActivity::hints(const char* a, const char* b, const char* c, const char* d) {
  const auto labels = mappedInput.mapLabels(a, b, c, d);
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4, true);
}
std::vector<std::string> TextAdventureActivity::wrapTranscript(int font, int width) const {
  std::vector<std::string> lines;
  size_t at = 0;
  while (at <= transcript.size()) {
    auto end = transcript.find('\n', at);
    if (end == std::string::npos) end = transcript.size();
    auto paragraph = transcript.substr(at, end - at);
    if (!paragraph.empty() && paragraph.back() == '\r') paragraph.pop_back();
    if (paragraph.empty()) lines.emplace_back("");
    else {
      auto wrapped = renderer.wrappedText(font, paragraph.c_str(), width, 600);
      lines.insert(lines.end(), wrapped.begin(), wrapped.end());
    }
    if (end == transcript.size()) break;
    at = end + 1;
  }
  return lines;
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
  const auto lines = wrapTranscript(UI_10_FONT_ID, width - 40);
  pageCount = std::max(1, (int(lines.size()) + count - 1) / count);
  if (jumpToReply) {
    // Locate the first line of this reply without changing the transcript.
    const auto old = transcript.substr(0, std::min(replyStart, transcript.size()));
    int previousLines = 0; size_t at = 0;
    while (at < old.size()) {
      auto end = old.find('\n', at); if (end == std::string::npos) end = old.size();
      const auto part = old.substr(at, end - at);
      previousLines += part.empty() ? 1 : int(renderer.wrappedText(UI_10_FONT_ID, part.c_str(), width - 40, 600).size());
      if (end == old.size()) break;
      at = end + 1;
    }
    page = std::clamp(previousLines / count, 0, pageCount - 1); jumpToReply = false;
  }
  page = std::clamp(page, 0, pageCount - 1);
  for (int i = page * count; i < int(lines.size()) && i < (page + 1) * count; ++i) {
    renderer.drawText(UI_10_FONT_ID, 20, y, lines[i].c_str()); y += lineHeight;
  }
  const int foot = height - metrics.buttonHintsHeight - footerHeight;
  renderer.drawLine(16, foot, width - 16, foot, 1, true);
  std::string message = busy ? "Вычисление ответа..." : machine.state() == textadv::ZMachine::State::Finished ? "История завершена. Меню — начать заново." :
                        machine.state() == textadv::ZMachine::State::Character ? "История ждёт одну клавишу" : notice;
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
  const char* tabs[] = {"Действия", "Слова", "Направления"};
  constexpr int tabGap = 6;
  const int tabWidth = (w - 32 - tabGap * 2) / 3;
  const int tabsLeft = (w - (tabWidth * 3 + tabGap * 2)) / 2;
  for (int i = 0; i < 3; ++i) {
    const int x = tabsLeft + i * (tabWidth + tabGap);
    const bool active = category == i;
    if (active) renderer.fillRect(x, top, tabWidth, 36, true);
    else renderer.drawRect(x, top, tabWidth, 36, 2, true);
    const auto text = renderer.truncatedText(STATUS_LARGE_FONT_ID, tabs[i], tabWidth - 12);
    const int textWidth = renderer.getTextWidth(STATUS_LARGE_FONT_ID, text.c_str());
    renderer.drawText(STATUS_LARGE_FONT_ID, x + (tabWidth - textWidth) / 2,
                      top + (36 - renderer.getLineHeight(STATUS_LARGE_FONT_ID)) / 2, text.c_str(), !active);
  }
  top += 48;
  const int boxHeight = renderer.getLineHeight(CommandFont) * 3 + 20;
  renderer.drawRect(16, top, w - 32, boxHeight, 2, true);
  int y = top + 8;
  const auto command = std::string("> ") + textadv_ui::displayCommand(draft, commandLabels);
  for (const auto& line : renderer.wrappedText(CommandFont, command.c_str(), w - 52, 3)) {
    renderer.drawText(CommandFont, 26, y, line.c_str()); y += renderer.getLineHeight(CommandFont);
  }
  top += boxHeight + 12;
  const auto items = choices();
  selected = std::clamp(selected, 0, int(items.size()) - 1);
  const int hintHeight = renderer.getLineHeight(UI_HINT_FONT_ID);
  const int sendHintY = h - m.buttonHintsHeight - hintHeight - 6;
  const int selectedTop = sendHintY - hintHeight * 2 - 8;
  const int areaWidth = w - 32, areaHeight = std::max(1, selectedTop - 10 - top);
  int chipFont = UI_10_FONT_ID, paddingX = 7, paddingY = 3;
  textadv_ui::chips::Layout cards;
  std::vector<int> widths;
  const auto measure = [&](int font) {
    widths.clear();
    for (const auto& item : items) widths.push_back(renderer.getTextWidth(font, item.label.c_str()));
  };
  for (const int font : {UI_10_FONT_ID, STATUS_LARGE_FONT_ID, UI_HINT_FONT_ID}) {
    chipFont = font;
    measure(font);
    cards = textadv_ui::chips::layout(areaWidth, areaHeight, widths,
                                      renderer.getLineHeight(font), paddingX, paddingY, 5);
    if (cards.fits && cards.labelsFit) break;
  }
  if (!cards.fits || !cards.labelsFit) {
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
    const auto label = renderer.truncatedText(chipFont, items[i].label.c_str(),
                                               std::max(1, card.width - paddingX * 2));
    renderer.drawText(chipFont, x + paddingX, y + paddingY, label.c_str(), !active);
  }
  renderer.drawLine(16, selectedTop - 5, w - 16, selectedTop - 5, 1, true);
  const auto selectedLabel = notice.empty() ? "Выбрано: " + items[selected].label : notice;
  int labelY = selectedTop;
  for (const auto& line : renderer.wrappedText(UI_HINT_FONT_ID, selectedLabel.c_str(), areaWidth, 2)) {
    renderer.drawText(UI_HINT_FONT_ID, 16, labelY, line.c_str()); labelY += hintHeight;
  }
  renderer.drawText(UI_HINT_FONT_ID, 16, sendHintY, "Удерж.: Выбор — отправить, Назад — стереть");
  hints("Назад", "Выбор", "Вкладка <", "Вкладка >");
}
void TextAdventureActivity::drawMenu() {
  const auto& m = UITheme::getInstance().getMetrics();
  const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
  GUI.drawHeader(renderer, Rect{0, m.topPadding, w, m.headerHeight}, screen == Screen::Restart ? "Начать историю заново?" : "Меню истории");
  int top = m.topPadding + m.headerHeight + 12;
  if (!notice.empty()) {
    renderer.drawText(UI_HINT_FONT_ID, 18, top, renderer.truncatedText(UI_HINT_FONT_ID, notice.c_str(), w - 36).c_str());
    top += renderer.getLineHeight(UI_HINT_FONT_ID) + 10;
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
      "Клавиатура позволяет ввести любую команду. Боковые кнопки меняют ряд, Влево/Вправо — букву, Выбор вводит её. В нижнем ряду есть пробел, стирание, смена языка и отправка.\n\n"
      "Прогресс сохраняется после каждого ответа. Выход и удаление установленной истории в каталоге сохраняют прохождение на SD. После повторной установки можно продолжить.\n\n"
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
  GUI.drawHeader(renderer, Rect{0, m.topPadding, w, m.headerHeight}, "Ввести команду");
  int y = m.topPadding + m.headerHeight + 20;
  const auto command = std::string("> ") + textadv_ui::displayCommand(draft, commandLabels);
  renderer.drawRect(16, y, w - 32, renderer.getLineHeight(CommandFont) * 4 + 20, 2, true);
  int textY = y + 8;
  for (const auto& line : renderer.wrappedText(CommandFont, command.c_str(), w - 52, 4)) { renderer.drawText(CommandFont, 26, textY, line.c_str()); textY += renderer.getLineHeight(CommandFont); }
  y += renderer.getLineHeight(CommandFont) * 4 + 44;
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
  const char* actions[] = {"Пробел", "Стереть", keyboardRussian ? "EN" : "РУС", "Ввод", "Очистить"};
  for (int col = 0; col < 5; ++col) {
    const int x = 16 + col * cellW * 2, ky = y + rows * cellH;
    const bool active = keyboardRow == rows && keyboardColumn / 2 == col;
    if (active) renderer.fillRect(x, ky, cellW * 2 - 3, cellH - 3, true);
    else renderer.drawRect(x, ky, cellW * 2 - 3, cellH - 3, 1, true);
    renderer.drawText(UI_HINT_FONT_ID, x + 5, ky + (cellH - renderer.getTextHeight(UI_HINT_FONT_ID)) / 2, actions[col], !active);
  }
  hints("Назад", "Ввод", "Буква <", "Буква >");
}
void TextAdventureActivity::render(RenderLock&&) {
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  renderer.clearScreen();
  if (screen == Screen::Reading) drawReading();
  else if (screen == Screen::Commands) drawCommands();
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
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
#endif
