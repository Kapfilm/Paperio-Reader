#pragma once

#include "TextAdventureSaveFiles.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace textadv_save {
inline constexpr unsigned MaxSlots = 20;
inline constexpr size_t MaxNameBytes = 160;
struct Slot {
  unsigned id = 0;
  std::string name;
  uint64_t timestamp = 0;
  bool legacy = false;
};

inline std::string slotPath(const std::string& automaticPath, unsigned id) {
  if (automaticPath.empty() || id > MaxSlots) return {};
  if (!id) return path(automaticPath, true);
  return automaticPath + ".slot" + (id < 10 ? "0" : "") + std::to_string(id);
}
inline std::array<std::string, 3> slotCandidates(const std::string& automaticPath, unsigned id) {
  const auto primary = slotPath(automaticPath, id);
  return {primary, primary.empty() ? "" : primary + ".bak", primary.empty() ? "" : primary + ".tmp"};
}

namespace slot_detail {
inline constexpr size_t HeaderBytes = 30;
inline constexpr uint32_t HashStart = 2166136261u;
inline uint32_t hash(const uint8_t* data, size_t size, uint32_t value = HashStart) {
  for (size_t i = 0; i < size; ++i) value = (value ^ data[i]) * 16777619u;
  return value;
}
inline uint64_t number(const uint8_t* data, size_t count) {
  uint64_t result = 0;
  for (size_t i = 0; i < count; ++i) result |= uint64_t(data[i]) << (8 * i);
  return result;
}
inline void put(uint8_t* data, uint64_t value, size_t count) {
  for (size_t i = 0; i < count; ++i) data[i] = uint8_t(value >> (8 * i));
}
// Names are display-only, never filenames. Reject control characters and
// malformed UTF-8 so a corrupt SD entry cannot break the menu or keyboard.
inline bool validName(const std::string& name) {
  if (name.empty() || name.size() > MaxNameBytes) return false;
  bool meaningful = false;
  for (size_t i = 0; i < name.size();) {
    const auto first = static_cast<uint8_t>(name[i++]);
    if (first < 0x20 || first == 0x7f) return false;
    if (first < 0x80) { meaningful |= first != ' '; continue; }
    meaningful = true;
    unsigned count = 0;
    uint32_t cp = 0, minimum = 0;
    if (first >= 0xc2 && first <= 0xdf) { count = 1; cp = first & 31; minimum = 0x80; }
    else if (first >= 0xe0 && first <= 0xef) { count = 2; cp = first & 15; minimum = 0x800; }
    else if (first >= 0xf0 && first <= 0xf4) { count = 3; cp = first & 7; minimum = 0x10000; }
    else return false;
    if (i + count > name.size()) return false;
    for (unsigned n = 0; n < count; ++n) {
      const auto c = static_cast<uint8_t>(name[i++]);
      if ((c & 0xc0) != 0x80) return false;
      cp = (cp << 6) | (c & 63);
    }
    if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
  }
  return meaningful;
}
struct Metadata { Slot slot; uint32_t bytes = 0, checksum = 0; };
inline bool metadata(HalFile& file, unsigned id, size_t limit, Metadata& result) {
  std::array<uint8_t, HeaderBytes> header{};
  if (!file || file.isDirectory() || file.size() < HeaderBytes + 1 ||
      file.read(header.data(), header.size()) != int(header.size())) return false;
  if (header[0] != 'P' || header[1] != 'T' || header[2] != 'S' || header[3] != 'L' ||
      header[4] != 1 || header[5] != id || header[6] || header[7]) return false;
  const auto nameBytes = number(header.data() + 16, 2);
  const auto payloadBytes = number(header.data() + 18, 4);
  if (!nameBytes || nameBytes > MaxNameBytes || !payloadBytes || payloadBytes > limit ||
      uint64_t(file.size()) != HeaderBytes + nameBytes + payloadBytes) return false;
  std::string name(size_t(nameBytes), '\0');
  if (file.read(&name[0], name.size()) != int(name.size()) || !validName(name)) return false;
  auto checksum = hash(header.data(), 26);
  checksum = hash(reinterpret_cast<const uint8_t*>(name.data()), name.size(), checksum);
  if (checksum != number(header.data() + 26, 4)) return false;
  result.slot = {id, std::move(name), number(header.data() + 8, 8), false};
  result.bytes = uint32_t(payloadBytes);
  result.checksum = uint32_t(number(header.data() + 22, 4));
  return true; // file cursor now points to the original PTAS payload.
}
template<class Bytes> bool validPayload(const Bytes& bytes) {
  if (bytes.size() < 21 || bytes[0] != 'P' || bytes[1] != 'T' || bytes[2] != 'A' || bytes[3] != 'S' ||
      (bytes[4] != 1 && bytes[4] != 2)) return false;
  const size_t header = bytes[4] == 2 ? 21 : 17;
  if (bytes.size() < header + 4) return false;
  const auto state = number(bytes.data() + 5, 4), transcript = number(bytes.data() + 9, 4);
  const auto command = number(bytes.data() + 13, 4), map = bytes[4] == 2 ? number(bytes.data() + 17, 4) : 0;
  if (!state || transcript > 1024 * 1024 || command > 160 || header + state + transcript + command + map + 4 != bytes.size()) return false;
  return number(bytes.data() + bytes.size() - 4, 4) == hash(bytes.data(), bytes.size() - 4);
}
inline bool legacyMetadata(HalFile& file, size_t limit) {
  std::array<uint8_t, 21> header{};
  if (!file || file.isDirectory() || file.size() < 21 || file.size() > limit ||
      file.read(header.data(), 17) != 17 || header[0] != 'P' || header[1] != 'T' || header[2] != 'A' ||
      header[3] != 'S' || (header[4] != 1 && header[4] != 2)) return false;
  const size_t headerBytes = header[4] == 2 ? 21 : 17;
  if (headerBytes == 21 && file.read(header.data() + 17, 4) != 4) return false;
  const auto state = number(header.data() + 5, 4), transcript = number(header.data() + 9, 4);
  const auto command = number(header.data() + 13, 4), map = headerBytes == 21 ? number(header.data() + 17, 4) : 0;
  return state && transcript <= limit && command <= 160 && headerBytes + state + transcript + command + map + 4 == file.size();
}
inline bool commit(const std::array<std::string, 3>& paths) {
  if (Storage.exists(paths[0].c_str())) {
    if (Storage.exists(paths[1].c_str()) && !Storage.remove(paths[1].c_str())) return false;
    if (!Storage.rename(paths[0].c_str(), paths[1].c_str())) return false;
  }
  if (!Storage.rename(paths[2].c_str(), paths[0].c_str())) {
    if (!Storage.exists(paths[0].c_str()) && Storage.exists(paths[1].c_str()))
      Storage.rename(paths[1].c_str(), paths[0].c_str());
    return false;
  }
  return true;
}
} // namespace slot_detail

