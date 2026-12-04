#include "ReleaseJsonParser.h"

#include <cstdlib>
#include <cstring>

namespace {
void safeCopy(char* dst, size_t dstSize, const char* src, size_t srcLen) {
  size_t n = srcLen < dstSize - 1 ? srcLen : dstSize - 1;
  memcpy(dst, src, n);
  dst[n] = '\0';
}

}  // namespace

ReleaseJsonParser::ReleaseJsonParser(const char* selectedAsset, bool stableOnly)
    : parser(JsonCallbacks{this, sOnKey, sOnString, sOnNumber, sOnBool, sOnNull, sOnObjectStart, sOnObjectEnd,
                           sOnArrayStart, sOnArrayEnd}),
      firmwareAsset(selectedAsset), stableOnly(stableOnly) {
  reset();
}

void ReleaseJsonParser::reset() {
  parser.reset();
  position = Position::TOP_LEVEL;
  lastKey = LastKey::NONE;
  depth = 0;
  assetDepth = 0;
  tagName[0] = '\0';
  firmwareUrl[0] = '\0';
  firmwareDigest[0] = '\0';
  firmwareSize = 0;
  tagFound = false;
  firmwareFound = false;
  topLevelArray = false;
  beginRelease();
  currentAssetName[0] = '\0';
  currentAssetUrl[0] = '\0';
  currentAssetDigest[0] = '\0';
  currentAssetSize = 0;
}

bool ReleaseJsonParser::inReleaseObject() const {
  if (!topLevelArray) {
    return depth == 1;
  }
  return depth == 2;
}

void ReleaseJsonParser::feed(const char* data, size_t len) { parser.feed(data, len); }

bool ReleaseJsonParser::foundTag() const { return tagFound; }
bool ReleaseJsonParser::foundFirmware() const { return firmwareFound; }
const char* ReleaseJsonParser::getTagName() const { return tagName; }
const char* ReleaseJsonParser::getFirmwareUrl() const { return firmwareUrl; }
size_t ReleaseJsonParser::getFirmwareSize() const { return firmwareSize; }
const char* ReleaseJsonParser::getFirmwareDigest() const { return firmwareDigest; }

void ReleaseJsonParser::commitAsset() {
  if (!candidateFirmwareFound && strcmp(currentAssetName, firmwareAsset) == 0) {
    memcpy(candidateUrl, currentAssetUrl, sizeof(candidateUrl));
    memcpy(candidateDigest, currentAssetDigest, sizeof(candidateDigest));
    candidateSize = currentAssetSize;
    candidateFirmwareFound = true;
    // Preserve the existing single/latest and beta-channel early-stop path.
    // Only Classic's multi-release stable selector waits for eligibility flags
    // that may appear after the asset list.
    if (!stableOnly) commitRelease();
  }
  currentAssetName[0] = '\0';
  currentAssetUrl[0] = '\0';
  currentAssetDigest[0] = '\0';
  currentAssetSize = 0;
}

void ReleaseJsonParser::beginRelease() {
  candidateTag[0] = candidateUrl[0] = candidateDigest[0] = '\0';
  candidateSize = 0;
  candidateTagFound = candidateFirmwareFound = candidatePrerelease = candidateDraft = false;
}

void ReleaseJsonParser::commitRelease() {
  if (firmwareFound) return;  // Pin the first eligible release in the server response.
  if (candidateTagFound && !tagFound) {
    memcpy(tagName, candidateTag, sizeof(tagName));
    tagFound = true;
  }
  if (!candidateTagFound || !candidateFirmwareFound || candidateDraft || (stableOnly && candidatePrerelease)) return;
  // The project's stable tags are numeric. A mislabeled RC must not enter the
  // Classic stable channel simply because its GitHub prerelease flag is false.
  if (stableOnly) {
    bool digit = false; unsigned dots = 0;
    for (const char* p = candidateTag; *p; ++p) {
      if (*p >= '0' && *p <= '9') digit = true;
      else if (*p == '.' && digit) { digit = false; ++dots; }
      else return;
    }
    if (!digit || dots != 2) return;
  }
  memcpy(tagName, candidateTag, sizeof(tagName));
  memcpy(firmwareUrl, candidateUrl, sizeof(firmwareUrl));
  memcpy(firmwareDigest, candidateDigest, sizeof(firmwareDigest));
  firmwareSize = candidateSize;
  tagFound = firmwareFound = true;
}

void ReleaseJsonParser::sOnKey(void* ctx, const char* key, size_t len) {
  auto* self = static_cast<ReleaseJsonParser*>(ctx);

  switch (self->position) {
    case Position::TOP_LEVEL:
      if (self->inReleaseObject()) {
        if (len == 8 && memcmp(key, "tag_name", 8) == 0)
          self->lastKey = LastKey::TAG_NAME;
        else if (len == 6 && memcmp(key, "assets", 6) == 0)
          self->lastKey = LastKey::ASSETS;
        else if (len == 10 && memcmp(key, "prerelease", 10) == 0)
          self->lastKey = LastKey::PRERELEASE;
        else if (len == 5 && memcmp(key, "draft", 5) == 0)
          self->lastKey = LastKey::DRAFT;
        else
          self->lastKey = LastKey::NONE;
      }
      break;
    case Position::IN_ASSET_OBJECT:
      if (self->assetDepth == 1) {
        if (len == 4 && memcmp(key, "name", 4) == 0)
          self->lastKey = LastKey::ASSET_NAME;
        else if (len == 20 && memcmp(key, "browser_download_url", 20) == 0)
          self->lastKey = LastKey::ASSET_URL;
        else if (len == 4 && memcmp(key, "size", 4) == 0)
          self->lastKey = LastKey::ASSET_SIZE;
        else if (len == 6 && memcmp(key, "digest", 6) == 0)
          self->lastKey = LastKey::ASSET_DIGEST;
        else
          self->lastKey = LastKey::NONE;
      }
      break;
    default:
      break;
  }
}

