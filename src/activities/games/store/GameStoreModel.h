#pragma once
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace game_store {
inline constexpr const char* CatalogUrl = "https://raw.githubusercontent.com/Kapfilm/Paperio-Reader/game-store/game-store/catalog.json";
inline constexpr const char* PackagePrefix = "https://raw.githubusercontent.com/Kapfilm/Paperio-Reader/game-store/game-store/packages/";
inline constexpr size_t MaxCatalogBytes = 32768;
inline constexpr size_t MaxPackageBytes = 2 * 1024 * 1024;
struct Game {
  std::string id, title, description, version, language, sha256, url;
  size_t bytes = 0;
};
inline bool validId(const std::string& id) {
  if (id.empty() || id.size() > 40) return false;
  for (char c : id) if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '-') return false;
  return id.front() != '-' && id.back() != '-';
}
inline bool validGame(const Game& g) {
  if (!validId(g.id) || g.title.empty() || g.title.size() > 160 || g.description.size() > 768 ||
      g.version.empty() || g.version.size() > 32 || (g.language != "en" && g.language != "ru") ||
      g.bytes < 64 || g.bytes > MaxPackageBytes || g.sha256.size() != 64) return false;
  for (char c : g.sha256) if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f')) return false;
  for (const auto* text : {&g.id,&g.title,&g.description,&g.version,&g.language,&g.sha256,&g.url}) {
    if (text->find('\0') != std::string::npos) return false;
  }
  const std::string expected = std::string(PackagePrefix) + g.id + ".pgt";
  // Packages are fixed-path data files, never arbitrary URLs or executable plugins.
  return g.url == expected;
}
inline bool validCatalog(const std::vector<Game>& games) {
  if (games.size() > 32) return false;
  std::set<std::string> ids;
  for (const auto& g : games) if (!validGame(g) || !ids.insert(g.id).second) return false;
  return true;
}
inline std::string packagePath(const Game& g) {
  return validGame(g) ? "/games/textadv/" + g.id + ".pgt" : std::string();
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
  if (count < 76 || b[0]!='P' || b[1]!='G' || b[2]!='T' || b[3]!='1') return false;
  const size_t story=little32(b+4), locale=little32(b+8);
  if (story<64 || story>524288 || locale<2 || locale>1024*1024 || total!=12+story+locale) return false;
  return validStoryHeader(b+12,count-12,story);
}
} // namespace game_store
