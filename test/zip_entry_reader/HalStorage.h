#pragma once
// Real-filesystem shim for host tests that exercise ZipFile or CssParser.
// Implements FsFile on top of stdio so tests can read actual .epub files
// and write real cache files under /tmp.

#include <dirent.h>
#include <fcntl.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

// Device HalStorage.h transitively provides the Arduino core (millis, ESP);
// mirror that so TUs which only include HalStorage.h still compile.
#include "Arduino.h"
#include "Print.h"
#include "WString.h"

// Host-only I/O observability for regression tests of SD access patterns.
namespace test_file_io {
inline size_t seeks = 0;
inline size_t readCalls = 0;
inline size_t readBytes = 0;
// The SDK permits bool(defaultFile), but close(defaultFile) asserts because no
// Impl has ever been assigned. Count explicit misuse without making automatic
// destructor/open/move cleanup noisy in host tests.
inline size_t uninitializedCloseCalls = 0;
inline void resetUninitializedCloses() { uninitializedCloseCalls = 0; }
inline void resetReads() { readCalls = 0; readBytes = 0; }
inline void resetSeeks() { seeks = 0; }
}

class HalFile : public Print {
 public:
  HalFile() = default;
  ~HalFile() { closeHandles(); }

  HalFile(HalFile&& o) noexcept : initialized_(o.initialized_), fp_(o.fp_), dir_(o.dir_), path_(std::move(o.path_)) {
    o.initialized_ = false;
    o.fp_ = nullptr;
    o.dir_ = nullptr;
  }
  HalFile& operator=(HalFile&& o) noexcept {
    if (this != &o) {
      closeHandles();
      initialized_ = o.initialized_;
      o.initialized_ = false;
      fp_ = o.fp_;
      o.fp_ = nullptr;
      dir_ = o.dir_;
      o.dir_ = nullptr;
      path_ = std::move(o.path_);
    }
    return *this;
  }
  HalFile(const HalFile&) = delete;
  HalFile& operator=(const HalFile&) = delete;

  bool openForRead(const std::string& path) {
    closeHandles();
    initialized_ = true;
    path_ = path;
    if (std::filesystem::is_directory(path)) {
      dir_ = opendir(path.c_str());
      return dir_ != nullptr;
    }
    fp_ = fopen(path.c_str(), "rb");
    return fp_ != nullptr;
  }

