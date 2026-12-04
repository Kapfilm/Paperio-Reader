#pragma once

#include <cstddef>
#include <cstdint>

#include "StreamingJsonParser.h"

// Ported from crosspoint-reader/crosspoint-reader (MIT),
// initially authored in PR #1810 by znelson and contributors.
class ReleaseJsonParser {
 public:
  explicit ReleaseJsonParser(const char* selectedAsset, bool stableOnly = false);

  ReleaseJsonParser(const ReleaseJsonParser&) = delete;
  ReleaseJsonParser& operator=(const ReleaseJsonParser&) = delete;

  void reset();
  void feed(const char* data, size_t len);

  bool foundTag() const;
  bool foundFirmware() const;
  const char* getTagName() const;
  const char* getFirmwareUrl() const;
  size_t getFirmwareSize() const;
  const char* getFirmwareDigest() const;

 private:
  bool inReleaseObject() const;

  enum class Position : uint8_t {
    TOP_LEVEL,
    IN_ASSETS_ARRAY,
    IN_ASSET_OBJECT,
  };

  enum class LastKey : uint8_t {
    NONE,
    TAG_NAME,
    ASSETS,
    ASSET_NAME,
    ASSET_URL,
    ASSET_SIZE,
    ASSET_DIGEST,
    PRERELEASE,
    DRAFT,
  };

  static void sOnKey(void* ctx, const char* key, size_t len);
  static void sOnString(void* ctx, const char* value, size_t len);
  static void sOnNumber(void* ctx, const char* value, size_t len);
  static void sOnBool(void* ctx, bool value);
  static void sOnNull(void* ctx);
  static void sOnObjectStart(void* ctx);
  static void sOnObjectEnd(void* ctx);
  static void sOnArrayStart(void* ctx);
  static void sOnArrayEnd(void* ctx);

  void commitAsset();
  void beginRelease();
  void commitRelease();

  StreamingJsonParser parser;
  const char* const firmwareAsset;
  const bool stableOnly;

  Position position;
  LastKey lastKey;
  uint8_t depth;
  uint8_t assetDepth;

  char tagName[32];
  char firmwareUrl[512];
  char firmwareDigest[72];
  size_t firmwareSize;
  bool tagFound;
  bool firmwareFound;

  // A release is committed atomically after all fields, including eligibility
  // flags appearing after assets. Never pair one release's tag with another's BIN.
  char candidateTag[32];
  char candidateUrl[512];
  char candidateDigest[72];
  size_t candidateSize;
  bool candidateTagFound;
  bool candidateFirmwareFound;
  bool candidatePrerelease;
  bool candidateDraft;

  char currentAssetName[32];
  char currentAssetUrl[512];
  char currentAssetDigest[72];
  bool topLevelArray;
  size_t currentAssetSize;
};
