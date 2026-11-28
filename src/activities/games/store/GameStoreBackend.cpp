#include "GameStoreBackend.h"
#if FREEINK_DEVICE_X4CLASSIC
#include <ArduinoJson.h>
#include <HalStorage.h>
#include "network/HttpDownloader.h"
#include <wolfssl/wolfcrypt/sha256.h>
#include <array>
#include <algorithm>
#include <cstring>

namespace game_store {
namespace {
constexpr const char* Directory = "/games/textadv";
constexpr const char* Cache = "/games/textadv/catalog.json";
struct Hash {
  wc_Sha256 context;
  bool ok = wc_InitSha256(&context) == 0;
  ~Hash() { if (ok) wc_Sha256Free(&context); }
  bool update(const uint8_t* b, size_t n) { return ok && wc_Sha256Update(&context, b, n) == 0; }
  std::string finish() {
    std::array<uint8_t,32> bytes{};
    if (!ok || wc_Sha256Final(&context, bytes.data()) != 0) return {};
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    for (auto b : bytes) { result += hex[b >> 4]; result += hex[b & 15]; }
    return result;
  }
};
bool parseCatalog(const std::string& json, std::vector<Game>& games) {
  if (json.empty() || json.size() > MaxCatalogBytes) return false;
  JsonDocument doc;
  if (deserializeJson(doc, json, DeserializationOption::NestingLimit(5)) || !doc.is<JsonObject>() ||
      !doc["schema"].is<int>() || doc["schema"].as<int>() != 1 || !doc["games"].is<JsonArray>()) return false;
  std::vector<Game> parsed;
  for (JsonObject obj : doc["games"].as<JsonArray>()) {
    if (parsed.size() >= 32 || !obj["bytes"].is<unsigned int>()) return false;
    for (const char* field : {"id","title","description","version","language","sha256","url"}) {
      if (!obj[field].is<const char*>()) return false;
      // ArduinoJson strings may contain embedded NUL. Reject rather than truncate a path or hash.
      const JsonString value = obj[field].as<JsonString>();
      if (std::strlen(value.c_str()) != value.size()) return false;
    }
    Game g;
    g.id=obj["id"].as<const char*>(); g.title=obj["title"].as<const char*>();
    g.description=obj["description"].as<const char*>(); g.version=obj["version"].as<const char*>();
    g.language=obj["language"].as<const char*>(); g.sha256=obj["sha256"].as<const char*>();
    g.url=obj["url"].as<const char*>(); g.bytes=obj["bytes"].as<unsigned int>();
    parsed.push_back(std::move(g));
  }
  if (!validCatalog(parsed)) return false;
  games = std::move(parsed);
  return true;
}
bool ensureDirectory() { return Storage.ensureDirectoryExists(Directory); }
bool recover(const std::string& path) {
  const std::string backup = path + ".bak";
  if (!Storage.exists(path.c_str()) && Storage.exists(backup.c_str())) return Storage.rename(backup.c_str(),path.c_str());
  return true;
}
bool commit(const std::string& path, const std::string& temp) {
  const std::string backup = path + ".bak";
  if (!recover(path)) return false;
  const bool hadFile = Storage.exists(path.c_str());
  if (Storage.exists(backup.c_str()) && !Storage.remove(backup.c_str())) return false;
  if (hadFile && !Storage.rename(path.c_str(), backup.c_str())) return false;
  if (!Storage.rename(temp.c_str(),path.c_str())) {
    if (hadFile) Storage.rename(backup.c_str(),path.c_str());
    return false;
  }
  if (hadFile) Storage.remove(backup.c_str());
  return true;
}
}

bool loadCachedCatalog(std::vector<Game>& games) {
  if (!recover(Cache)) return false;
  HalFile f;
  if (!Storage.openFileForRead("STORE",Cache,f) || f.size() > MaxCatalogBytes) return false;
  std::string json(f.size(),'\0');
  return f.read(json.data(),json.size()) == int(json.size()) && parseCatalog(json,games);
}
bool refreshCatalog(std::vector<Game>& games, std::string& error, const Progress& progress) {
  std::string json;
  const bool ok = HttpDownloader::fetchUrlVerified(CatalogUrl,[&](const uint8_t* b,size_t n) {
    if (n > MaxCatalogBytes - json.size()) return false;
    json.append(reinterpret_cast<const char*>(b),n);
    return !progress || progress(json.size(),0);
  });
  if (!ok) { error="Не удалось загрузить каталог. Проверьте Wi-Fi."; return false; }
  std::vector<Game> parsed;
  if (!parseCatalog(json,parsed)) { error="Формат каталога не поддерживается."; return false; }
  if (!ensureDirectory()) { error="Не удалось создать папку на SD-карте."; return false; }
  const std::string temp=std::string(Cache)+".part";
  HalFile f;
  if (!Storage.openFileForWrite("STORE",temp,f)) { error="Не удалось записать каталог."; return false; }
  const bool written=f.write(json.data(),json.size())==json.size();
  f.flush(); const bool closed=f.close();
  if (!written || !closed || !commit(Cache,temp)) {
    Storage.remove(temp.c_str()); error="Ошибка сохранения каталога на SD-карту."; return false;
  }
  games=std::move(parsed);
  return true;
}
bool installed(const Game& game) {
  const auto path=packagePath(game);
  if (path.empty()) return false;
  // Rendering may inspect installation state. Recovery renames belong only to
  // the loop task, so an interrupted commit is probed without mutating the card.
  const auto candidate=Storage.exists(path.c_str()) ? path : path+".bak";
  HalFile f;
  return Storage.openFileForRead("STORE",candidate,f) && f.size()==game.bytes;
}
bool verifyInstalled(const Game& game,std::string& error) {
  const auto path=packagePath(game);
  if (path.empty() || !recover(path)) { error="Некорректный пакет."; return false; }
  HalFile f;
  if (!Storage.openFileForRead("STORE",path,f) || f.size()!=game.bytes) { error="Файл игры отсутствует или повреждён."; return false; }
  Hash hash;
  std::array<uint8_t,1024> b{};
  size_t total=0;
  while (total<game.bytes) {
    const auto want=std::min(b.size(),game.bytes-total);
    if (f.read(b.data(),want)!=int(want) || (total==0 && !validBundleHeader(b.data(),want,game.bytes)) ||
        !hash.update(b.data(),want)) { error="Не удалось проверить файл игры."; return false; }
    total+=want;
  }
  if (hash.finish()!=game.sha256) { error="Файл игры повреждён. Скачайте его заново."; return false; }
  return true;
}
bool install(const Game& game,std::string& error,const Progress& progress) {
  const auto path=packagePath(game);
  if (path.empty()) { error="Некорректный пакет."; return false; }
  if (!ensureDirectory() || Storage.sdFreeBytes()<game.bytes+65536) { error="На SD-карте недостаточно места."; return false; }
  const auto temp=path+".part";
  HalFile f;
  if (!Storage.openFileForWrite("STORE",temp,f)) { error="Не удалось создать файл на SD-карте."; return false; }
  Hash hash; size_t total=0;
  const bool ok=HttpDownloader::fetchUrlVerified(game.url,[&](const uint8_t* b,size_t n) {
    if (n>game.bytes-total || !hash.update(b,n) || f.write(b,n)!=n) return false;
    // Header is checked after writing below, because a network chunk may have fewer than 64 bytes.
    total+=n;
    return !progress || progress(total,game.bytes);
  });
  f.flush(); const bool closed=f.close();
  bool header=false;
  { HalFile check; std::array<uint8_t,76> b{};
    header=Storage.openFileForRead("STORE",temp,check) && check.read(b.data(),b.size())==int(b.size()) &&
      validBundleHeader(b.data(),b.size(),total); }
  if (!ok || !closed || total!=game.bytes || hash.finish()!=game.sha256 || !header) {
    Storage.remove(temp.c_str()); error="Загрузка отменена или файл не прошёл проверку. Попробуйте снова."; return false;
  }
  if (!commit(path,temp)) { Storage.remove(temp.c_str()); error="Не удалось установить игру на SD-карту."; return false; }
  return true;
}
bool uninstall(const Game& game,std::string& error) {
  const auto path=packagePath(game);
  if (path.empty()) { error="Некорректный пакет."; return false; }
  for (const auto& file : {path+".bak",path+".part",path}) {
    if (Storage.exists(file.c_str()) && !Storage.remove(file.c_str())) { error="Не удалось удалить файл игры."; return false; }
  }
  // Saved games live separately. Removing a package intentionally preserves progress.
  return true;
}
} // namespace game_store
#endif
