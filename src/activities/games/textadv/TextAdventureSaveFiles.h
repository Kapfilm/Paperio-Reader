#pragma once

#include <HalStorage.h>
#include <array>
#include <string>

namespace textadv_save {
// Automatic continuation and a deliberately saved checkpoint must never share
// primary, backup or temporary files. Old .save files remain automatic saves.
inline std::string path(const std::string& automaticPath, bool manual) {
  return manual ? automaticPath + ".checkpoint" : automaticPath;
}

inline std::array<std::string, 3> candidates(const std::string& automaticPath, bool manual) {
  const auto primary = path(automaticPath, manual);
  return {primary, primary + ".bak", primary + ".tmp"};
}

template<class Bytes> bool read(const std::string& path, Bytes& bytes, size_t limit) {
  HalFile file;
  if (!Storage.openFileForRead("TEXTADV", path.c_str(), file) || file.size() < 1 || file.size() > limit) return false;
  bytes.resize(static_cast<size_t>(file.size()));
  return file.read(bytes.data(), bytes.size()) == static_cast<int>(bytes.size());
}

template<class Bytes> bool write(const std::string& automaticPath, bool manual, const Bytes& bytes, size_t limit) {
  const auto paths = candidates(automaticPath, manual);
  const auto& primary = paths[0];
  const auto& backup = paths[1];
  const auto& temporary = paths[2];
  if (automaticPath.empty() || bytes.empty() || bytes.size() > limit ||
      !Storage.ensureDirectoryExists("/games/textadv/saves")) return false;
  HalFile file;
  if (!Storage.openFileForWrite("TEXTADV", temporary.c_str(), file)) return false;
  const bool written = file.write(bytes.data(), bytes.size()) == bytes.size();
  file.flush();
  const bool closed = file.close();
  Bytes verify;
  if (!written || !closed || !read(temporary, verify, limit) || verify != bytes) return false;
  if (Storage.exists(primary.c_str())) {
    if (Storage.exists(backup.c_str()) && !Storage.remove(backup.c_str())) return false;
    if (!Storage.rename(primary.c_str(), backup.c_str())) return false;
  }
  if (!Storage.rename(temporary.c_str(), primary.c_str())) {
    if (!Storage.exists(primary.c_str()) && Storage.exists(backup.c_str()))
      Storage.rename(backup.c_str(), primary.c_str());
    return false;
  }
  return true;
}
}  // namespace textadv_save