// Listing reads only the bounded metadata, never twenty full VM snapshots.
// Payload corruption is detected by readSlot, which can recover the backup.
inline std::vector<Slot> slots(const std::string& automaticPath, size_t limit = 1024 * 1024) {
  std::vector<Slot> result;
  if (automaticPath.empty() || !limit) return result;
  for (unsigned id = 1; id <= MaxSlots; ++id) {
    for (const auto& candidate : slotCandidates(automaticPath, id)) {
      HalFile file; slot_detail::Metadata meta;
      if (Storage.openFileForRead("TEXTADV", candidate.c_str(), file) && slot_detail::metadata(file, id, limit, meta)) {
        result.push_back(std::move(meta.slot));
        break;
      }
    }
  }
  std::stable_sort(result.begin(), result.end(), [](const Slot& a, const Slot& b) {
    return a.timestamp != b.timestamp ? a.timestamp > b.timestamp : a.id < b.id;
  });
  for (const auto& candidate : slotCandidates(automaticPath, 0)) {
    HalFile file;
    if (Storage.openFileForRead("TEXTADV", candidate.c_str(), file) && slot_detail::legacyMetadata(file, limit)) {
      result.push_back({0, "Прежнее сохранение", 0, true});
      break;
    }
  }
  return result;
}

template<class Bytes> bool readSlot(const std::string& automaticPath, unsigned id, Bytes& bytes,
                                    size_t limit, Slot* actual = nullptr) {
  if (automaticPath.empty() || id > MaxSlots || !limit) return false;
  for (const auto& candidate : slotCandidates(automaticPath, id)) {
    Bytes next;
    if (!id) {
      if (!read(candidate, next, limit) || !slot_detail::validPayload(next)) continue;
      bytes = std::move(next);
      if (actual) *actual = {0, "Прежнее сохранение", 0, true};
      return true;
    }
    HalFile file; slot_detail::Metadata meta;
    if (!Storage.openFileForRead("TEXTADV", candidate.c_str(), file) || !slot_detail::metadata(file, id, limit, meta)) continue;
    next.resize(meta.bytes);
    if (file.read(next.data(), next.size()) != int(next.size()) || slot_detail::hash(next.data(), next.size()) != meta.checksum ||
        !slot_detail::validPayload(next)) continue;
    bytes = std::move(next);
    if (actual) *actual = std::move(meta.slot);
    return true;
  }
  return false;
}