void ReleaseJsonParser::sOnString(void* ctx, const char* value, size_t len) {
  auto* self = static_cast<ReleaseJsonParser*>(ctx);

  switch (self->lastKey) {
    case LastKey::TAG_NAME:
      if (self->position == Position::TOP_LEVEL && self->inReleaseObject()) {
        safeCopy(self->candidateTag, sizeof(self->candidateTag), value, len);
        self->candidateTagFound = len > 0 && len < sizeof(self->candidateTag);
      }
      break;
    case LastKey::ASSET_NAME:
      if (self->position == Position::IN_ASSET_OBJECT && self->assetDepth == 1)
        safeCopy(self->currentAssetName, sizeof(self->currentAssetName), value, len);
      break;
    case LastKey::ASSET_URL:
      if (self->position == Position::IN_ASSET_OBJECT && self->assetDepth == 1)
        safeCopy(self->currentAssetUrl, sizeof(self->currentAssetUrl), value, len);
      break;
    case LastKey::ASSET_DIGEST:
      if (self->position == Position::IN_ASSET_OBJECT && self->assetDepth == 1) {
        if (len == sizeof(self->currentAssetDigest) - 1) {
          safeCopy(self->currentAssetDigest, sizeof(self->currentAssetDigest), value, len);
        } else {
          self->currentAssetDigest[0] = '!';
          self->currentAssetDigest[1] = '\0';
        }
      }
      break;
    default:
      break;
  }
  self->lastKey = LastKey::NONE;
}

void ReleaseJsonParser::sOnNumber(void* ctx, const char* value, size_t /*len*/) {
  auto* self = static_cast<ReleaseJsonParser*>(ctx);

  if (self->lastKey == LastKey::ASSET_SIZE && self->position == Position::IN_ASSET_OBJECT && self->assetDepth == 1) {
    self->currentAssetSize = static_cast<size_t>(strtoul(value, nullptr, 10));
  }
  self->lastKey = LastKey::NONE;
}

void ReleaseJsonParser::sOnBool(void* ctx, bool value) {
  auto* self = static_cast<ReleaseJsonParser*>(ctx);
  if (self->position == Position::TOP_LEVEL && self->inReleaseObject()) {
    if (self->lastKey == LastKey::PRERELEASE) self->candidatePrerelease = value;
    else if (self->lastKey == LastKey::DRAFT) self->candidateDraft = value;
  }
  self->lastKey = LastKey::NONE;
}

void ReleaseJsonParser::sOnNull(void* ctx) { static_cast<ReleaseJsonParser*>(ctx)->lastKey = LastKey::NONE; }

void ReleaseJsonParser::sOnObjectStart(void* ctx) {
  auto* self = static_cast<ReleaseJsonParser*>(ctx);

  switch (self->position) {
    case Position::TOP_LEVEL:
      self->depth++;
      if (self->inReleaseObject()) self->beginRelease();
      self->lastKey = LastKey::NONE;
      break;
    case Position::IN_ASSETS_ARRAY:
      self->position = Position::IN_ASSET_OBJECT;
      self->assetDepth = 1;
      self->currentAssetName[0] = '\0';
      self->currentAssetUrl[0] = '\0';
      self->currentAssetDigest[0] = '\0';
      self->currentAssetSize = 0;
      self->lastKey = LastKey::NONE;
      break;
    case Position::IN_ASSET_OBJECT:
      self->assetDepth++;
      self->lastKey = LastKey::NONE;
      break;
  }
}

void ReleaseJsonParser::sOnObjectEnd(void* ctx) {
  auto* self = static_cast<ReleaseJsonParser*>(ctx);

  switch (self->position) {
    case Position::TOP_LEVEL:
      if (self->inReleaseObject()) self->commitRelease();
      if (self->depth > 0) self->depth--;
      break;
    case Position::IN_ASSET_OBJECT:
      self->assetDepth--;
      if (self->assetDepth == 0) {
        self->commitAsset();
        self->position = Position::IN_ASSETS_ARRAY;
      }
      self->lastKey = LastKey::NONE;
      break;
    default:
      break;
  }
}

void ReleaseJsonParser::sOnArrayStart(void* ctx) {
  auto* self = static_cast<ReleaseJsonParser*>(ctx);

  switch (self->position) {
    case Position::TOP_LEVEL:
      if (self->depth == 0) {
        self->topLevelArray = true;
        self->depth++;
      } else if (self->lastKey == LastKey::ASSETS && self->inReleaseObject()) {
        self->position = Position::IN_ASSETS_ARRAY;
      } else {
        self->depth++;
      }
      self->lastKey = LastKey::NONE;
      break;
    case Position::IN_ASSET_OBJECT:
      self->assetDepth++;
      self->lastKey = LastKey::NONE;
      break;
    default:
      break;
  }
}

void ReleaseJsonParser::sOnArrayEnd(void* ctx) {
  auto* self = static_cast<ReleaseJsonParser*>(ctx);

  switch (self->position) {
    case Position::TOP_LEVEL:
      if (self->depth > 0) {
        self->depth--;
      }
      if (self->topLevelArray && self->depth == 0) {
        self->topLevelArray = false;
      }
      break;
    case Position::IN_ASSETS_ARRAY:
      self->position = Position::TOP_LEVEL;
      break;
    case Position::IN_ASSET_OBJECT:
      self->assetDepth--;
      self->lastKey = LastKey::NONE;
      break;
  }
}
