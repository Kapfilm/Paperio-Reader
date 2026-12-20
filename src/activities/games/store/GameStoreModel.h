#pragma once
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace game_store {
inline constexpr const char* CatalogUrl = "https://raw.githubusercontent.com/Kapfilm/Paperio-Reader/game-store/game-store/catalog-apps-v8.json";
inline constexpr const char* PackagePrefix = "https://raw.githubusercontent.com/Kapfilm/Paperio-Reader/game-store/game-store/packages/";
inline constexpr size_t MaxCatalogBytes = 32768;
inline constexpr size_t MaxPackageBytes = 2 * 1024 * 1024;
struct Game {
  std::string id, title, description, version, language, sha256, url;
  size_t bytes = 0;
  std::string runtime = "zmachine";
  std::string sdFile{};
};
// Only plain numeric release versions have an ordering here. Keep arbitrary
// test/prerelease names compatible without guessing which suffix is newer.
inline bool compareNumericVersions(const std::string& left,const std::string& right,int& result) {
  const auto valid=[](const std::string& value){
    bool digit=false;
    for(char c:value){
      if(c>='0' && c<='9')digit=true;
      else if(c=='.' && digit)digit=false;
      else return false;
    }
    return digit;
  };
  if(!valid(left) || !valid(right))return false;
  size_t a=0,b=0;result=0;
  while(a<left.size() || b<right.size()){
    auto ae=left.find('.',a),be=right.find('.',b);
    if (ae == std::string::npos) ae = left.size();
    if (be == std::string::npos) be = right.size();
    size_t as=a,bs=b;
    while(as<ae && left[as]=='0')++as;
    while(bs<be && right[bs]=='0')++bs;
    const auto an=ae-as,bn=be-bs;
    if(an!=bn){result=an<bn?-1:1;return true;}
    if(an){const int compare=left.compare(as,an,right,bs,bn);if(compare){result=compare<0?-1:1;return true;}}
    a=ae<left.size()?ae+1:left.size();b=be<right.size()?be+1:right.size();
  }
  return true;
}
inline bool validId(const std::string& id) {
  if (id.empty() || id.size() > 40) return false;
  for (char c : id) if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '-') return false;
  return id.front() != '-' && id.back() != '-';
}
inline bool validGame(const Game& g) {
  if (!validId(g.id) || g.title.empty() || g.title.size() > 160 || g.description.size() > 768 ||
      g.version.empty() || g.version.size() > 32 || (g.language != "en" && g.language != "ru") ||
      g.bytes < 64 || g.bytes > MaxPackageBytes ||
      (g.runtime != "zmachine" && g.runtime != "lua") || (g.runtime == "lua" && g.bytes > 256*1024) || g.sha256.size() != 64) return false;
  for (char c : g.sha256) if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f')) return false;
  for (const auto* text : {&g.id,&g.title,&g.description,&g.version,&g.language,&g.sha256,&g.url,&g.runtime}) {
    if (text->find('\0') != std::string::npos) return false;
  }
  const std::string expected = std::string(PackagePrefix) + g.id + (g.runtime=="lua" ? ".pga" : ".pgt");
  // Both interpreter formats use fixed trusted paths, never arbitrary URLs.
  bool versionPath=!g.version.empty();
  for(char c:g.version)if(!((c>='0' && c<='9') || (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='.' || c=='-'))versionPath=false;
  const auto immutable=std::string(PackagePrefix)+g.id+"-"+g.version+(g.runtime=="lua"?".pga":".pgt");
  return g.url == expected || (versionPath && g.url==immutable) ||
    (g.runtime=="lua" && g.url == expected+"?sha256="+g.sha256);
}
inline bool validCatalog(const std::vector<Game>& games) {
  if (games.size() > 32) return false;
  std::set<std::string> ids;
  for (const auto& g : games) if (!validGame(g) || !ids.insert(g.id).second) return false;
  return true;
}
inline std::string packagePath(const Game& g) {
  return validGame(g) ? (g.runtime=="lua" ? "/games/apps/" : "/games/textadv/") + g.id + (g.runtime=="lua" ? ".pga" : ".pgt") : std::string();
}
inline uint32_t little32(const uint8_t* b) {
  return uint32_t(b[0]) | (uint32_t(b[1]) << 8) | (uint32_t(b[2]) << 16) | (uint32_t(b[3]) << 24);
}
inline bool validStoryHeader(const uint8_t* b, size_t count, size_t total) {
  if (count < 64 || b[0] != 3 || total < 64 || total > MaxPackageBytes) return false;
  const size_t staticBase = (size_t(b[14]) << 8) | b[15];
  const size_t highBase = (size_t(b[4]) << 8) | b[5];
  const size_t pc = (size_t(b[6]) << 8) | b[7];
  const size_t declared = ((size_t(b[26]) << 8) | b[27]) * 2;
  return staticBase >= 64 && staticBase <= total && highBase >= staticBase && highBase < total &&
         pc >= highBase && pc < total && (declared == 0 || declared == total);
}
inline bool validBundleHeader(const uint8_t* b, size_t count, size_t total) {
  if (count < 76 || b[0]!='P' || b[1]!='G' || b[2]!='T' || (b[3]!='1' && b[3]!='2')) return false;
  const size_t story=little32(b+4), locale=little32(b+8);
  if (story<64 || story>524288 || locale<2 || locale>1024*1024 || total>MaxPackageBytes) return false;
  const size_t base=12+story+locale;
  if (b[3]=='1' ? total!=base : total<base+8+12+14112) return false;
  return validStoryHeader(b+12,count-12,story);
}
inline bool validLuaBundleHeader(const uint8_t* b,size_t count,size_t total) {
  if(count<16 || b[0]!='P' || b[1]!='G' || b[2]!='A' || b[3]!='1' || little32(b+4)!=1)return false;
  const size_t source=little32(b+8),manifest=little32(b+12);
  return source>=1 && source<=128*1024 && manifest>=2 && manifest<=4096 &&
         total<=256*1024 && total==16+source+manifest;
}
inline bool validPackageHeader(const Game& g,const uint8_t* b,size_t count,size_t total) {
  return g.runtime=="lua" ? validLuaBundleHeader(b,count,total) : validBundleHeader(b,count,total);
}

} // namespace game_store
