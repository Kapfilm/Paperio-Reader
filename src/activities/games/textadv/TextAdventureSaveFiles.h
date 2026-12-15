#pragma once

#include <HalStorage.h>
#include <algorithm>
#include <array>
#include <cstdint>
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

// A bad or empty continuation file is still evidence of an existing game.
// Callers must not silently start and overwrite it when restoration fails.
inline bool automaticExists(const std::string& automaticPath) {
  if (automaticPath.empty()) return false;
  for (const auto& candidate : candidates(automaticPath, false))
    if (Storage.exists(candidate.c_str())) return true;
  return false;
}

// Keep the newest complete lines when possible, without splitting UTF-8 or
// leaving the reply anchor pointing beyond the retained journal.
inline void trimTranscript(std::string& transcript, size_t& replyStart, size_t limit) {
  replyStart = std::min(replyStart, transcript.size());
  if (transcript.size() <= limit) return;
  size_t erase = transcript.size() - limit;
  const auto newline = transcript.find('\n', erase);
  if (newline != std::string::npos) erase = newline + 1;
  while (erase < transcript.size() && (static_cast<uint8_t>(transcript[erase]) & 0xc0) == 0x80) ++erase;
  transcript.erase(0, erase);
  replyStart = replyStart > erase ? replyStart - erase : 0;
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
