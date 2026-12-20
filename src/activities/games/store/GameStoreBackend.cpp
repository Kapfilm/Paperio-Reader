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
  dir.rewindDirectory();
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

namespace {
constexpr const char* Inbox="/games/install";
bool endsWith(const std::string& s,const std::string& suffix){
  return s.size()>=suffix.size() && s.compare(s.size()-suffix.size(),suffix.size(),suffix)==0;
}
bool safeLeaf(const std::string& leaf){
  return !leaf.empty() && leaf.size()<159 && leaf[0]!='.' &&
    leaf.find_first_of("/\\:")==std::string::npos && leaf.find('\0')==std::string::npos;
}
void setPackageUrl(Game& g){
  // Receipts use the existing canonical package path. SD copies never fetch it.
  g.url=std::string(PackagePrefix)+g.id+(g.runtime=="lua"?".pga":".pgt");
}

// Stream the locale through a narrow JSON filter. PGT translations can be
// over a megabyte, so never retain the full payload while browsing the SD.
struct SDReader {
  HalFile& file;
  Hash& hash;
  size_t remaining;
  std::array<uint8_t,1024> buffer{};
  size_t pos=0,end=0;
  size_t unread() const {return remaining+(end-pos);}
  int read(){
    if(pos==end){
      if(!remaining)return -1;
      end=std::min(remaining,buffer.size());
      if(file.read(buffer.data(),end)!=int(end) || !hash.update(buffer.data(),end))return -1;
      remaining-=end;pos=0;
    }
    return buffer[pos++];
  }
  size_t readBytes(char* out,size_t n){
    size_t i=0;
    while(i<n){const int c=read();if(c<0)break;out[i++]=char(c);}
    return i;
  }
};

// Validate PGT2 without allocating pictures or skipping any bytes of the hash.
bool inspectArt(SDReader& reader) {
  char magic[4];
  if(reader.readBytes(magic,4)!=4 || std::memcmp(magic,"ART1",4))return false;
  auto readUint32LE=[&](uint32_t& value){
    uint8_t b[4];
    if(reader.readBytes(reinterpret_cast<char*>(b),4)!=4)return false;
    value=little32(b);
    return true;
  };
  uint32_t count;
  if(!readUint32LE(count) || count==0 || count>32)return false;
  struct Entry { uint32_t bytes,crc; };
  std::array<Entry,32> art{};
  size_t expected=0;
  for(unsigned i=0;i<count;++i){
    uint32_t kind,trigger;
    if(!readUint32LE(kind) || kind>3 || !readUint32LE(trigger) || !readUint32LE(art[i].crc))return false;
    art[i].bytes=(kind==0 || kind==3)?48000:14112;
    expected+=art[i].bytes;
  }
  if(reader.unread()!=expected)return false;
  for(unsigned i=0;i<count;++i){
    uint32_t crc=0xffffffffu;
    for(unsigned n=0;n<art[i].bytes;++n){
      int c=reader.read();
      if(c<0)return false;
      crc^=uint32_t(c);
      for(int bit=0;bit<8;++bit)crc=(crc>>1)^((crc&1)?0xedb88320u:0u);
    }
    if(~crc!=art[i].crc)return false;
  }
  return true;
}

bool inspectSD(HalFile& f,const std::string& leaf,Game& game,std::string& reason){
  reason="Имя или размер файла";
  if(!safeLeaf(leaf))return false;
  const bool lua=endsWith(leaf,".pga");
  if(!lua && !endsWith(leaf,".pgt"))return false;
  game.runtime=lua?"lua":"zmachine";
  game.bytes=f.size();
  if(game.bytes<64 || game.bytes>MaxPackageBytes)return false;
  Hash hash;
  SDReader reader{f,hash,game.bytes};
  std::array<uint8_t,76> header{};
  const size_t n=lua?16:76;
  reason="Заголовок пакета";
  if(reader.readBytes(reinterpret_cast<char*>(header.data()),n)!=n ||
     !validPackageHeader(game,header.data(),n,game.bytes))return false;
  const size_t start=lua?16+little32(header.data()+8):12+little32(header.data()+4);
  for(size_t i=n;i<start;++i)if(reader.read()<0)return false;
  JsonDocument filter,doc;
  filter["language"]=true;
  if(lua){
    for(auto k:{"api","runtime","entry","id","title","version","description"})filter[k]=true;
  }else filter["schema"]=true;
  auto status=deserializeJson(doc,reader,DeserializationOption::Filter(filter),DeserializationOption::NestingLimit(16));
  if(status){reason=std::string("Описание пакета, ")+status.c_str()+" ("+std::to_string(game.bytes-reader.unread())+")";return false;}
  reason="Границы описания";
  const bool illustrated=!lua && header[3]=='2';
  const size_t trailer=illustrated?game.bytes-start-little32(header.data()+8):0;
  if(reader.unread()<trailer)return false;
  while(reader.unread()>trailer){
    const int ch=reader.read();
    if(ch!=' ' && ch!='\t' && ch!='\r' && ch!='\n')return false;
  }
  if(illustrated && !inspectArt(reader)){reason="Ошибка иллюстраций";return false;}
  reason="Данные игры";
  game.sha256=hash.finish();
  game.language=doc["language"].as<std::string>();
  if(lua){
    if(doc["api"]!=1 || doc["runtime"]!="lua" || doc["entry"]!="main.lua")return false;
    for(auto k:{"id","title","version"})if(!doc[k].is<const char*>())return false;
    game.id=doc["id"].as<std::string>();
    game.title=doc["title"].as<std::string>();
    game.version=doc["version"].as<std::string>();
    if(doc["description"].is<const char*>())game.description=doc["description"].as<std::string>();
  }else{
    if(doc["schema"]!=1)return false;
    // PGT has no version field. Accept the store's id-version.pgt filenames.
    game.id=leaf.substr(0,leaf.size()-4);
    game.version="SD";
    const auto dash=game.id.rfind('-');
    int ignored=0;
    if(dash!=std::string::npos && compareNumericVersions(game.id.substr(dash+1),"0",ignored)){
      game.version=game.id.substr(dash+1);game.id.resize(dash);
    }
    const auto story=[&](unsigned release,const char* serial){
      return unsigned(header[14])*256+header[15]==release && !std::memcmp(header.data()+30,serial,6);
    };
    if(story(37,"851003")){game.id="planetfall-"+game.language;game.title="Planetfall";}
    else if(story(119,"880429")){game.id="zork1-"+game.language;game.title="Зорк I";}
    else if(story(63,"860811")){game.id="zork2-"+game.language;game.title="Зорк II";}
    else if(story(25,"860811")){game.id="zork3-"+game.language;game.title="Zork III";}
    else game.title=game.id;
    game.description="Текстовое приключение";
  }
  game.sdFile=std::string(Inbox)+"/"+leaf;
  setPackageUrl(game);
  reason="Параметры игры "+game.id;
  return validGame(game);
}
}
bool scanSD(std::vector<Game>& games,std::string& error){
  games.clear();error.clear();
  if(!Storage.ensureDirectoryExists(Inbox)){error="Не удалось открыть /games/install.";return false;}
  HalFile dir=Storage.open(Inbox);
  if(!dir || !dir.isDirectory()){error="Не удалось прочитать /games/install.";return false;}
  dir.rewindDirectory();
  for(HalFile entry=dir.openNextFile();entry;entry=dir.openNextFile()){
    char name[160]={};entry.getName(name,sizeof(name));
    const bool directory=entry.isDirectory();
    entry.close();
    if(directory || name[0]=='.')continue;
    if(!name[0]){error="Не удалось прочитать имя файла.";continue;}
    if(!safeLeaf(name) || (!endsWith(name,".pgt") && !endsWith(name,".pga")))continue;
    HalFile file;
    Game game;
    std::string reason="Ошибка открытия";
    if(Storage.openFileForRead("STORE",std::string(Inbox)+"/"+name,file) && inspectSD(file,name,game,reason)){
      games.push_back(std::move(game));
    }else if(error.empty())error=std::string(name)+". "+reason;
    if(file)file.close();
    if(games.size()>=32)break;
  }
  if(!games.empty())error.clear();
  std::sort(games.begin(),games.end(),[](const Game& a,const Game& b){return a.sdFile<b.sdFile;});
  return true;
}