  bool openForWrite(const std::string& path) {
    closeHandles();
    initialized_ = true;
    const auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) {
      std::error_code ec;
      std::filesystem::create_directories(parent, ec);
      if (ec) return false;
    }
    fp_ = fopen(path.c_str(), "wb");
    return fp_ != nullptr;
  }

  bool close() {
    if (!initialized_) ++test_file_io::uninitializedCloseCalls;
    return closeHandles();
  }

 private:
  bool closeHandles() {
    if (dir_) {
      closedir(dir_);
      dir_ = nullptr;
    }
    if (fp_) {
      fclose(fp_);
      fp_ = nullptr;
    }
    return true;
  }

 public:
  bool isOpen() const { return fp_ != nullptr || dir_ != nullptr; }
  explicit operator bool() const { return fp_ != nullptr || dir_ != nullptr; }

  // Test-only fault injection; defaults to normal stdio operation.
  void failReadsAt(size_t offset) { readFailureOffset_ = offset; }
  int read(void* buf, size_t n) {
    if (!fp_) return -1;
    if (readFailureOffset_ != static_cast<size_t>(-1)) {
      if (position() >= readFailureOffset_) return -1;
      n = std::min(n, readFailureOffset_ - position());
    }
    const auto got = fread(buf, 1, n, fp_);
    ++test_file_io::readCalls; test_file_io::readBytes += got;
    return static_cast<int>(got);
  }
  // Single-byte read, SdFat-style: returns the byte or -1 (used by Bitmap.cpp).
  int read() {
    if (!fp_) return -1;
    return fgetc(fp_);
  }

  bool seek(size_t pos) { ++test_file_io::seeks; return fp_ && fseek(fp_, static_cast<long>(pos), SEEK_SET) == 0; }
  bool seekSet(size_t pos) { return seek(pos); }
  bool seekCur(int64_t offset) { return fp_ && fseek(fp_, static_cast<long>(offset), SEEK_CUR) == 0; }
  bool seek64(uint64_t pos) { return fp_ && fseek(fp_, static_cast<long>(pos), SEEK_SET) == 0; }
  bool seekSet64(uint64_t pos) { return seek64(pos); }

  size_t position() const { return fp_ ? static_cast<size_t>(ftell(fp_)) : 0; }
  uint64_t position64() const { return position(); }
  int available() const {
    if (!fp_) return 0;
    const long current = ftell(fp_);
    fseek(fp_, 0, SEEK_END);
    const long end = ftell(fp_);
    fseek(fp_, current, SEEK_SET);
    return static_cast<int>(end - current);
  }

  size_t size() { return fileSize(); }
  size_t fileSize() {
    if (!fp_) return 0;
    const long cur = ftell(fp_);
    fseek(fp_, 0, SEEK_END);
    const long sz = ftell(fp_);
    fseek(fp_, cur, SEEK_SET);
    return static_cast<size_t>(sz);
  }
  uint64_t size64() { return fileSize(); }
  uint64_t fileSize64() { return fileSize(); }

  size_t write(const uint8_t* data, size_t size) {
    if (!fp_) return 0;
    return fwrite(data, 1, size, fp_);
  }
  // Device SdFat accepts void*; Page.cpp writes char arrays through this.
  size_t write(const void* data, size_t size) {
    if (!fp_) return 0;
    return fwrite(data, 1, size, fp_);
  }
  size_t write(uint8_t c) override {
    if (!fp_) return 0;
    return fwrite(&c, 1, 1, fp_);
  }
  void flush() {
    if (fp_) fflush(fp_);
  }
  size_t getName(char* out, size_t capacity) {
    const auto name = std::filesystem::path(path_).filename().string();
    if (capacity) {
      const size_t n = std::min(capacity - 1, name.size());
      std::memcpy(out, name.data(), n);
      out[n] = 0;
      return n;
    }
    return 0;
  }
  bool rename(const char*) { return false; }
  bool getModifyDateTime(uint16_t*, uint16_t*) { return false; }
  bool isDirectory() const { return dir_ != nullptr; }
  void rewindDirectory() {
    if (dir_) rewinddir(dir_);
  }
  HalFile openNextFile() {
    if (dir_)
      while (auto* entry = readdir(dir_)) {
        if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0) continue;
        HalFile child;
        child.openForRead(path_ + "/" + entry->d_name);
        return child;
      }
    return HalFile{};
  }

 private:
  bool initialized_ = false;
  size_t readFailureOffset_ = static_cast<size_t>(-1);
  FILE* fp_ = nullptr;
  DIR* dir_ = nullptr;
  std::string path_;
};

using FsFile = HalFile;

class HalStorage {
 public:
  bool openFileForRead(const char*, const std::string& path, HalFile& f) { return f.openForRead(path); }
  bool openFileForRead(const char*, const char* path, HalFile& f) { return f.openForRead(path); }
  bool openFileForWrite(const char*, const std::string& path, HalFile& f) { return f.openForWrite(path); }
  bool exists(const char* path) { return std::filesystem::exists(path); }
  bool mkdir(const char* path, bool recursive = true) {
    std::error_code ec;
    return recursive ? std::filesystem::create_directories(path, ec) : std::filesystem::create_directory(path, ec);
  }
  bool remove(const char* path) { return std::filesystem::remove(path); }
  bool rename(const char* from, const char* to) { return std::rename(from, to) == 0; }
  bool removeDir(const char* path) {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    return !ec;
  }
  using oflag_t = int;
  HalFile open(const char* path, oflag_t = O_RDONLY) {
    HalFile f;
    f.openForRead(path);
    return f;
  }
  // Sorted for determinism: std::filesystem iteration order is unspecified and
  // the pipeline harness requires byte-identical behavior across runs.
  std::vector<String> listFiles(const char* path = "/", int maxFiles = 200) {
    std::vector<std::string> names;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(path, ec)) {
      if (e.is_regular_file()) names.push_back(e.path().filename().string());
    }
    std::sort(names.begin(), names.end());
    if (names.size() > static_cast<size_t>(maxFiles)) names.resize(maxFiles);
    std::vector<String> out;
    out.reserve(names.size());
    for (auto& n : names) out.push_back(String(std::move(n)));
    return out;
  }
  static HalStorage& getInstance() {
    static HalStorage i;
    return i;
  }
};

#define Storage HalStorage::getInstance()