// A single envelope commits name/date and payload together. Bytes retains the
// caller's allocator (PSRAM on Classic); verification uses a 512-byte buffer.
template<class Bytes> bool writeSlot(const std::string& automaticPath, unsigned id, const std::string& name,
                                     uint64_t timestamp, const Bytes& bytes, size_t limit) {
  if (!id || id > MaxSlots || automaticPath.empty() || !slot_detail::validName(name) || bytes.empty() ||
      bytes.size() > limit || bytes.size() > std::numeric_limits<uint32_t>::max() || !slot_detail::validPayload(bytes) ||
      !Storage.ensureDirectoryExists("/games/textadv/saves")) return false;
  const auto paths = slotCandidates(automaticPath, id);
  std::array<uint8_t, slot_detail::HeaderBytes> header{};
  header[0] = 'P'; header[1] = 'T'; header[2] = 'S'; header[3] = 'L'; header[4] = 1; header[5] = uint8_t(id);
  slot_detail::put(header.data() + 8, timestamp, 8);
  slot_detail::put(header.data() + 16, name.size(), 2);
  slot_detail::put(header.data() + 18, bytes.size(), 4);
  slot_detail::put(header.data() + 22, slot_detail::hash(bytes.data(), bytes.size()), 4);
  auto checksum = slot_detail::hash(header.data(), 26);
  checksum = slot_detail::hash(reinterpret_cast<const uint8_t*>(name.data()), name.size(), checksum);
  slot_detail::put(header.data() + 26, checksum, 4);
  HalFile file;
  if (!Storage.openFileForWrite("TEXTADV", paths[2].c_str(), file)) return false;
  const bool written = file.write(header.data(), header.size()) == header.size() &&
                       file.write(name.data(), name.size()) == name.size() &&
                       file.write(bytes.data(), bytes.size()) == bytes.size();
  file.flush(); const bool closed = file.close();
  if (!written || !closed) return false;
  HalFile verify; slot_detail::Metadata meta;
  if (!Storage.openFileForRead("TEXTADV", paths[2].c_str(), verify) ||
      !slot_detail::metadata(verify, id, limit, meta) || meta.bytes != bytes.size() ||
      meta.slot.name != name || meta.slot.timestamp != timestamp) return false;
  std::array<uint8_t, 512> chunk{};
  for (size_t offset = 0; offset < bytes.size();) {
    const size_t count = std::min(chunk.size(), bytes.size() - offset);
    if (verify.read(chunk.data(), count) != int(count) ||
        !std::equal(chunk.begin(), chunk.begin() + count, bytes.begin() + offset)) return false;
    offset += count;
  }
  return slot_detail::commit(paths);
}

inline bool removeSlot(const std::string& automaticPath, unsigned id) {
  if (automaticPath.empty() || id > MaxSlots) return false;
  bool success = true;
  for (const auto& candidate : slotCandidates(automaticPath, id))
    if (Storage.exists(candidate.c_str()) && !Storage.remove(candidate.c_str())) success = false;
  return success;
}
} // namespace textadv_save