bool installSD(const Game& game,std::string& error,const Progress& progress){
  error.clear();
  const auto path=packagePath(game),prefix=std::string(Inbox)+"/";
  if(path.empty() || game.sdFile.find(prefix)!=0 || !safeLeaf(game.sdFile.substr(prefix.size())) ||
     !endsWith(game.sdFile,game.runtime=="lua"?".pga":".pgt")){
    error="Некорректный пакет.";return false;
  }
  HalFile src,dst;
  if(!Storage.openFileForRead("STORE",game.sdFile,src) || src.size()!=game.bytes){
    error="Файл изменился. Откройте список заново.";return false;
  }
  if(!ensureDirectory(&game) || Storage.sdFreeBytes()<game.bytes+65536){
    error="Недостаточно места на SD-карте.";return false;
  }
  if(!recoverPackage(game)){error="Не удалось восстановить установленную игру.";return false;}
  const auto temp=path+".part";
  if(!Storage.openFileForWrite("STORE",temp,dst)){error="Не удалось создать файл.";return false;}
  std::array<uint8_t,1024> buf{};
  for(size_t total=0;total<game.bytes;){
    const auto n=std::min(buf.size(),game.bytes-total);
    if(src.read(buf.data(),n)!=int(n) || dst.write(buf.data(),n)!=n){error="Ошибка копирования.";break;}
    total+=n;
    if(progress && !progress(total,game.bytes)){error="Установка отменена.";break;}
  }
  src.close();dst.flush();
  if(!dst.close() || !error.empty() || !matches(temp,game) || !commitPackage(game,temp)){
    Storage.remove(temp.c_str());
    if(error.empty())error="Не удалось проверить или установить пакет.";
    return false;
  }
  return true;
}

