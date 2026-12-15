#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

namespace textadv_ui::sleepview {
struct Snapshot {
  size_t transcriptBytes = 0, replyStart = 0;
  int page = 0;
  uint32_t hash = 0;
};
inline uint32_t transcriptHash(const std::string& transcript) {
  uint32_t result = 2166136261u;
  for (unsigned char byte : transcript) { result ^= byte; result *= 16777619u; }
  return result;
}
inline bool validPosition(const std::string& transcript, size_t replyStart, int page) {
  return replyStart <= transcript.size() && page >= 0 && size_t(page) <= transcript.size() &&
      (replyStart == transcript.size() || (static_cast<unsigned char>(transcript[replyStart]) & 0xc0) != 0x80);
}
// ASCII fields survive the SD app-state JSON without binary/NUL conversion.
// Length and content hash bind this view to the exact restored autosave.
inline std::string encode(const std::string& transcript, size_t replyStart, int page) {
  if (!validPosition(transcript, replyStart, page)) return {};
  return "TAV1:" + std::to_string(transcript.size()) + ":" + std::to_string(transcriptHash(transcript)) +
      ":" + std::to_string(replyStart) + ":" + std::to_string(page);
}
inline bool decode(const std::string& payload, const std::string& transcript, size_t& replyStart, int& page) {
  if (payload.size() > 128 || payload.rfind("TAV1:", 0) != 0) return false;
  size_t at = 5;
  const auto number = [&](uint64_t maximum, uint64_t& value, bool last) {
    const size_t begin = at;
    value = 0;
    while (at < payload.size() && payload[at] >= '0' && payload[at] <= '9') {
      const unsigned digit = unsigned(payload[at++] - '0');
      if (value > maximum / 10 || (value == maximum / 10 && digit > maximum % 10)) return false;
      value = value * 10 + digit;
    }
    if (at == begin) return false;
    if (last) return at == payload.size();
    if (at == payload.size() || payload[at++] != ':') return false;
    return true;
  };
  uint64_t bytes = 0, hash = 0, anchor = 0, selected = 0;
  if (!number(std::numeric_limits<size_t>::max(), bytes, false) ||
      !number(std::numeric_limits<uint32_t>::max(), hash, false) ||
      !number(std::numeric_limits<size_t>::max(), anchor, false) ||
      !number(std::numeric_limits<int>::max(), selected, true) ||
      bytes != transcript.size() || hash != transcriptHash(transcript) ||
      !validPosition(transcript, size_t(anchor), int(selected))) return false;
  replyStart = size_t(anchor); page = int(selected);
  return true;
}
}  // namespace textadv_ui::sleepview
