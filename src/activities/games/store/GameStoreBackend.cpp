#include "GameStoreBackend.h"
#include "activities/games/apps/LegacyGameSaves.h"
#if FREEINK_DEVICE_X4CLASSIC
#include "activities/games/textadv/TextAdventureSaveSlots.h"
#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Preferences.h>
#include <Logging.h>
#include "network/HttpDownloader.h"
#include <wolfssl/wolfcrypt/sha256.h>
#include <array>
#include <algorithm>
#include <cstring>
#include <chrono>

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
    if (!obj["runtime"].isNull()) {
      if(!obj["runtime"].is<const char*>())return false;
      const auto value=obj["runtime"].as<JsonString>();
      if(std::strlen(value.c_str())!=value.size())return false;
    }
    Game g;
    g.runtime=obj["runtime"] | "zmachine";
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
bool ensureDirectory(const Game* g=nullptr) { return Storage.ensureDirectoryExists(g && g->runtime=="lua" ? "/games/apps" : Directory); }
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
bool readReceipt(const std::string& path,Game& game) {
  HalFile f;
  if(!Storage.openFileForRead("STORE",path,f) || f.size()>4096)return false;
  std::string json(f.size(),'\0');std::vector<Game> games;
  if(f.read(json.data(),json.size())!=int(json.size()) || !parseCatalog(json,games) || games.size()!=1)return false;
  game=std::move(games[0]);return true;
}
std::string receiptJson(const Game& g) {
  JsonDocument doc;doc["schema"]=1;auto o=doc["games"].to<JsonArray>().add<JsonObject>();
  o["id"]=g.id;o["title"]=g.title;o["description"]=g.description;o["version"]=g.version;
  o["language"]=g.language;o["sha256"]=g.sha256;o["url"]=g.url;o["bytes"]=g.bytes;o["runtime"]=g.runtime;
  std::string result;serializeJson(doc,result);return result;
}
bool matches(const std::string& path,const Game& game) {
  HalFile f;if(!Storage.openFileForRead("STORE",path,f) || f.size()!=game.bytes)return false;
  Hash hash;std::array<uint8_t,1024> b{};size_t total=0;
  while(total<game.bytes){
    const auto n=std::min(b.size(),game.bytes-total);
    if(f.read(b.data(),n)!=int(n) || (!total && !validPackageHeader(game,b.data(),n,game.bytes)) || !hash.update(b.data(),n))return false;
    total+=n;
  }
  return hash.finish()==game.sha256;
}
bool sameIdentity(const Game& a,const Game& b){return a.id==b.id && a.runtime==b.runtime;}
bool headerMatches(const std::string& path,const Game& game,size_t expectedSize=0) {
  HalFile f;std::array<uint8_t,76> bytes{};
  if(!Storage.openFileForRead("STORE",path,f))return false;
  const auto size=f.size(),count=std::min(size,bytes.size());
  return (!expectedSize || size==expectedSize) && f.read(bytes.data(),count)==int(count) &&
    validPackageHeader(game,bytes.data(),count,size);
}
bool readInstalledReceipt(const Game& game,Game& receipt) {
  const auto path=packagePath(game);if(path.empty())return false;
  if(readReceipt(path+".meta",receipt) && sameIdentity(game,receipt))return true;
  if(!readReceipt(path+".meta.bak",receipt) || !sameIdentity(game,receipt))return false;
  // An interrupted commit can leave only backup metadata. Read its version
  // without repairing or hashing files while listing games. Launch validation
  // still checks the complete matching package and performs recovery.
  return headerMatches(path,receipt,receipt.bytes) || headerMatches(path+".bak",receipt,receipt.bytes);
}
bool recoverPackage(const Game& game) {
  const auto path=packagePath(game),meta=path+".meta";Game current,backup;
  const bool haveCurrent=readReceipt(meta,current) && sameIdentity(current,game);
  const bool haveBackup=readReceipt(meta+".bak",backup) && sameIdentity(backup,game);
  if(haveCurrent && matches(path,current))return true;
  const Game* old=haveBackup?&backup:haveCurrent?&current:nullptr;
  if(old && matches(path+".bak",*old)){
    if(Storage.exists(path.c_str()) && !Storage.remove(path.c_str()))return false;
    if(!Storage.rename((path+".bak").c_str(),path.c_str()))return false;
    if(haveBackup){if(Storage.exists(meta.c_str()))Storage.remove(meta.c_str());return Storage.rename((meta+".bak").c_str(),meta.c_str());}
    return true;
  }
  if(haveBackup && matches(path,backup)){
    if (Storage.exists(meta.c_str())) Storage.remove(meta.c_str());
    return Storage.rename((meta+".bak").c_str(),meta.c_str());
  }
  // Legacy PGT installations had no receipt. Their catalog still verifies them.
  return !haveCurrent && !haveBackup ? recover(path) : false;
}
bool commitPackage(const Game& game,const std::string& temp) {
  const auto path=packagePath(game),meta=path+".meta",metaTemp=meta+".part";
  const auto json=receiptJson(game);HalFile receipt;
  if(!Storage.openFileForWrite("STORE",metaTemp,receipt))return false;
  const bool wrote=receipt.write(json.data(),json.size())==json.size();receipt.flush();const bool closed=receipt.close();
  if(!wrote || !closed){Storage.remove(metaTemp.c_str());return false;}
  const bool had=Storage.exists(path.c_str()),hadMeta=Storage.exists(meta.c_str());
  for(const auto& f:{path+".bak",meta+".bak"})if(Storage.exists(f.c_str()) && !Storage.remove(f.c_str()))return false;
  if(had && !Storage.rename(path.c_str(),(path+".bak").c_str()))return false;
  if(hadMeta && !Storage.rename(meta.c_str(),(meta+".bak").c_str())){
    if (had) Storage.rename((path+".bak").c_str(),path.c_str());
    return false;
  }
  if(!Storage.rename(temp.c_str(),path.c_str()) || !Storage.rename(metaTemp.c_str(),meta.c_str())){
    if(Storage.exists(path.c_str()))Storage.remove(path.c_str());
    if(had)Storage.rename((path+".bak").c_str(),path.c_str());
    if(hadMeta)Storage.rename((meta+".bak").c_str(),meta.c_str());
    Storage.remove(metaTemp.c_str());return false;
  }
  for(const auto& f:{path+".bak",meta+".bak"})if(Storage.exists(f.c_str()))Storage.remove(f.c_str());
  return true;
}
bool removeSaveTree(const std::string& path,unsigned depth=0) {
  if(depth>4)return false;
  HalFile dir=Storage.open(path.c_str());
  if(!dir)return true;
  if(!dir.isDirectory()){dir.close();return Storage.remove(path.c_str());}
  std::vector<std::pair<std::string,bool>> children;char name[160];
  for(HalFile entry=dir.openNextFile();entry;entry=dir.openNextFile()){
    entry.getName(name,sizeof(name));const bool directory=entry.isDirectory();entry.close();
    const std::string leaf=name;
    if(leaf.empty() || leaf=="." || leaf==".." || leaf.find('/')!=std::string::npos || children.size()>=256){dir.close();return false;}
    children.emplace_back(path+"/"+leaf,directory);
  }
  dir.close();
  for(const auto& child:children)if(child.second ? !removeSaveTree(child.first,depth+1) : !Storage.remove(child.first.c_str()))return false;
  return Storage.removeDir(path.c_str());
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
  const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
  const auto catalogRequest=std::string(CatalogUrl)+"?refresh="+std::to_string(nonce);
  const bool ok = HttpDownloader::fetchUrlVerified(catalogRequest,[&](const uint8_t* b,size_t n) {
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
  const auto path=packagePath(game);if(path.empty())return false;
  const auto candidate=Storage.exists(path.c_str()) ? path : path+".bak";
  return headerMatches(candidate,game);
}
bool updateAvailable(const Game& game) {
  if(!installed(game))return false;
  Game receipt;if(!readInstalledReceipt(game,receipt))return true;
  int comparison=0;
  if(compareNumericVersions(game.version,receipt.version,comparison))
    return comparison>0 || (comparison==0 && receipt.sha256!=game.sha256);
  return receipt.sha256!=game.sha256 || receipt.version!=game.version;
}
std::string installedVersion(const Game& game) {
  Game receipt;return readInstalledReceipt(game,receipt) ? receipt.version : std::string();
}
bool verifyInstalled(const Game& game,std::string& error) {
  const auto path=packagePath(game);
  if(path.empty() || !recoverPackage(game)){error="Не удалось восстановить установленную игру.";return false;}
  Game receipt;
  const Game& expected=readReceipt(path+".meta",receipt) && sameIdentity(game,receipt)?receipt:game;
  if(!matches(path,expected)){error="Файл игры повреждён. Скачайте его заново.";return false;}
  return true;
}
bool install(const Game& game,std::string& error,const Progress& progress) {
  const auto path=packagePath(game);
  if (path.empty()) { error="Некорректный пакет."; return false; }
  if (!ensureDirectory(&game) || Storage.sdFreeBytes()<game.bytes+65536) { error="На SD-карте недостаточно места."; return false; }
  if(!recoverPackage(game)){error="Не удалось восстановить установленную игру.";return false;}
  const auto temp=path+".part";
  HalFile f;
  if (!Storage.openFileForWrite("STORE",temp,f)) { error="Не удалось создать файл на SD-карте."; return false; }
  Hash hash; size_t total=0;
  enum class Failure { None, Size, Hash, Write, Cancelled };
  Failure failure=Failure::None;
  const bool ok=HttpDownloader::fetchUrlVerified(game.url,[&](const uint8_t* b,size_t n) {
    if (n>game.bytes-total) { failure=Failure::Size; return false; }
    if (!hash.update(b,n)) { failure=Failure::Hash; return false; }
    if (f.write(b,n)!=n) { failure=Failure::Write; return false; }
    // Header is checked after writing: a network chunk can be shorter than it.
    total+=n;
    if (progress && !progress(total,game.bytes)) { failure=Failure::Cancelled; return false; }
    return true;
  });
  f.flush(); const bool closed=f.close();
  const auto digest=hash.finish();
  bool header=false;
  { HalFile check; std::array<uint8_t,76> b{};
    header=Storage.openFileForRead("STORE",temp,check) && check.read(b.data(),std::min(b.size(),total))==int(std::min(b.size(),total)) &&
      validPackageHeader(game,b.data(),std::min(b.size(),total),total); }
  if (!ok || !closed || total!=game.bytes || digest!=game.sha256 || !header) {
    LOG_ERR("STORE", "Package check failed: id=%s version=%s transfer=%d failure=%d close=%d bytes=%zu/%zu header=%d hash=%d",
            game.id.c_str(),game.version.c_str(),int(ok),int(failure),int(closed),total,game.bytes,int(header),int(digest==game.sha256));
    LOG_ERR("STORE", "Package digest expected=%s received=%s",game.sha256.c_str(),digest.c_str());
    Storage.remove(temp.c_str());
    if (failure==Failure::Cancelled) error="Загрузка отменена.";
    else if (failure==Failure::Write || !closed) error="Не удалось записать игру на SD-карту.";
    else if (failure==Failure::Size) error="Размер файла изменился. Обновите каталог и повторите загрузку.";
    else if (failure==Failure::Hash || digest.empty()) error="Не удалось вычислить контрольную сумму файла.";
    else if (!ok) error="Не удалось завершить загрузку. Проверьте Wi-Fi и повторите попытку.";
    else if (total!=game.bytes) error="Файл загружен не полностью. Повторите загрузку.";
    else if (digest!=game.sha256) error="Контрольная сумма не совпала. Обновите каталог и повторите загрузку.";
    else error="Формат файла игры не поддерживается.";
    return false;
  }
  if (!commitPackage(game,temp)) { Storage.remove(temp.c_str()); error="Не удалось установить игру на SD-карту."; return false; }
  return true;
}
bool uninstall(const Game& game,std::string& error,bool deleteSaves) {
  const auto path=packagePath(game);
  if (path.empty()) { error="Некорректный пакет."; return false; }
  for (const auto& file : {path+".bak",path+".part",path,path+".meta",path+".meta.bak",path+".meta.part"}) {
    if (Storage.exists(file.c_str()) && !Storage.remove(file.c_str())) { error="Не удалось удалить файл игры."; return false; }
  }
  if(deleteSaves){
    if(game.runtime=="lua"){
      if(!removeSaveTree("/games/apps/saves/"+game.id)){error="Игра удалена, но не удалось удалить все сохранения.";return false;}
      for(const auto& key:paperio_apps::legacyGameSaves(game.id))for(const char* suffix:{".bin",".bin.bak",".bin.tmp"}){
        const auto legacy=std::string("/.crosspoint/")+key.first+suffix;
        if(Storage.exists(legacy.c_str()) && !Storage.remove(legacy.c_str())){error="Не удалось удалить старое сохранение игры.";return false;}
      }
      if(game.id=="delve"){
        Preferences prefs;
        if(!prefs.begin("delve-ui",false)){error="Игра удалена, но не удалось удалить старую настройку масштаба.";return false;}
        const bool cleared=!prefs.isKey("scale") || prefs.remove("scale");prefs.end();
        if(!cleared){error="Игра удалена, но не удалось удалить старую настройку масштаба.";return false;}
      }
    } else {
      const auto base="/games/textadv/saves/"+game.id+".save";
      for (unsigned id=0; id<=textadv_save::MaxSlots; ++id) {
        if (!textadv_save::removeSlot(base,id)) { error="Не удалось удалить сохранение."; return false; }
      }
      for(const char* suffix:{".save",".save.bak",".save.tmp"}){
        const auto save="/games/textadv/saves/"+game.id+suffix;
        if(Storage.exists(save.c_str()) && !Storage.remove(save.c_str())){error="Не удалось удалить сохранение.";return false;}
      }
    }
  }
  return true;
}
} // namespace game_store
#endif