void appendLocalInstalled(std::vector<Game>& games){
  auto add=[&](Game& g){
    if(games.size()<64 && std::none_of(games.begin(),games.end(),[&](const Game& other){return other.id==g.id;})
       && installed(g))games.push_back(std::move(g));
  };
  for(const char* root:{Directory,"/games/apps"}){
    HalFile dir=Storage.open(root);
    if(!dir || !dir.isDirectory())continue;
    dir.rewindDirectory();
  for(HalFile entry=dir.openNextFile();entry;entry=dir.openNextFile()){
      char name[160]={};entry.getName(name,sizeof(name));entry.close();
      const std::string leaf=name;
      if(!safeLeaf(leaf) || (!endsWith(leaf,".meta") && !endsWith(leaf,".meta.bak")))continue;
      const auto path=std::string(root)+"/"+leaf;
      Game g;
      if(readReceipt(path,g) && (path==packagePath(g)+".meta" || path==packagePath(g)+".meta.bak"))add(g);
    }
  }
  // The first private build installed this exact package without a receipt.
  Game pf;
  pf.id="planetfall-ru";pf.title="Planetfall";pf.description="Космическое приключение";
  pf.language="ru";pf.version="SD";pf.bytes=357190;
  pf.sha256="e5e6a9e32955a95de0b241255419b0139feff2e45ebb0611173b5e04d91ea59e";
  setPackageUrl(pf);
  if(headerMatches(packagePath(pf),pf,pf.bytes))add(pf);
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
