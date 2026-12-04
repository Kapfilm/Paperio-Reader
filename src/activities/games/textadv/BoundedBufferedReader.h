#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace textadv {
// ArduinoJson consumes most input one byte at a time. Buffer SD reads while
// retaining the package section boundary; no bytes from the next section are read.
template<class Source, size_t BufferSize = 1024> class BoundedBufferedReader {
 public:
  static_assert(BufferSize > 0, "Reader buffer must not be empty");
  BoundedBufferedReader(Source& source, size_t limit) : source_(source), remaining_(limit) {}

  size_t remaining() const { return remaining_; }
  size_t readCalls() const { return readCalls_; }

  int read() {
    if (position_ == buffered_ && !refill()) return -1;
    --remaining_;
    return buffer_[position_++];
  }

  size_t readBytes(char* destination, size_t count) {
    const size_t wanted = std::min(count, remaining_);
    size_t copied = 0;
    while (copied < wanted) {
      if (position_ == buffered_ && !refill()) break;
      const size_t chunk = std::min(wanted - copied, buffered_ - position_);
      std::memcpy(destination + copied, buffer_.data() + position_, chunk);
      position_ += chunk;
      remaining_ -= chunk;
      copied += chunk;
    }
    return copied;
  }

 private:
  bool refill() {
    if (!remaining_ || exhausted_) return false;
    const size_t requested = std::min(BufferSize, remaining_);
    ++readCalls_;
    const auto got = source_.read(buffer_.data(), requested);
    if (got <= 0 || static_cast<size_t>(got) > requested) {
      exhausted_ = true;
      return false;
    }
    position_ = 0;
    buffered_ = static_cast<size_t>(got);
    return true;
  }

  Source& source_;
  size_t remaining_;
  std::array<uint8_t, BufferSize> buffer_{};
  size_t position_ = 0;
  size_t buffered_ = 0;
  size_t readCalls_ = 0;
  bool exhausted_ = false;
};
}  // namespace textadv
