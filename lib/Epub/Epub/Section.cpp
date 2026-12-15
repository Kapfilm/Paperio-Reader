#include "Section.h"

#include <FsHelpers.h>
#include <Fb2.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Serialization.h>
#include <BufferedFileIO.h>
#include <CooperativeAbort.h>
#include <ZipFile.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#ifdef BENCH_EXTRACT_PROFILE
#include <esp_timer.h>
#endif

// The build's scratch buffers are carved from a preallocated BuildArena
// (docs/compiled-book-pipeline-plan.md Phase 2), device-validated 2026-07-18
// (X3: highWater=9216/10240, failedAlloc=0, build time neutral). The former
// per-site new/realloc path has been removed.
#include <BuildArena.h>
#include <InflateReader.h>

#include <algorithm>
#include <cstring>

#include "Epub/css/CssParser.h"
#include "FootnotePreviews.h"
#include "Page.h"
#include "blocks/ImageBlock.h"
#include "hyphenation/Hyphenator.h"
#include "parsers/ChapterHtmlSlimParser.h"
#include "parsers/PreviewBlockLocator.h"

namespace {
constexpr uint8_t SECTION_FILE_VERSION = 76;  // prevent empty heading tails from enlarging body paragraphs
                                              // v75: compact EPUB publisher title wrappers and their nested paragraphs
                                              // v74: persist inserted-vs-original line-break hyphens for dictionary lookup
                                              // v71: image boxes honour `auto` and keep the source aspect ratio
                                              // v70: retain up to 32 footnote/cross-reference links per rendered page
                                              // v69: near-body font-size normalization
                                              // v68: main-text font-size baseline normalization
                                              // v67: drop-cap float zones and ink-metric placement
                                              // v66: resident TextBlock stores render-only BlockStyle slice
                                              // v65: compact generic anchors; invalidate low-memory partial caches
                                              // v63: recognised footnote destinations began on a fresh rendered page
                                              // v62: anchor map retained real footnote targets on <span id="...">
                                              // v61: legacy <a name="..."> navigation targets
                                              // v60: TextBlock word data became one flat arena
                                              // (offset table + NUL-terminated text blob)
                                              // v59: FontSizeLadder residual dead zone (±3% renders native) changes
                                              // near-rung block metrics from v58
                                              // (v58: block sizes snap to the FontSizeLadder, uniform spans fold;
                                              //  v57: sup/sub scaling moved into the per-word size channel)

namespace header {
constexpr uint32_t kVersion = 0;
constexpr uint32_t kFontId = kVersion + sizeof(uint8_t);
constexpr uint32_t kLineCompression = kFontId + sizeof(int);
constexpr uint32_t kExtraParagraphSpacing = kLineCompression + sizeof(float);
constexpr uint32_t kParagraphAlignment = kExtraParagraphSpacing + sizeof(bool);
constexpr uint32_t kViewportWidth = kParagraphAlignment + sizeof(uint8_t);
constexpr uint32_t kViewportHeight = kViewportWidth + sizeof(uint16_t);
constexpr uint32_t kHyphenationEnabled = kViewportHeight + sizeof(uint16_t);
constexpr uint32_t kEmbeddedStyle = kHyphenationEnabled + sizeof(bool);
constexpr uint32_t kBionicReadingEnabled = kEmbeddedStyle + sizeof(bool);
constexpr uint32_t kImageRendering = kBionicReadingEnabled + sizeof(bool);
constexpr uint32_t kParseComplete = kImageRendering + sizeof(uint8_t);
constexpr uint32_t kPageCount = kParseComplete + sizeof(bool);
constexpr uint32_t kPageLut = kPageCount + sizeof(uint16_t);
constexpr uint32_t kAnchorMap = kPageLut + sizeof(uint32_t);
constexpr uint32_t kPageBreakMap = kAnchorMap + sizeof(uint32_t);
constexpr uint32_t kParagraphLut = kPageBreakMap + sizeof(uint32_t);
constexpr uint32_t kSize = kParagraphLut + sizeof(uint32_t);
}  // namespace header

// On-disk paragraph LUT entry: u32 xhtmlByteOffset + u16 paragraphIndex + u16 listItemIndex.
// listItemIndex is the running <li> count at page-break time; together with
// paragraphIndex it lets KOReader-supplied <p>- and <li>-anchored XPaths snap to
// the exact page on download.
constexpr uint32_t PARAGRAPH_LUT_ENTRY_SIZE = sizeof(uint32_t) + sizeof(uint16_t) + sizeof(uint16_t);
inline uint32_t paragraphLutEntryOffset(uint32_t lutStart, uint16_t page) {
  return lutStart + page * PARAGRAPH_LUT_ENTRY_SIZE;
}
}  // namespace

#include <algorithm>

namespace {
constexpr uint32_t FNV_PRIME = 0x01000193;         // 16777619
constexpr uint32_t FNV_OFFSET_BASIS = 0x811C9DC5;  // 2166136261

// On constrained targets, parsing with embedded CSS adds heap pressure and increases
// parse truncation risk. Allow compile-time override for tuning.
//
// Floor sizing (measured, X3, 2026-06-11): since the sparse disk-backed CSS cache the
// resident cost is small — selector index ≈ ruleCount × 16 B (~4.6 KB for a measured
// 290-rule book, 24 KB at the 1500-rule cap), plus the bounded hot/negative caches
// (≤ ~32 KB absolute worst, typically ~10 KB). CssParser::resolveStyle additionally
// self-protects below CSS_MIN_FREE_HEAP_FOR_CSS (40 KB) by skipping disk lookups.
// The original 96 KB predates trusting those bounds and made background (Background-B)
// CSS builds impossible (~68 KB free while reading). Build telemetry (lowHeapSkips →
// Section::isCssLowHeapDegraded) lets callers discard a degraded result instead.
#ifndef SCT_EMBEDDED_STYLE_MIN_FREE_HEAP_BYTES
#define SCT_EMBEDDED_STYLE_MIN_FREE_HEAP_BYTES (56 * 1024)
#endif

// Contiguous floor: the only sizable contiguous CSS allocation is the selector index
// (CssParser::CSS_INDEX_BYTES_PER_RULE = 8 B/rule, i.e. ~2.3 KB at 290 rules and
// 12 KB at the 1500-rule cap), which heapAllowsEmbeddedStyle() adds dynamically from
// the actual rule count. This define is just the baseline below the dynamic term. The
// old static 36 KB predated the sparse disk-backed cache and refused builds the heap
// could easily serve (measured X3: contig 26.6 KB post-indexing, small actual need).
#ifndef SCT_EMBEDDED_STYLE_MIN_CONTIG_HEAP_BYTES
#define SCT_EMBEDDED_STYLE_MIN_CONTIG_HEAP_BYTES (12 * 1024)
#endif

constexpr uint32_t EMBEDDED_STYLE_MIN_FREE_HEAP_BYTES = SCT_EMBEDDED_STYLE_MIN_FREE_HEAP_BYTES;
constexpr uint32_t EMBEDDED_STYLE_MIN_CONTIG_HEAP_BYTES = SCT_EMBEDDED_STYLE_MIN_CONTIG_HEAP_BYTES;

// Visitor-feed chunk for phase (b): the granularity at which runBuildParse checks its time budget
// between visitor writes. Kept small so a build slice yields promptly and input stays responsive.
constexpr size_t PARSE_CHUNK_BYTES = 1024;

// Output chunk for phase (a) extraction (inflate -> temp SD file). Extraction is SD-write bound with
// no layout between writes, so a larger buffer means far fewer, larger (multi-sector) SD writes for a
// big single-file spine. Applied ONLY after the inflate ring is allocated (see runBuildParse), so it
// never competes with the ~32 KB ring for a contiguous block, and it is shrunk back to
// PARSE_CHUNK_BYTES before phase (b). The grow is best-effort: on failure the 1 KB buffer is kept.
constexpr size_t EXTRACT_CHUNK_BYTES = 8192;

// Parse-scratch arena budget (Phase 2 of docs/compiled-book-pipeline-plan.md).
// One up-front allocation backing the build's scratch buffers: chunk feed buffer
// (PARSE_CHUNK_BYTES base + EXTRACT_CHUNK_BYTES extraction scope) + alignment.
constexpr size_t SCT_PARSE_ARENA_BYTES = 10 * 1024;

// Bump when preview expansion semantics change. This is hashed only for preview-enabled
// variants, leaving the much more common preview-off section caches untouched.
constexpr uint8_t INLINE_FOOTNOTE_PREVIEW_LAYOUT_VERSION = 6;

bool isPreviewBlockTag(const char* name) {
  static constexpr const char* tags[] = {"h1", "h2", "h3",  "h4", "h5",         "h6",
                                         "p",  "li", "div", "br", "blockquote", "pre"};
  for (const char* tag : tags) {
    if (strcmp(name, tag) == 0) return true;
  }
  return false;
}

uint32_t fnv1a(const uint8_t* data, size_t length) {
  uint32_t hash = FNV_OFFSET_BASIS;
  for (size_t i = 0; i < length; ++i) {
    hash ^= data[i];
    hash *= FNV_PRIME;
  }
  return hash;
}

bool isTargetedPreview(const Section::BuildParams& p) { return !p.previewAnchor.empty() && p.previewMaxPages > 0; }
}  // namespace

uint32_t Section::calculatePropertyHash(const BuildParams& p) {
  uint8_t buffer[64];
  size_t offset = 0;

  auto append = [&](const void* ptr, size_t size) {
    memcpy(buffer + offset, ptr, size);
    offset += size;
  };

  append(&p.fontId, sizeof(p.fontId));
  append(&p.lineCompression, sizeof(p.lineCompression));
  append(&p.extraParagraphSpacing, sizeof(p.extraParagraphSpacing));
  append(&p.paragraphAlignment, sizeof(p.paragraphAlignment));
  append(&p.viewportWidth, sizeof(p.viewportWidth));
  append(&p.viewportHeight, sizeof(p.viewportHeight));
  append(&p.hyphenationEnabled, sizeof(p.hyphenationEnabled));
  append(&p.fontSizeNormalization, sizeof(p.fontSizeNormalization));
  append(&p.embeddedStyle, sizeof(p.embeddedStyle));
  append(&p.bionicReadingEnabled, sizeof(p.bionicReadingEnabled));
  append(&p.inlineFootnotePreviews, sizeof(p.inlineFootnotePreviews));
  if (p.inlineFootnotePreviews) {
    append(&INLINE_FOOTNOTE_PREVIEW_LAYOUT_VERSION, sizeof(INLINE_FOOTNOTE_PREVIEW_LAYOUT_VERSION));
  }
  append(&p.imageRendering, sizeof(p.imageRendering));

  uint32_t hash = fnv1a(buffer, offset);
  if (!p.previewAnchor.empty() && p.previewMaxPages > 0) {
    for (const unsigned char c : p.previewAnchor) {
      hash ^= c;
      hash *= FNV_PRIME;
    }
    const auto* limitBytes = reinterpret_cast<const uint8_t*>(&p.previewMaxPages);
    for (size_t i = 0; i < sizeof(p.previewMaxPages); ++i) {
      hash ^= limitBytes[i];
      hash *= FNV_PRIME;
    }
  }
  return hash;
}

std::string Section::getSectionFilePath(const uint32_t propertyHash, const bool previewVariant) const {
  char buf[36];
  snprintf(buf, sizeof(buf), previewVariant ? "%d_p_%08x" : "%d_%08x", spineIndex, propertyHash);
  return epub->getCachePath() + "/sections/" + buf + ".bin";
}

std::string Section::getSectionHtmlCachePath() const {
  char buf[32];
  snprintf(buf, sizeof(buf), "html_%d", spineIndex);
  return epub->getCachePath() + "/sections/" + buf + ".bin";
}

std::string Section::getImageBasePath(uint32_t propertyHash) const {
  char buf[32];
  snprintf(buf, sizeof(buf), "img_%d_%08x_", spineIndex, propertyHash);
  return epub->getCachePath() + "/" + buf;
}

struct SectionVariant {
  std::string filename;
  uint16_t date;
  uint16_t time;
};

void Section::evictOldVariants(const bool previewVariant) const {
  // Keep layout-setting variants and targeted footnote previews in separate LRU
  // groups. Previously they evicted each other, so a note could rebuild (and flash)
  // again after only a few other links or setting combinations were opened.
  constexpr size_t MAX_LAYOUT_VARIANTS = 5;
  constexpr size_t MAX_PREVIEW_VARIANTS = 16;
  const size_t maxVariants = previewVariant ? MAX_PREVIEW_VARIANTS : MAX_LAYOUT_VARIANTS;

  std::string sectionsDir = epub->getCachePath() + "/sections";
  auto files = Storage.listFiles(sectionsDir.c_str(), 100);

  std::vector<SectionVariant> variants;

  // Find all cache variants belonging to this spineIndex
  char prefix[20];
  char previewPrefix[20];
  snprintf(prefix, sizeof(prefix), "%d_", spineIndex);
  snprintf(previewPrefix, sizeof(previewPrefix), "%d_p_", spineIndex);

  for (const auto& file : files) {
    if (!file.startsWith(prefix) || !file.endsWith(".bin")) continue;
    const bool isPreviewFile = file.startsWith(previewPrefix);
    if (isPreviewFile != previewVariant) continue;
    uint16_t md = 0, mt = 0;
    HalFile hf = Storage.open((sectionsDir + "/" + file.c_str()).c_str(), O_RDONLY);
    if (hf) hf.getModifyDateTime(&md, &mt);
    variants.push_back({file.c_str(), md, mt});
  }

  // Eviction runs immediately before a missing variant is created, so leave one
  // slot free and keep the post-build population at the advertised limit.
  if (variants.size() < maxVariants) return;

  // Sort descending by modified date and time
  std::sort(variants.begin(), variants.end(), [](const SectionVariant& a, const SectionVariant& b) {
    if (a.date != b.date) return a.date > b.date;
    return a.time > b.time;
  });

  for (size_t i = maxVariants - 1; i < variants.size(); ++i) {
    std::string targetPath = sectionsDir + "/" + variants[i].filename;
    Storage.remove(targetPath.c_str());
    LOG_DBG("SCT", "Evicted old section cache: %s", targetPath.c_str());

    // Extract the hash to also clean up associated images
    // Filename format: spineIndex_hash.bin
    size_t underscore = variants[i].filename.rfind('_');
    size_t dot = variants[i].filename.find('.');
    if (underscore != std::string::npos && dot != std::string::npos && dot > underscore) {
      std::string hashStr = variants[i].filename.substr(underscore + 1, dot - underscore - 1);
      uint32_t parsedHash = strtoul(hashStr.c_str(), nullptr, 16);
      if (parsedHash != 0 || hashStr == "00000000") {
        std::string imgBasePath = getImageBasePath(parsedHash);
        // Find and delete matching images
        auto rootFiles = Storage.listFiles(epub->getCachePath().c_str(), 100);
        size_t lastSlash = imgBasePath.find_last_of('/');
        std::string imgPrefix = (lastSlash != std::string::npos) ? imgBasePath.substr(lastSlash + 1) : imgBasePath;

        for (const auto& rf : rootFiles) {
          if (rf.startsWith(imgPrefix.c_str())) {
            Storage.remove((epub->getCachePath() + "/" + rf.c_str()).c_str());
            LOG_DBG("SCT", "Evicted old image cache: %s", rf.c_str());
          }
        }
      }
    }
  }
}

uint32_t Section::onPageComplete(std::unique_ptr<Page> page) {
  if (!file) {
    LOG_ERR("SCT", "File not open for writing page %d", pageCount);
    return 0;
  }

  const uint32_t position = file.position();
  if (!page->serialize(file)) {
    LOG_ERR("SCT", "Failed to serialize page %d", pageCount);
    return 0;
  }
  if (pageCount % 10 == 0) {
    LOG_DBG("SCT", "Page %d processed", pageCount);
  }

  pageCount++;
  return position;
}

void Section::writeSectionFileHeader(const int fontId, const float lineCompression, const bool extraParagraphSpacing,
                                     const uint8_t paragraphAlignment, const uint16_t viewportWidth,
                                     const uint16_t viewportHeight, const bool hyphenationEnabled,
                                     const bool embeddedStyle, const bool bionicReadingEnabled,
                                     const uint8_t imageRendering) {
  if (!file) {
    LOG_DBG("SCT", "File not open for writing header");
    return;
  }
  static_assert(header::kSize == sizeof(SECTION_FILE_VERSION) + sizeof(fontId) + sizeof(lineCompression) +
                                     sizeof(extraParagraphSpacing) + sizeof(paragraphAlignment) +
                                     sizeof(viewportWidth) + sizeof(viewportHeight) + sizeof(hyphenationEnabled) +
                                     sizeof(embeddedStyle) + sizeof(bionicReadingEnabled) + sizeof(imageRendering) +
                                     sizeof(bool) + sizeof(pageCount) + sizeof(uint32_t) + sizeof(uint32_t) +
                                     sizeof(uint32_t) + sizeof(uint32_t),
                "Header size mismatch");
  serialization::writePod(file, SECTION_FILE_VERSION);
  serialization::writePod(file, fontId);
  serialization::writePod(file, lineCompression);
  serialization::writePod(file, extraParagraphSpacing);
  serialization::writePod(file, paragraphAlignment);
  serialization::writePod(file, viewportWidth);
  serialization::writePod(file, viewportHeight);
  serialization::writePod(file, hyphenationEnabled);
  serialization::writePod(file, embeddedStyle);
  serialization::writePod(file, bionicReadingEnabled);
  serialization::writePod(file, imageRendering);
  serialization::writePod(file, false);      // Placeholder for parseComplete (patched later)
  serialization::writePod(file, pageCount);  // Placeholder for page count (will be initially 0, patched later)
  serialization::writePod(file, static_cast<uint32_t>(0));  // Placeholder for LUT offset (patched later)
  serialization::writePod(file, static_cast<uint32_t>(0));  // Placeholder for anchor map offset (patched later)
  serialization::writePod(file,
                          static_cast<uint32_t>(0));  // Placeholder for page break label map offset (patched later)
  serialization::writePod(file, static_cast<uint32_t>(0));  // Placeholder for paragraph LUT offset (patched later)
}

std::optional<Section::PaginationSummary> Section::readPaginationSummary(
    const BuildParams& requested, const std::string& startAnchor, const std::string& endAnchor) const {
  BuildParams p = requested;
  if (p.inlineFootnotePreviews) {
    auto probe = makeUniqueNoThrow<FootnotePreviews::Lookup>();
    if (!probe || !probe->open(epub->getCachePath(), epub.get(), spineIndex)) p.inlineFootnotePreviews = false;
  }
  FsFile input;
  const auto path = getSectionFilePath(calculatePropertyHash(p), isTargetedPreview(p));
  if (!Storage.openFileForRead("SCT", path, input)) return std::nullopt;
  uint8_t bytes[header::kSize];
  if (input.read(bytes, sizeof(bytes)) != sizeof(bytes)) return std::nullopt;
  const auto field = [&](auto& value, size_t offset) { memcpy(&value, bytes + offset, sizeof(value)); };
  uint8_t version = 0, alignment = 0, images = 0;
  int font = 0;
  float compression = 0;
  uint16_t width = 0, height = 0;
  // Read bool bytes as uint8_t: malformed cache bytes must not create invalid bool representations.
  uint8_t spacing = 0, hyphenation = 0, embedded = 0, bionic = 0, complete = 0;
  field(version, header::kVersion); field(font, header::kFontId); field(compression, header::kLineCompression);
  field(spacing, header::kExtraParagraphSpacing); field(alignment, header::kParagraphAlignment);
  field(width, header::kViewportWidth); field(height, header::kViewportHeight);
  field(hyphenation, header::kHyphenationEnabled); field(embedded, header::kEmbeddedStyle);
  field(bionic, header::kBionicReadingEnabled); field(images, header::kImageRendering);
  field(complete, header::kParseComplete);
  if (version != SECTION_FILE_VERSION || complete != 1 || spacing != uint8_t(p.extraParagraphSpacing) ||
      hyphenation != uint8_t(p.hyphenationEnabled) || embedded != uint8_t(p.embeddedStyle) ||
      bionic != uint8_t(p.bionicReadingEnabled) || font != p.fontId || compression != p.lineCompression ||
      alignment != p.paragraphAlignment || width != p.viewportWidth || height != p.viewportHeight ||
      images != p.imageRendering) return std::nullopt;
  PaginationSummary result;
  uint32_t lutOffset = 0, anchorOffset = 0;
  field(result.pageCount, header::kPageCount); field(lutOffset, header::kPageLut);
  field(anchorOffset, header::kAnchorMap);
  const uint32_t size = input.size();
  if (result.pageCount > 10000 || lutOffset < header::kSize || lutOffset > size ||
      uint64_t(result.pageCount) * sizeof(uint32_t) > size - lutOffset || !input.seek(lutOffset)) return std::nullopt;
  serialization::BufferedFileReader records(input, 512);
  // Retain the ordinary loader's validation of EVERY LUT entry, but batch SD
  // reads instead of allocating an array and issuing one read per page.
  for (uint32_t i = 0; i < result.pageCount; ++i) {
    uint32_t position = 0;
    if (!records.readPod(position) || position < header::kSize || position >= lutOffset) return std::nullopt;
    if ((i & 255u) == 0) esp_task_wdt_reset();
  }
  if (startAnchor.empty()) result.startPage = 0;
  if (endAnchor.empty()) result.endPage = result.pageCount;
  if (result.startPage && result.endPage) return result;
  const uint64_t lutEnd = uint64_t(lutOffset) + uint64_t(result.pageCount) * sizeof(uint32_t);
  if (anchorOffset < lutEnd || anchorOffset >= size) return std::nullopt;
  records.seek(anchorOffset);
  uint16_t count = 0;
  if (!records.readPod(count)) return std::nullopt;
  std::string anchor;
  for (uint32_t i = 0; i < count; ++i) {
    uint16_t page = 0;
    if (!records.readString(anchor) || !records.readPod(page)) return std::nullopt;
    if (anchor == startAnchor && page < result.pageCount) result.startPage = page;
    if (anchor == endAnchor && page < result.pageCount) result.endPage = page;
    if (result.startPage && result.endPage) break;
    if ((i & 255u) == 0) esp_task_wdt_reset();
  }
  return result;
}

bool Section::loadSectionFile(const BuildParams& requested) {
  BuildParams p = requested;
  if (p.inlineFootnotePreviews) {
    auto probe = makeUniqueNoThrow<FootnotePreviews::Lookup>();
    if (!probe || !probe->open(epub->getCachePath(), epub.get(), spineIndex)) p.inlineFootnotePreviews = false;
  }
  truncatedCache = false;
  embeddedStyleFallback = false;
  uint32_t propertyHash = calculatePropertyHash(p);
  const bool previewVariant = isTargetedPreview(p);
  filePath = getSectionFilePath(propertyHash, previewVariant);

  bool usingEmbeddedStyleFallback = false;
  if (!Storage.openFileForRead("SCT", filePath, file)) {
    // Fallback: allow loading a no-CSS cache variant when embedded CSS is enabled.
    if (p.embeddedStyle) {
      BuildParams noCss = p;
      noCss.embeddedStyle = false;
      const uint32_t fallbackHash = calculatePropertyHash(noCss);
      const std::string fallbackPath = getSectionFilePath(fallbackHash, previewVariant);
      if (Storage.openFileForRead("SCT", fallbackPath, file)) {
        filePath = fallbackPath;
        usingEmbeddedStyleFallback = true;
        embeddedStyleFallback = true;
        LOG_INF("SCT", "Using no-CSS section cache fallback: %s", filePath.c_str());
      } else {
        return false;
      }
    } else {
      return false;
    }
  }

  // readPod intentionally has no status; cache headers must check every read.
  const auto readChecked = [this](auto& value) {
    return file.read(reinterpret_cast<uint8_t*>(&value), sizeof(value)) == sizeof(value);
  };
  // Match parameters
  {
    uint8_t version = 0;
    if (!readChecked(version) || version != SECTION_FILE_VERSION) {
      LOG_ERR("SCT", "Deserialization failed: Unknown version %u", version);
      clearCache();  // closes file before removal
      return false;
    }

    int fileFontId;
    uint16_t fileViewportWidth, fileViewportHeight;
    float fileLineCompression;
    bool fileExtraParagraphSpacing;
    uint8_t fileParagraphAlignment;
    bool fileHyphenationEnabled;
    bool fileEmbeddedStyle;
    bool fileBionicReadingEnabled;
    uint8_t fileImageRendering;
    bool fileParseComplete;
    if (!readChecked(fileFontId) ||
        !readChecked(fileLineCompression) ||
        !readChecked(fileExtraParagraphSpacing) ||
        !readChecked(fileParagraphAlignment) ||
        !readChecked(fileViewportWidth) ||
        !readChecked(fileViewportHeight) ||
        !readChecked(fileHyphenationEnabled) ||
        !readChecked(fileEmbeddedStyle) ||
        !readChecked(fileBionicReadingEnabled) ||
        !readChecked(fileImageRendering) ||
        !readChecked(fileParseComplete)) {
      clearCache();
      return false;
    }

    const bool embeddedStyleMatches =
        (p.embeddedStyle == fileEmbeddedStyle) || (usingEmbeddedStyleFallback && !fileEmbeddedStyle);
    if (p.fontId != fileFontId || p.lineCompression != fileLineCompression ||
        p.extraParagraphSpacing != fileExtraParagraphSpacing || p.paragraphAlignment != fileParagraphAlignment ||
        p.viewportWidth != fileViewportWidth || p.viewportHeight != fileViewportHeight ||
        p.hyphenationEnabled != fileHyphenationEnabled || !embeddedStyleMatches ||
        p.bionicReadingEnabled != fileBionicReadingEnabled || p.imageRendering != fileImageRendering) {
      LOG_ERR("SCT", "Deserialization failed: Parameters do not match");
      clearCache();  // closes file before removal
      return false;
    }

    truncatedCache = !fileParseComplete;
  }

  if (!readChecked(pageCount)) {
    clearCache();
    return false;
  }

  // Sanity check: same upper bound used by TextBlock::deserialize for word count
  if (pageCount > 10000) {
    LOG_ERR("SCT", "Deserialization failed: page count %u exceeds maximum", pageCount);
    clearCache();
    return false;
  }

  // Validate the LUT; FB2 keeps it on disk so long chapters cost no per-page RAM.
  uint32_t lutOffset = 0;
  if (!readChecked(lutOffset) || lutOffset < header::kSize || lutOffset > file.size() ||
      static_cast<uint64_t>(pageCount) * sizeof(uint32_t) > file.size() - lutOffset) {
    clearCache();
    return false;
  }
  diskLutOffset = epub->isFb2Package() ? lutOffset : 0;
  lut.clear();
  if (!diskLutOffset) lut.resize(pageCount);
  if (!file.seek(lutOffset)) {
    LOG_ERR("SCT", "Deserialization failed: seek to LUT offset %u failed", lutOffset);
    clearCache();
    return false;
  }
  for (uint32_t i = 0; i < pageCount; ++i) {
    uint32_t pos = 0;
    if (!readChecked(pos) || pos < header::kSize || pos >= lutOffset) {
      LOG_ERR("SCT", "Deserialization failed: LUT entry %u out of range [%u, %u)", pos, header::kSize, lutOffset);
      clearCache();
      return false;
    }
    if (!diskLutOffset) lut[i] = pos;
  }
  // Build TOC boundaries by scanning anchor data from the still-open file,
  // matching only the TOC anchors we need (avoids loading all anchors into memory).
  buildTocBoundariesFromFile(file);
  buildPageBreakLabelsFromFile(file);

  // File is intentionally left open; subsequent loadPageFromSectionFile() calls
  // seek within this handle instead of re-opening the file each time.
  LOG_DBG("SCT", "Deserialization succeeded: %d pages, LUT cached", pageCount);
  return true;
}

bool Section::clearCache() {
  if (file) file.close();  // Must be closed before removal on FAT32; a fresh HalFile has no SDK Impl.
  lut.clear();
  diskLutOffset = 0;
  tocBoundaries.clear();
  pageCount = 0;
  currentPage = 0;
  truncatedCache = false;

  if (filePath.empty() || !Storage.exists(filePath.c_str())) {
    LOG_DBG("SCT", "Cache does not exist, no action needed");
    return true;
  }

  if (!Storage.remove(filePath.c_str())) {
    LOG_ERR("SCT", "Failed to clear cache");
    return false;
  }

  LOG_DBG("SCT", "Cache cleared successfully");
  return true;
}

// Live state of an in-progress section build. Holds exactly the locals that span build
// phases; see docs/epubreader-control-flow-refactor.md §2.7. Held by Section as a
// unique_ptr so its address (and thus visitor's completePageFn lut capture) is stable
// across phase calls and, later, across loop ticks.
// Short-lived staging index. It is removed on success, failure and cancellation;
// its contents are copied into the established section-cache format at finalize.
class SectionIndexSpool {
 public:
  FsFile writer;
  std::string path;
  std::unique_ptr<serialization::BufferedFileWriter> buffered;
  bool healthy = true;
  ~SectionIndexSpool() {
    buffered.reset();
    if (writer) writer.close();
    if (!path.empty()) Storage.remove(path.c_str());
  }
  bool open(const std::string& value) {
    path = value;
    if (!Storage.openFileForWrite("SCTIDX", path, writer)) return false;
    buffered.reset(new (std::nothrow) serialization::BufferedFileWriter(writer, 512));
    return static_cast<bool>(buffered);
  }
  template <typename T> bool append(const T& value) {
    healthy = healthy && buffered && buffered->writePod(value);
    return healthy;
  }
  bool appendBytes(const std::string& value) {
    healthy = healthy && buffered && buffered->write(value.data(), value.size());
    return healthy;
  }
  bool flush() {
    healthy = healthy && buffered && buffered->flush();
    if (healthy) writer.flush();
    return healthy;
  }
  bool copyTo(FsFile& output) {
    if (!flush()) return false;
    FsFile input;
    if (!Storage.openFileForRead("SCTIDX", path, input)) return false;
    uint8_t buffer[512];
    size_t remaining = writer.position();
    while (remaining > 0) {
      if (CooperativeAbort::shouldAbortLongTask()) {
        CooperativeAbort::markAborted();
        return false;
      }
      const size_t n = std::min(remaining, sizeof(buffer));
      if (input.read(buffer, n) != static_cast<int>(n) || output.write(buffer, n) != n) return false;
      remaining -= n;
      if (remaining % (8 * 1024) < sizeof(buffer)) esp_task_wdt_reset();
    }
    return true;
  }
  bool readOffset(uint16_t page, uint32_t& offset) {
    if (!flush()) return false;
    FsFile input;
    return Storage.openFileForRead("SCTIDX", path, input) &&
           input.seek(static_cast<uint32_t>(page) * sizeof(uint32_t)) &&
           input.read(&offset, sizeof(offset)) == sizeof(offset);
  }
};

struct Section::BuildState {
  BuildParams params;
  std::function<void(int)> progressFn;
  uint32_t propertyHash = 0;
  std::string localPath;
  std::string contentBase;
  std::string imageBasePath;
  size_t inflatedSize = 0;
  // The spine entry's ZIP central-directory stat, resolved once in setup via Epub's per-book
  // cache (one central-dir walk for the whole book) so the parse's EntryReader::open skips the
  // per-spine linear central-directory scan that dominated the compile. Valid when statValid.
  ZipFile::FileStatSlim spineStat = {};
  bool statValid = false;
  CssParser* cssParser = nullptr;
  std::vector<uint32_t> lut;
  bool diskIndices = false;
  bool indexOk = true;
  uint32_t paragraphCount = 0;
  uint32_t anchorCount = 0;
  SectionIndexSpool pageIndex;
  SectionIndexSpool paragraphIndex;
  SectionIndexSpool anchorIndex;
  std::unique_ptr<ChapterHtmlSlimParser> visitor;
  // Live ZIP-side state of the parse, created on the first runBuildParse call and
  // released the moment the compressed stream is exhausted. zip must outlive reader
  // (reader holds a reference to it). chunkBuf (PARSE_CHUNK_BYTES) is the feed buffer —
  // heap because it must survive across slices. The inflate ring inside the reader is
  // sized to the entry (≤32 KB).
  // Active scratch arena: either ownedArena (heap-backed, resident builds) or an
  // external region supplied by the caller — the borrowed secondary framebuffer
  // (see Section::setExternalBuildScratch). Set once by initArena(). Declared
  // BEFORE zip/reader: members destroy in reverse order, and the reader's
  // teardown releases into the arena, so owned storage must outlive both.
  std::unique_ptr<BuildArena> ownedArena;
  BuildArena* arena = nullptr;
  // External region is large enough to also host the reader's readBuf + ring
  // directly (no separate entry-sized zipArena needed).
  bool sharedZipScope = false;
  bool initArena(BuildArena* external) {
    if (external && external->valid()) {
      external->reset();  // fresh build: reclaim any previous build's cursor
      arena = external;
    } else {
      ownedArena = makeUniqueNoThrow<BuildArena>(SCT_PARSE_ARENA_BYTES);
      if (!ownedArena || !ownedArena->valid()) return false;
      arena = ownedArena.get();
    }
    return true;
  }
  // Entry-sized arena hosting the EntryReader's readBuf + inflate ring during
  // phase (a) only, when the main arena is too small to host them (heap-backed
  // resident builds). Created at reader-open time — the ring is entry-sized, so
  // a fixed prealloc would demand a ~44 KB contiguous block that resident
  // builds (contig ~29 KB while reading) cannot provide.
  std::unique_ptr<BuildArena> zipArena;
  // Peak use of the (destroyed-by-log-time) zipArena, for the done-telemetry.
  uint32_t zipArenaHighWater = 0;
  std::unique_ptr<ZipFile> zip;
  std::unique_ptr<ZipFile::EntryReader> reader;
  // Raw view of the feed buffer, backed by the build arena. Managed exclusively
  // through the lifecycle methods below.
  uint8_t* chunkBuf = nullptr;
  BuildArena::Block chunkBlock;
  BuildArena::Block extractGrowBlock;
  uint8_t* baseChunkBuf = nullptr;
  void dropZipArena() {
    if (!zipArena) return;
    zipArenaHighWater = static_cast<uint32_t>(zipArena->highWater());
    zipArena.reset();
  }
  // Capacity of chunkBuf during phase (a). Grown to EXTRACT_CHUNK_BYTES once the inflate ring is
  // allocated (see runBuildParse); stays PARSE_CHUNK_BYTES if that grow fails or on the reused-HTML
  // path. Phase (b) always feeds PARSE_CHUNK_BYTES and chunkBuf is shrunk back before it runs.
  size_t extractCap = PARSE_CHUNK_BYTES;

  // --- chunk feed-buffer lifecycle ---
  // Base allocation (PARSE_CHUNK_BYTES). False on OOM (arena invalid).
  bool allocChunk() {
    chunkBlock = arena->reserveBlock();
    chunkBuf = static_cast<uint8_t*>(arena->alloc(PARSE_CHUNK_BYTES));
    baseChunkBuf = chunkBuf;
    extractCap = PARSE_CHUNK_BYTES;
    return chunkBuf != nullptr;
  }
  // Best-effort grow for phase (a): on success chunkBuf/extractCap switch to the
  // larger buffer; on failure the base buffer is kept (extraction just runs slower).
  void growChunkForExtract() {
    // Preallocated arena: the grow consumes no heap, so no free-heap gate needed.
    extractGrowBlock = arena->reserveBlock();
    if (auto* grown = static_cast<uint8_t*>(arena->alloc(EXTRACT_CHUNK_BYTES))) {
      chunkBuf = grown;
      extractCap = EXTRACT_CHUNK_BYTES;
    } else {
      arena->release(extractGrowBlock);
    }
  }
  // Shrink back to PARSE_CHUNK_BYTES before phase (b) by releasing the extraction
  // scope; fails only if the block is no longer the newest live reservation.
  bool shrinkChunkAfterExtract() {
    if (extractCap == PARSE_CHUNK_BYTES) return true;
    if (!arena->release(extractGrowBlock)) return false;
    chunkBuf = baseChunkBuf;
    extractCap = PARSE_CHUNK_BYTES;
    return true;
  }
  void dropChunk() {
    if (extractGrowBlock.valid()) arena->release(extractGrowBlock);
    arena->release(chunkBlock);
    baseChunkBuf = nullptr;
    chunkBuf = nullptr;
  }
  ~BuildState() {
    if (extractGrowBlock.valid()) arena->release(extractGrowBlock);
    reader.reset();
    if (chunkBlock.valid()) arena->release(chunkBlock);
  }
  bool parseStarted = false;
  // Two-phase sliced parse, latched at the first parse call (so a build started in the
  // background stays on this path when the foreground resumes it with budget 0):
  //   (a) extract — EntryReader slices inflate the entry to tempPath on SD, then ALL
  //       ZIP state (ring + scratch + handles) is released;
  //   (b) parse — slices read tempPath and feed the visitor with no ZIP memory resident.
  // This keeps the inflate ring and the parser's layout working set from ever being
  // live at the same time, which is what made background builds impossible on ~68 KB
  // of reading heap. Blocking builds (budget 0 from the start) stream directly instead:
  // they run with the secondary framebuffer released and don't need the split or the
  // extra SD round-trip.
  bool useTempExtract = false;
  bool extractDone = false;
  bool previewBlockScanDone = false;
  // True when tempPath is the book-keyed HTML cache opened for READ (reused, not produced this
  // build): phase (a) is skipped and the cache is kept on cleanup rather than deleted.
  bool reusedHtml = false;
  FsFile tempFile;
  std::string tempPath;
  size_t tempBytesFed = 0;
  // Disk-backed book-level footnote preview lookup (footnotes.bin), opened at setup when
  // the build wants inline previews. Owned here so the visitor's non-owning pointer stays
  // valid across build slices.
  std::unique_ptr<FootnotePreviews::Lookup> footnotePreviewLookup;
  // Property hash of the params as requested by the caller, before any low-heap CSS
  // downgrade. Lets stepSectionBuild detect a stale partial build (variant changed)
  // without a heap-forced no-CSS build reading as a mismatch against its own request.
  uint32_t requestedHash = 0;
  // Parse-result flags, set by runBuildParse and consumed by runBuildFinalize.
  bool streamOk = false;
  bool finalizeOk = false;
  bool parserStreamOk = false;
  // Coarse timing for the summary log; per-phase wall clock (parseMs accumulates across slices).
  uint32_t totalStartMs = 0;
  uint32_t setupMs = 0;
  uint32_t parseMs = 0;
};

// Out-of-line (see header): both need the complete BuildState type, and the dtor must
// not leave a partially written cache file behind when a Section dies with a build in
// flight (book close, activity exit) — its header was never patched with offsets.
Section::Section(const std::shared_ptr<Epub>& epub, const int spineIndex, GfxRenderer& renderer)
    : epub(epub), spineIndex(spineIndex), renderer(renderer) {}
Section::~Section() { abortSectionBuild(); }

Section::BuildPhaseResult Section::runBuildSetup(BuildState& st) {
  liveTocTargets_.clear();
  liveTocInitialized_ = false;
  tocBuildAnchorCursor_ = 0;
  tocBuildCompactCursor_ = 0;
  tocBoundaries.clear();
  // Gather may fail or be cancelled. Never publish plain pages under the
  // preview-enabled cache key: once gather succeeds that would be a false hit.
  // Open before selecting paths/creating files, and retain this exact lookup
  // through parsing so a later allocation failure cannot silently change output.
  if (st.params.inlineFootnotePreviews) {
    st.footnotePreviewLookup = makeUniqueNoThrow<FootnotePreviews::Lookup>();
    if (!st.footnotePreviewLookup || !st.footnotePreviewLookup->open(epub->getCachePath(), epub.get(), spineIndex)) {
      st.params.inlineFootnotePreviews = false;
      st.footnotePreviewLookup.reset();
      LOG_DBG("SCT", "Footnote source unavailable; using preview-off cache variant");
    }
  }
  const BuildParams& p = st.params;
  st.propertyHash = calculatePropertyHash(p);
  filePath = getSectionFilePath(st.propertyHash, isTargetedPreview(p));

  st.localPath = epub->getSpineItem(spineIndex).href;
  LOG_INF("SCT", "createSectionFile spine=%d start: %s (free=%lu)", spineIndex, st.localPath.c_str(),
          esp_get_free_heap_size());

  // Create cache directory if it doesn't exist. FB2 also uses it for the
  // lazily rendered XHTML source shared by all layout variants.
  {
    const auto sectionsDir = epub->getCachePath() + "/sections";
    Storage.mkdir(sectionsDir.c_str());
  }

  // Get inflated size up-front so the parser can choose progress granularity. Resolve the
  // spine's ZIP stat once here (via Epub's per-book cache) and reuse it for the parse's
  // EntryReader::open, so we scan the central directory once per book instead of once per
  // spine open (the compile's dominant cost, measured). uncompressedSize doubles as the
  // inflated size — no separate getSpineItemInflatedSize scan.
  const uint32_t phaseSetupStart = millis();
  watchedBuildPage_.reset();
  watchedAnchorCursor_ = 0;
  watchedCompactAnchorCursor_ = 0;
  st.inflatedSize = 0;
  if (epub->isFb2Package()) {
    // Paperio's parser is resumable and expects a seekable source. Materialise
    // only the requested virtual chapter into the existing book-keyed XHTML
    // cache, then feed it through the unchanged sliced parser/arena pipeline.
    const std::string htmlCachePath = getSectionHtmlCachePath();
    if (!Storage.exists(htmlCachePath.c_str())) {
      // The FB2 converter emits many small tags and text fragments. Buffer them
      // before SD writes and publish the file only after rendering and close succeed.
      class ChapterOutput final : public Print {
       public:
        explicit ChapterOutput(FsFile& file) : writer_(file, 2048) {}
        size_t write(uint8_t byte) override { return write(&byte, 1); }
        size_t write(const uint8_t* data, size_t size) override {
          good_ = good_ && writer_.write(data, size);
          return good_ ? size : 0;
        }
        bool finish() { return good_ && writer_.flush(); }

       private:
        serialization::BufferedFileWriter writer_;
        bool good_ = true;
      };

      const std::string stagingPath = htmlCachePath + ".part";
      FsFile rendered;
      if (!Storage.openFileForWrite("SCT", stagingPath, rendered)) {
        return BuildPhaseResult::Failed;
      }
      bool complete;
      {
        ChapterOutput output(rendered);
        complete = Fb2::renderChapterOnDemand(epub->getCachePath(), spineIndex, output, nullptr) && output.finish();
      }
      const bool closed = rendered.close();
      if (!complete || !closed || !Storage.rename(stagingPath.c_str(), htmlCachePath.c_str())) {
        Storage.remove(stagingPath.c_str());
        LOG_ERR("SCT", "Failed to render FB2 chapter %d", spineIndex);
        return BuildPhaseResult::Failed;
      }
    }
    FsFile rendered;
    if (!Storage.openFileForRead("SCT", htmlCachePath, rendered) || rendered.isDirectory()) {
      return BuildPhaseResult::Failed;
    }
    st.inflatedSize = rendered.size();
    rendered.close();
    st.statValid = false;
  } else {
    st.statValid = epub->getSpineItemStat(spineIndex, &st.spineStat);
    if (st.statValid) {
      st.inflatedSize = st.spineStat.uncompressedSize;
    } else if (!epub->getSpineItemInflatedSize(spineIndex, &st.inflatedSize)) {
      LOG_ERR("SCT", "Failed to get inflated size for %s", st.localPath.c_str());
      return BuildPhaseResult::Failed;
    }
  }

  // Reset build state — createSectionFile may be called on a Section that previously
  // loaded a cache (e.g. fallback no-CSS file). pageCount must start at 0 so that
  // onPageComplete() numbering and paragraphLutPerPage stay in lockstep.
  // A lightweight pagination-cache miss has never opened this handle. The SDK
  // asserts on close(default HalFile), unlike close(an already closed Impl).
  if (file) file.close();
  pageCount = 0;
  this->lut.clear();
  diskLutOffset = 0;
  cssLowHeapDegraded_ = false;

  if (!Storage.openFileForWrite("SCT", filePath, file)) {
    return BuildPhaseResult::Failed;
  }
  writeSectionFileHeader(p.fontId, p.lineCompression, p.extraParagraphSpacing, p.paragraphAlignment, p.viewportWidth,
                         p.viewportHeight, p.hyphenationEnabled, p.embeddedStyle, p.bionicReadingEnabled,
                         p.imageRendering);
  st.lut.clear();
  st.diskIndices = epub->isFb2Package();
  if (st.diskIndices &&
      (!st.pageIndex.open(filePath + ".pages.tmp") ||
       !st.paragraphIndex.open(filePath + ".paragraphs.tmp") ||
       !st.anchorIndex.open(filePath + ".anchors.tmp"))) {
    file.close();
    Storage.remove(filePath.c_str());
    return BuildPhaseResult::Failed;
  }

  // Derive the content base directory and image cache path prefix for the parser
  size_t lastSlash = st.localPath.find_last_of('/');
  st.contentBase = (lastSlash != std::string::npos) ? st.localPath.substr(0, lastSlash + 1) : "";
  st.imageBasePath = getImageBasePath(st.propertyHash);

  st.cssParser = nullptr;
  if (p.embeddedStyle) {
    st.cssParser = epub->getCssParser();
    if (st.cssParser) {
      // Phase-2: a build running in the BORROWED secondary framebuffer (external arena) has
      // ~52 KB less heap than a released build, so resolve CSS out of the arena instead of the
      // heap — resident {hash,style} ruleset when it fits, else an arena-backed index — with the
      // hot cache off and a lower floor, so the resolver doesn't self-degrade and force a
      // released rebuild. Set deterministically (not just when external) so the shared per-epub
      // parser never carries a stale lean flag into an owned/heap-backed build.
      const bool externalArena = st.arena && st.arena != st.ownedArena.get();
      st.cssParser->setIndexArena(externalArena ? st.arena : nullptr);
      st.cssParser->setLeanResolve(externalArena);
      if (!st.cssParser->loadFromCache()) {
        LOG_ERR("SCT", "Failed to load CSS from cache");
      }
      st.cssParser->resetResolveStats();
    }
  }

  // Collect TOC anchors for this spine so the parser can insert page breaks at chapter boundaries
  std::vector<std::string> tocAnchors;
  const int startTocIndex = epub->getTocIndexForSpineIndex(spineIndex);
  if (startTocIndex >= 0) {
    for (int i = startTocIndex; i < epub->getTocItemsCount(); i++) {
      auto entry = epub->getTocItem(i);
      if (entry.href.empty() && entry.spineIndex < 0) continue;
      if (entry.spineIndex != spineIndex) break;
      if (!entry.anchor.empty()) {
        tocAnchors.push_back(std::move(entry.anchor));
      }
    }
  }

  // Load printed-page list entries (NCX <pageList> or EPUB 3 nav page-list) for this
  // chapter's href, if any. Format: u16 count, then per entry: writeString(href),
  // writeString(anchor), writeString(label).
  std::vector<std::pair<std::string, std::string>> externalPageBreakAnchors;
  {
    const auto pageListPath = epub->getCachePath() + "/pagelist.bin";
    FsFile pageListFile;
    if (Storage.exists(pageListPath.c_str()) && Storage.openFileForRead("SCT", pageListPath, pageListFile)) {
      uint16_t count = 0;
      serialization::readPod(pageListFile, count);
      for (uint16_t i = 0; i < count; i++) {
        std::string href, anchor, label;
        serialization::readString(pageListFile, href);
        serialization::readString(pageListFile, anchor);
        serialization::readString(pageListFile, label);
        if (href == st.localPath) {
          externalPageBreakAnchors.emplace_back(std::move(anchor), std::move(label));
        }
      }
      pageListFile.close();
    }
  }

  // The visitor's completePageFn captures st: BuildState lives in a stable unique_ptr,
  // so this reference is valid for the visitor's whole lifetime, including across slices.
  st.visitor = std::make_unique<ChapterHtmlSlimParser>(
      epub, renderer, p.fontId, p.lineCompression, p.extraParagraphSpacing, p.paragraphAlignment, p.viewportWidth,
      p.viewportHeight, p.hyphenationEnabled, p.fontSizeNormalization, p.bionicReadingEnabled,
      [this, &st](std::unique_ptr<Page> page) {
        if (!st.indexOk) return;
        const uint32_t offset = this->onPageComplete(std::move(page));
        if (st.diskIndices) {
          st.indexOk = offset != 0 && offset != UINT32_MAX && st.pageIndex.append(offset);
        } else {
          st.lut.emplace_back(offset);
        }
      },
      p.embeddedStyle, st.contentBase, st.imageBasePath, p.imageRendering, std::move(tocAnchors), st.progressFn,
      st.cssParser, epub->getImageManifest(), p.previewAnchor, p.previewMaxPages);
  if (st.diskIndices) {
    st.visitor->setIndexWriters(
        [&st](uint32_t offset, uint16_t paragraph, uint16_t listItem) {
          st.indexOk = st.indexOk && st.paragraphIndex.append(offset) &&
                       st.paragraphIndex.append(paragraph) && st.paragraphIndex.append(listItem);
          if (st.indexOk) ++st.paragraphCount;
          return st.indexOk;
        },
        [this, &st](const std::string& anchor, uint16_t page) {
          const uint32_t size = anchor.size();
          st.indexOk = st.indexOk && st.anchorCount < UINT16_MAX &&
                       size <= serialization::MAX_STRING_LENGTH &&
                       st.anchorIndex.append(size) && st.anchorIndex.appendBytes(anchor) &&
                       st.anchorIndex.append(page);
          if (st.indexOk) {
            ++st.anchorCount;
            if (!watchedBuildPage_ && !watchedBuildAnchor_.empty() && anchor == watchedBuildAnchor_) {
              watchedBuildPage_ = page;
            }
          }
          return st.indexOk;
        });
  }
  st.visitor->setExternalPageBreakAnchors(std::move(externalPageBreakAnchors));
  st.visitor->setFontSizeLadder(p.fontSizeLadder);
  Hyphenator::setPreferredLanguage(epub->getLanguage());

  // A valid empty cache needs no per-link lookup; a failed lookup was already
  // downgraded before the effective property hash and image paths were chosen.
  if (st.footnotePreviewLookup && st.footnotePreviewLookup->isOpen()) {
    st.visitor->setInlineFootnotePreviews(st.footnotePreviewLookup.get());
  }

  if (!st.visitor->setup(st.inflatedSize)) {
    LOG_ERR("SCT", "Failed to set up chapter parser");
    file.close();
    Storage.remove(filePath.c_str());
    if (st.cssParser) {
      st.cssParser->clear();
    }
    return BuildPhaseResult::Failed;
  }
  st.setupMs = millis() - phaseSetupStart;
  LOG_INF("SCT", "createSectionFile spine=%d setup done: %ums (inflatedSize=%u free=%lu)", spineIndex, st.setupMs,
          static_cast<uint32_t>(st.inflatedSize), esp_get_free_heap_size());
  return BuildPhaseResult::Ok;
}

Section::BuildPhaseResult Section::runBuildParse(BuildState& st, const uint32_t budgetMs) {
  const uint32_t sliceStart = millis();
  const auto overBudget = [&] { return budgetMs != 0 && millis() - sliceStart >= budgetMs; };
  const auto yieldSlice = [&] {
    st.parseMs += millis() - sliceStart;
    return BuildPhaseResult::More;
  };
  bool streamFailed = false;

  if (!st.parseStarted) {
    st.parseStarted = true;
    // The parse always feeds the visitor from a temp SD file (phase b); chunkBuf is its read
    // buffer, so allocate it whether the cached HTML is reused or produced now.
    if (!st.allocChunk()) {
      LOG_ERR("SCT", "Failed to allocate parse chunk buffer (free=%lu)", esp_get_free_heap_size());
      streamFailed = true;
    }

    // Book-keyed unzipped-HTML cache (adapted from crosspoint-reader PR #2452 by GitHub user
    // itsthisjustin): the spine's
    // inflated XHTML keyed on the spine alone, NOT on render properties. If a valid one exists,
    // read it directly and skip the (multi-second on a big spine) ZIP inflation — the win across
    // settings changes and rebuilds. A size mismatch means it is stale/partial (e.g. interrupted
    // by power loss); drop it and re-inflate.
    const std::string htmlCachePath = getSectionHtmlCachePath();
    if (!streamFailed && st.inflatedSize > 0 && Storage.exists(htmlCachePath.c_str()) &&
        Storage.openFileForRead("SCT", htmlCachePath, st.tempFile)) {
      if (st.tempFile.size() == st.inflatedSize) {
        st.useTempExtract = true;
        st.extractDone = true;  // phase (a) inflation skipped
        st.reusedHtml = true;   // keep the cache on cleanup rather than deleting it
        st.tempPath = htmlCachePath;
        LOG_INF("SCT", "createSectionFile spine=%d reusing cached HTML (%u bytes, free=%lu)", spineIndex,
                static_cast<uint32_t>(st.inflatedSize), esp_get_free_heap_size());
      } else {
        st.tempFile.close();
        Storage.remove(htmlCachePath.c_str());
      }
    }

    // No usable cache: inflate the entry to the book-level HTML cache (phase a) so it is produced
    // once and reused thereafter. Always two-phase now (even the blocking path) so every build
    // populates the cache; the inflate ring is released before parsing, so the blocking path —
    // which runs with the secondary framebuffer released — stays within heap.
    if (!streamFailed && !st.reusedHtml) {
      st.useTempExtract = true;
      // Heap, not stack: must survive across slices. Ring (≤32 KB, sized to the entry) +
      // PARSE_CHUNK_BYTES scratch — net-neutral vs the old one-shot path.
      st.zip.reset(new (std::nothrow) ZipFile(epub->getPath()));
      if (st.zip) {
        epub->primeZip(*st.zip);  // reuse the book's cached EOCD details (skip the rescan)
        const size_t zipArenaBytes =
            PARSE_CHUNK_BYTES + InflateReader::ringSizeFor(st.inflatedSize) + 2 * alignof(std::max_align_t);
        // External region (borrowed framebuffer) with room for the ZIP scope:
        // host readBuf + ring directly in the main arena — the whole extract
        // phase then touches the heap not at all.
        if (st.arena && st.arena != st.ownedArena.get() &&
            st.arena->capacity() - st.arena->used() >= zipArenaBytes + EXTRACT_CHUNK_BYTES) {
          st.sharedZipScope = true;
          st.reader.reset(new (std::nothrow) ZipFile::EntryReader(*st.zip, PARSE_CHUNK_BYTES, st.arena));
        } else {
          // Heap-backed: one entry-sized block for the reader's readBuf + ring,
          // alive only through phase (a) — a single scope the reader releases.
          st.zipArena = makeUniqueNoThrow<BuildArena>(zipArenaBytes);
          if (st.zipArena && st.zipArena->valid()) {
            st.reader.reset(new (std::nothrow) ZipFile::EntryReader(*st.zip, PARSE_CHUNK_BYTES, st.zipArena.get()));
          } else {
            LOG_ERR("SCT", "Failed to allocate ZIP arena (%u bytes, free=%lu)", static_cast<uint32_t>(zipArenaBytes),
                    esp_get_free_heap_size());
            st.zipArena.reset();
          }
        }
      }
      if (!st.reader) {
        LOG_ERR("SCT", "Failed to allocate entry reader (%u bytes scratch, free=%lu)",
                static_cast<uint32_t>(PARSE_CHUNK_BYTES), esp_get_free_heap_size());
        streamFailed = true;
      } else {
        // Prefer the stat resolved in setup (skips the per-spine central-directory scan);
        // fall back to the by-name open when the cache was unavailable for this spine.
        const bool opened = st.statValid ? st.reader->open(st.spineStat)
                                         : st.reader->open(FsHelpers::normalisePath(st.localPath).c_str());
        if (!opened) {
          streamFailed = true;  // EntryReader::open already logged the cause
        } else {
          // The inflate ring is now allocated (open() took its ~32 KB contiguous block first). Only
          // now grow the extraction feed buffer, so a bigger buffer draws from the remainder and can
          // never starve the ring (the OOM->blocking regression this replaced). Best-effort: on
          // failure the 1 KB buffer is kept and extraction runs slower. Shrunk back after phase (a).
          // Arena scoping lives inside the method.
          st.growChunkForExtract();
        }
      }
      if (!streamFailed) {
        st.tempPath = htmlCachePath;
        if (!Storage.openFileForWrite("SCT", st.tempPath, st.tempFile)) {
          streamFailed = true;
        }
      }
    }
  }

  // Phase (a), sliced path only: inflate the entry to a temp SD file, then release all
  // ZIP state. Keeps the ring and the parser's layout working set temporally disjoint.
  if (!streamFailed && st.useTempExtract && !st.extractDone) {
    bool done = false;
#ifdef BENCH_EXTRACT_PROFILE
    LOG_INF("SCT", "spine=%d EXTRACTPROF prelude=%ums (zip open + entry seek + file open)", spineIndex,
            static_cast<uint32_t>(millis() - sliceStart));
    uint32_t inflateUs = 0, writeUs = 0;
#endif
    while (!done) {
      size_t produced = 0;
#ifdef BENCH_EXTRACT_PROFILE
      const int64_t ti = esp_timer_get_time();
#endif
      if (!st.reader->step(st.chunkBuf, st.extractCap, &produced, &done)) {
        streamFailed = true;
        break;
      }
#ifdef BENCH_EXTRACT_PROFILE
      inflateUs += static_cast<uint32_t>(esp_timer_get_time() - ti);
      const int64_t tw = esp_timer_get_time();
#endif
      if (produced > 0 && st.tempFile.write(st.chunkBuf, produced) != produced) {
        LOG_ERR("SCT", "Failed to write extracted XHTML to %s", st.tempPath.c_str());
        streamFailed = true;
        break;
      }
#ifdef BENCH_EXTRACT_PROFILE
      writeUs += static_cast<uint32_t>(esp_timer_get_time() - tw);
#endif
      if (!done && overBudget()) {
        return yieldSlice();
      }
    }
#ifdef BENCH_EXTRACT_PROFILE
    LOG_INF("SCT", "spine=%d EXTRACTPROF inflate=%ums sd_write=%ums", spineIndex, inflateUs / 1000, writeUs / 1000);
    const int64_t tClose = esp_timer_get_time();
#endif
    if (!streamFailed && st.reader->bytesProduced() != st.inflatedSize) {
      LOG_ERR("SCT", "Decompressed size mismatch (expected %u, got %u)", static_cast<uint32_t>(st.inflatedSize),
              static_cast<uint32_t>(st.reader->bytesProduced()));
      streamFailed = true;
    }
    // Release the extraction scope before closing the nested ZIP block, so the
    // reader's arena block stays the newest live reservation (LIFO release order).
    if (!st.shrinkChunkAfterExtract()) {
      LOG_ERR("SCT", "Failed to release extraction buffer block");
      streamFailed = true;
    }
    st.reader.reset();
    st.zip.reset();
    st.dropZipArena();
    st.tempFile.flush();
    st.tempFile.close();
    st.extractDone = true;
    if (!streamFailed) {
      if (!Storage.openFileForRead("SCT", st.tempPath, st.tempFile)) {
        streamFailed = true;
      } else {
#ifdef BENCH_EXTRACT_PROFILE
        LOG_INF("SCT", "spine=%d EXTRACTPROF fileops=%ums (flush/close/reopen)", spineIndex,
                static_cast<uint32_t>((esp_timer_get_time() - tClose) / 1000));
#endif
        LOG_INF("SCT", "createSectionFile spine=%d extracted %u bytes to temp (free=%lu)", spineIndex,
                static_cast<uint32_t>(st.inflatedSize), esp_get_free_heap_size());
        if (overBudget()) {
          return yieldSlice();
        }
      }
    }
  }

  // CrossInk-compatible targeted-preview prepass: resolve an inline anchor to
  // its enclosing paragraph/block before the real layout pass. The decompressed
  // XHTML is already cached on SD, and preview builds are blocking, so this adds
  // no extra ZIP state and only reuses the existing 1 KB arena buffer.
  if (!streamFailed && st.useTempExtract && st.extractDone && !st.previewBlockScanDone &&
      !st.params.previewAnchor.empty() && st.params.previewMaxPages > 0) {
    PreviewBlockLocator locator(st.params.previewAnchor.c_str(), isPreviewBlockTag);
    bool scanOk = locator.ok();
    while (scanOk && !locator.done()) {
      const int n = st.tempFile.read(st.chunkBuf, PARSE_CHUNK_BYTES);
      if (n < 0) {
        scanOk = false;
        break;
      }
      if (n == 0) break;
      scanOk = locator.feed(st.chunkBuf, static_cast<size_t>(n));
    }
    if (scanOk && !locator.done()) scanOk = locator.finalize();
    const uint32_t previewStartOrdinal = scanOk ? locator.startOrdinal() : 0;
    st.visitor->setPreviewStartOrdinal(previewStartOrdinal);
    if (previewStartOrdinal != 0) {
      LOG_DBG("SCT", "Preview anchor '%s' begins at element #%u", st.params.previewAnchor.c_str(),
              static_cast<unsigned>(previewStartOrdinal));
    } else {
      LOG_DBG("SCT", "Preview block not resolved for '%s'; using exact anchor", st.params.previewAnchor.c_str());
    }
    if (!st.tempFile.seek(0)) {
      LOG_ERR("SCT", "Failed to rewind XHTML after preview block scan");
      streamFailed = true;
    }
    st.tempBytesFed = 0;
    st.previewBlockScanDone = true;
  }

  // Phase (b): feed the visitor — from the temp file (sliced path, no ZIP state live)
  // or straight from the inflate stream (blocking path). Inline footnote previews need
  // no prepass here: the visitor resolves them against the book-level footnotes.bin
  // lookup opened in runBuildSetup.
  if (!streamFailed) {
    if (st.useTempExtract) {
#ifdef BENCH_EXTRACT_PROFILE
      uint32_t sdReadUs = 0, visitorUs = 0;
#endif
      while (true) {
#ifdef BENCH_EXTRACT_PROFILE
        const int64_t tr = esp_timer_get_time();
#endif
        const int n = st.tempFile.read(st.chunkBuf, PARSE_CHUNK_BYTES);
#ifdef BENCH_EXTRACT_PROFILE
        sdReadUs += static_cast<uint32_t>(esp_timer_get_time() - tr);
#endif
        if (n < 0) {
          LOG_ERR("SCT", "Failed to read extracted XHTML from %s", st.tempPath.c_str());
          streamFailed = true;
          break;
        }
        if (n == 0) {
          break;
        }
        st.tempBytesFed += static_cast<size_t>(n);
        // A short write means the parser failed mid-stream (it returns 0 after an
        // internal error) — same abort the one-shot readFileToStream path performed.
#ifdef BENCH_EXTRACT_PROFILE
        const int64_t tv = esp_timer_get_time();
#endif
        const size_t wrote = st.visitor->write(st.chunkBuf, static_cast<size_t>(n));
#ifdef BENCH_EXTRACT_PROFILE
        visitorUs += static_cast<uint32_t>(esp_timer_get_time() - tv);
#endif
        if (wrote != static_cast<size_t>(n)) {
          streamFailed = true;
          break;
        }
        if (st.visitor->previewComplete()) {
          break;
        }
        if (overBudget()) {
          return yieldSlice();
        }
      }
#ifdef BENCH_EXTRACT_PROFILE
      LOG_INF("SCT", "spine=%d PARSEPROF sd_read=%ums visitor=%ums", spineIndex, sdReadUs / 1000, visitorUs / 1000);
#endif
      if (!streamFailed && !st.visitor->previewComplete() && st.tempBytesFed != st.inflatedSize) {
        LOG_ERR("SCT", "Extracted size mismatch (expected %u, fed %u)", static_cast<uint32_t>(st.inflatedSize),
                static_cast<uint32_t>(st.tempBytesFed));
        streamFailed = true;
      }
    } else {
      bool done = false;
      while (!done) {
        size_t produced = 0;
        if (!st.reader->step(st.chunkBuf, PARSE_CHUNK_BYTES, &produced, &done)) {
          streamFailed = true;
          break;
        }
        if (produced > 0 && st.visitor->write(st.chunkBuf, produced) != produced) {
          streamFailed = true;
          break;
        }
        if (st.visitor->previewComplete()) {
          break;
        }
      }
      if (!streamFailed && !st.visitor->previewComplete() && st.reader->bytesProduced() != st.inflatedSize) {
        LOG_ERR("SCT", "Decompressed size mismatch (expected %u, got %u)", static_cast<uint32_t>(st.inflatedSize),
                static_cast<uint32_t>(st.reader->bytesProduced()));
        streamFailed = true;
      }
    }
  }

  // Stream exhausted or failed — wrap up the phase exactly as the one-shot path did.
  // Release the ZIP-side state (no-ops on the sliced path, which dropped it after
  // extraction) and the temp file before the visitor finalizes.
  if (!st.shrinkChunkAfterExtract()) streamFailed = true;
  st.reader.reset();
  st.zip.reset();
  st.dropZipArena();
  st.dropChunk();
  if (st.tempFile) {
    st.tempFile.close();
  }
  if (!st.tempPath.empty()) {
    // tempPath is the book-keyed HTML cache. Keep it so later rebuilds skip inflation: when we
    // reused it, and when we produced a complete one (stream OK). Only delete a cache WE produced
    // if the stream failed — it may be partial/corrupt (a leftover is otherwise caught by the
    // size check on the next reuse, so it would just be re-inflated).
    if (!st.reusedHtml && streamFailed) {
      Storage.remove(st.tempPath.c_str());
    }
    st.tempPath.clear();
  }
  st.streamOk = !streamFailed;
#ifdef BENCH_EXTRACT_PROFILE
  const int64_t tFin = esp_timer_get_time();
#endif
  st.finalizeOk = st.visitor->finalize();
#ifdef BENCH_EXTRACT_PROFILE
  LOG_INF("SCT", "spine=%d EXTRACTPROF finalize=%ums", spineIndex,
          static_cast<uint32_t>((esp_timer_get_time() - tFin) / 1000));
#endif
  st.parserStreamOk = st.visitor->streamSucceeded();
  if (st.cssParser) {
    st.cssParser->logResolveStats(st.localPath.c_str());
    // Latch before Finalize clears the parser (which resets its stats): lowHeapSkips
    // means pages were cached with styles silently missing.
    cssLowHeapDegraded_ = st.cssParser->getResolveStats().lowHeapSkips > 0;
  }
  st.parseMs += millis() - sliceStart;
  LOG_INF("SCT", "createSectionFile spine=%d parse done: %ums pages=%u (stream=%d finalize=%d parser=%d free=%lu)",
          spineIndex, st.parseMs, pageCount, st.streamOk ? 1 : 0, st.finalizeOk ? 1 : 0, st.parserStreamOk ? 1 : 0,
          esp_get_free_heap_size());
  return BuildPhaseResult::Ok;
}

Section::BuildPhaseResult Section::runBuildFinalize(BuildState& st) {
  ChapterHtmlSlimParser& visitor = *st.visitor;
  // A missing page/index record makes navigation unsafe; never publish it as a
  // "readable partial" cache (the legacy parser-error fallback below). The same
  // applies to a failed full-note read, even if earlier pages were serialized.
  if (!st.indexOk || !visitor.indexSucceeded() || !visitor.inlineFootnotesSucceeded()) {
    file.close();
    Storage.remove(filePath.c_str());
    return BuildPhaseResult::Failed;
  }
  const bool parseComplete = st.streamOk && st.finalizeOk && st.parserStreamOk;
  if (st.diskIndices && !parseComplete) {
    LOG_ERR("SCT", "Incomplete FB2 chapter rejected instead of publishing truncated text");
    file.close();
    Storage.remove(filePath.c_str());
    return BuildPhaseResult::Failed;
  }
  bool success = parseComplete;
  const bool hasParsedPages = pageCount > 0;
  // streamMs is no longer a separate phase (SD-write of temp file is gone); keep the
  // log breakdown stable by reporting it as 0.
  constexpr uint32_t streamMs = 0;

  const uint32_t phaseFinalizeStart = millis();
  if (!success) {
    // If parsing fails mid-stream due low memory but some pages were already serialized,
    // keep the partial section cache so the chapter remains readable instead of failing hard.
    if (hasParsedPages) {
      LOG_ERR("SCT", "Parse incomplete; keeping partial section cache with %u pages (stream=%d finalize=%d parser=%d)",
              pageCount, st.streamOk ? 1 : 0, st.finalizeOk ? 1 : 0, st.parserStreamOk ? 1 : 0);
      success = true;
    } else if (st.params.embeddedStyle) {
      LOG_ERR("SCT",
              "Parse failed with embedded CSS enabled; retrying section creation with embeddedStyle=0 "
              "(stream=%d finalize=%d parser=%d)",
              st.streamOk ? 1 : 0, st.finalizeOk ? 1 : 0, st.parserStreamOk ? 1 : 0);
      file.close();
      Storage.remove(filePath.c_str());
      if (st.cssParser) {
        st.cssParser->clear();
      }
      // Ask the entry function to restart the whole build with embeddedStyle disabled.
      return BuildPhaseResult::RetryNoCss;
    } else {
      LOG_ERR("SCT", "Failed to parse XML and build pages (stream=%d finalize=%d parser=%d)", st.streamOk ? 1 : 0,
              st.finalizeOk ? 1 : 0, st.parserStreamOk ? 1 : 0);
      file.close();
      Storage.remove(filePath.c_str());
      if (st.cssParser) {
        st.cssParser->clear();
      }
      return BuildPhaseResult::Failed;
    }
  }
  const uint32_t fileSize = static_cast<uint32_t>(st.inflatedSize);

  const uint32_t lutOffset = file.position();
  bool hasFailedLutRecords = false;
  // Write LUT. 0 marks a failed onPageComplete; 0xFFFFFFFF is what FsFile::position()
  // degenerates to on a broken handle — neither must ever reach the cache file, where
  // it would only surface later as a failed seek at page-load time.
  for (const uint32_t& pos : st.lut) {
    if (pos == 0 || pos == UINT32_MAX) {
      hasFailedLutRecords = true;
      break;
    }
    serialization::writePod(file, pos);
  }
  if (st.diskIndices && !st.pageIndex.copyTo(file)) hasFailedLutRecords = true;

  if (hasFailedLutRecords) {
    LOG_ERR("SCT", "Failed to write LUT due to invalid page positions");
    file.close();
    Storage.remove(filePath.c_str());
    return BuildPhaseResult::Failed;
  }

  // Write anchor-to-page map for fragment navigation (TOC + footnote targets)
  const uint32_t anchorMapOffset = file.position();
  const auto& anchors = visitor.getAnchors();
  const auto& compactIdAnchors = visitor.getCompactIdAnchors();
  serialization::writePod(file, static_cast<uint16_t>(st.diskIndices ? st.anchorCount :
                                                       anchors.size() + compactIdAnchors.size()));
  if (st.diskIndices && !st.anchorIndex.copyTo(file)) {
    file.close();
    Storage.remove(filePath.c_str());
    return BuildPhaseResult::Failed;
  }
  for (const auto& [anchor, page] : anchors) {
    serialization::writeString(file, anchor);
    serialization::writePod(file, page);
  }
  for (const auto& [numericId, page] : compactIdAnchors) {
    const std::string anchor = "id" + std::to_string(numericId);
    serialization::writeString(file, anchor);
    serialization::writePod(file, page);
  }

  // Write printed page label map for EPUB pagebreak markers.
  const uint32_t pageBreakMapOffset = file.position();
  const auto& pageBreakLabelsLocal = visitor.getPageBreakLabels();
  serialization::writePod(file, static_cast<uint16_t>(pageBreakLabelsLocal.size()));
  for (const auto& [page, label] : pageBreakLabelsLocal) {
    serialization::writePod(file, page);
    serialization::writeString(file, label);
  }

  // Write per-page paragraph LUT: count + array of {xhtmlByteOffset(u32), paragraphIndex(u16)}.
  // The byte offset lets findXPathForParagraph seek near the target paragraph without scanning
  // from the beginning of the XHTML file, reducing SD reads on large chapters.
  const uint32_t paragraphLutOffset = file.position();
  const auto& paragraphLut = visitor.getParagraphLutPerPage();
  const size_t paragraphCount = st.diskIndices ? st.paragraphCount : paragraphLut.size();
  if (paragraphCount != static_cast<size_t>(pageCount)) {
    LOG_ERR("SCT", "Paragraph LUT size mismatch: lut=%u pageCount=%u", static_cast<uint32_t>(paragraphLut.size()),
            static_cast<uint32_t>(pageCount));
    file.close();
    Storage.remove(filePath.c_str());
    return BuildPhaseResult::Failed;
  }
  serialization::writePod(file, static_cast<uint16_t>(paragraphCount));
  if (st.diskIndices && !st.paragraphIndex.copyTo(file)) {
    file.close();
    Storage.remove(filePath.c_str());
    return BuildPhaseResult::Failed;
  }
  for (const auto& entry : paragraphLut) {
    serialization::writePod(file, entry.xhtmlByteOffset);
    serialization::writePod(file, entry.paragraphIndex);
    serialization::writePod(file, entry.listItemIndex);
  }

  // Patch header with final parseComplete/pageCount and offsets.
  const size_t headerPatchStart = header::kParseComplete;
  if (!file.seek(headerPatchStart)) {
    LOG_ERR("SCT", "Failed to seek to section header patch offset %u", header::kParseComplete);
    file.close();
    Storage.remove(filePath.c_str());
    return BuildPhaseResult::Failed;
  }
  serialization::writePod(file, parseComplete);
  serialization::writePod(file, pageCount);
  serialization::writePod(file, lutOffset);
  serialization::writePod(file, anchorMapOffset);
  serialization::writePod(file, pageBreakMapOffset);
  serialization::writePod(file, paragraphLutOffset);
  file.flush();

  const size_t expectedHeaderPatchEnd = headerPatchStart + sizeof(parseComplete) + sizeof(pageCount) +
                                        sizeof(lutOffset) + sizeof(anchorMapOffset) + sizeof(pageBreakMapOffset) +
                                        sizeof(paragraphLutOffset);
  if (file.position() != expectedHeaderPatchEnd) {
    LOG_ERR("SCT", "Section header patch write failed: wrote %u bytes at offset %u",
            static_cast<unsigned>(file.position() - headerPatchStart), static_cast<unsigned>(headerPatchStart));
    file.close();
    Storage.remove(filePath.c_str());
    return BuildPhaseResult::Failed;
  }

  if (st.cssParser) {
    st.cssParser->clearCaches();
  }

  if (!st.diskIndices) buildTocBoundaries(anchors, compactIdAnchors);

  // Populate in-memory pageBreakLabels from the just-completed parse so the status bar
  // can show printed-page labels without having to reload the section cache from disk.
  // Without this, labels only appear after a subsequent open (via buildPageBreakLabelsFromFile).
  this->pageBreakLabels.clear();
  for (const auto& entry : visitor.getPageBreakLabels()) {
    this->pageBreakLabels.emplace_back(entry.first, entry.second);
  }

  file.close();

  // Cache the LUT in memory and open the file for reading so that
  // subsequent loadPageFromSectionFile() calls can seek directly without re-opening.
  if (!Storage.openFileForRead("SCT", filePath, file)) {
    LOG_ERR("SCT", "Failed to open section file for reading after creation");
    return BuildPhaseResult::Failed;
  }
  truncatedCache = !parseComplete;
  this->lut = std::move(st.lut);
  diskLutOffset = st.diskIndices ? lutOffset : 0;
  if (st.diskIndices) buildTocBoundariesFromFile(file);
  const uint32_t finalizeMs = millis() - phaseFinalizeStart;
  const uint32_t totalMs = millis() - st.totalStartMs;
  LOG_INF("SCT",
          "createSectionFile spine=%d done: total=%ums (stream=%u setup=%u parse=%u finalize=%u) pages=%u bytes=%u",
          spineIndex, totalMs, streamMs, st.setupMs, st.parseMs, finalizeMs, pageCount, fileSize);
  // Arena telemetry: how much of the budgets a build actually used. zipHW is the
  // entry-sized phase-(a) arena's peak (0 = reused-HTML path, no ZIP state).
  LOG_INF("SCT", "createSectionFile spine=%d arena: cap=%u highWater=%u failedAlloc=%u zipHW=%u", spineIndex,
          st.arena ? static_cast<uint32_t>(st.arena->capacity()) : 0,
          st.arena ? static_cast<uint32_t>(st.arena->highWater()) : 0,
          st.arena ? static_cast<uint32_t>(st.arena->failedAllocSize()) : 0, st.zipArenaHighWater);
  return BuildPhaseResult::Done;
}

bool Section::createSectionFile(const BuildParams& p, const std::function<void(int)>& progressFn,
                                const bool skipEviction) {
  if (!skipEviction) {
    evictOldVariants(isTargetedPreview(p));
  }

  // Run-to-completion path: pump the incremental build with no time budget. budgetMs == 0
  // never yields mid-parse, so the only More this loop sees is the restart after a
  // RetryNoCss downgrade — foreground behaviour is unchanged. If a background build for
  // this exact variant is already in flight, the pump resumes it instead of starting over.
  while (true) {
    switch (stepSectionBuild(p, /*budgetMs=*/0, progressFn, skipEviction)) {
      case BuildStep::Done:
        return true;
      case BuildStep::Failed:
        return false;
      default:
        continue;
    }
  }
}

bool Section::heapAllowsEmbeddedStyle(const size_t cssRuleCount) {
  // Contig need is dominated by the selector index vector (CSS_INDEX_BYTES_PER_RULE)
  // plus slack for file buffers; everything else (hot/negative caches) allocates in
  // small nodes. Deliberately silent: callers decide whether a refusal is worth a
  // log line — background gates re-check this often and must not spam.
  const uint32_t requiredContig =
      std::max<uint32_t>(EMBEDDED_STYLE_MIN_CONTIG_HEAP_BYTES,
                         static_cast<uint32_t>(cssRuleCount * CssParser::CSS_INDEX_BYTES_PER_RULE) + 8 * 1024);
  const uint32_t freeHeap = esp_get_free_heap_size();
  const uint32_t contigHeap = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
  return freeHeap >= EMBEDDED_STYLE_MIN_FREE_HEAP_BYTES && contigHeap >= requiredContig;
}

bool Section::startBuild(const BuildParams& params, const std::function<void(int)>& progressFn,
                         const uint32_t requestedHash) {
  BuildParams p = params;
  const CssParser* css = epub->getCssParser();
  if (p.embeddedStyle && !heapAllowsEmbeddedStyle(css ? css->ruleCount() : 0)) {
    LOG_INF("SCT", "Low heap for embedded CSS (free=%lu contig=%lu); building no-CSS section cache",
            esp_get_free_heap_size(), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT));
    p.embeddedStyle = false;
  }

  buildState_.reset(new (std::nothrow) BuildState());
  if (!buildState_) {
    LOG_ERR("SCT", "Failed to allocate build state (free=%lu)", esp_get_free_heap_size());
    return false;
  }
  if (!buildState_->initArena(externalScratch_)) {
    LOG_ERR("SCT", "Failed to allocate build arena (free=%lu)", esp_get_free_heap_size());
    buildState_.reset();
    return false;
  }
  buildState_->params = p;
  buildState_->progressFn = progressFn;
  buildState_->requestedHash = requestedHash;
  buildState_->totalStartMs = millis();

  if (runBuildSetup(*buildState_) != BuildPhaseResult::Ok) {
    buildState_.reset();
    return false;
  }
  return true;
}

Section::BuildStep Section::stepSectionBuild(const BuildParams& params, const uint32_t budgetMs,
                                             const std::function<void(int)>& progressFn, const bool skipEviction) {
  const uint32_t requestedHash = calculatePropertyHash(params);
  // A live partial build is only resumable for the exact variant it was started for;
  // when the request changed (font/margins/...) the partial cache is the wrong file.
  if (buildState_ && buildState_->requestedHash != requestedHash) {
    LOG_INF("SCT", "stepSectionBuild spine=%d: params changed, discarding partial build", spineIndex);
    abortSectionBuild();
  }

  if (!buildState_) {
    if (!skipEviction) {
      evictOldVariants(isTargetedPreview(params));
    }
    if (!startBuild(params, progressFn, requestedHash)) {
      return BuildStep::Failed;
    }
  }

  // The CSS fallback (parse-failed-with-CSS) downgrades to a no-CSS build by restarting
  // from setup. Loop rather than recurse; at most one downgrade ever happens.
  while (true) {
    if (runBuildParse(*buildState_, budgetMs) == BuildPhaseResult::More) {
      return BuildStep::More;
    }

    const BuildPhaseResult fin = runBuildFinalize(*buildState_);
    if (fin == BuildPhaseResult::RetryNoCss) {
      BuildParams retryParams = params;
      retryParams.embeddedStyle = false;
      const std::function<void(int)> keepProgress = std::move(buildState_->progressFn);
      // Finalize already closed and removed the failed cache file — just drop the state.
      buildState_.reset();
      if (!startBuild(retryParams, keepProgress, requestedHash)) {
        return BuildStep::Failed;
      }
      // The restart's setup consumed this slice; resume parsing on the next tick. The
      // blocking path (budgetMs == 0) keeps going.
      if (budgetMs != 0) {
        return BuildStep::More;
      }
      continue;
    }

    buildState_.reset();
    return fin == BuildPhaseResult::Done ? BuildStep::Done : BuildStep::Failed;
  }
}

int Section::activeBuildPercent() const {
  if (!buildState_ || !buildState_->parseStarted || buildState_->inflatedSize == 0) {
    return 0;
  }
  const BuildState& st = *buildState_;
  if (st.useTempExtract) {
    // Extraction is cheap next to layout: report it as the first 10%, parsing as the rest.
    if (!st.extractDone) {
      const size_t produced = st.reader ? st.reader->bytesProduced() : 0;
      return static_cast<int>(produced * 10 / st.inflatedSize);
    }
    return static_cast<int>(10 + st.tempBytesFed * 90 / st.inflatedSize);
  }
  if (!st.reader) {
    return 100;  // stream consumed; only Finalize remains
  }
  return static_cast<int>(st.reader->bytesProduced() * 100 / st.inflatedSize);
}

void Section::abortSectionBuild() {
  if (!buildState_) {
    return;
  }
  // Drop the extraction temp file alongside the partial cache file. tempPath is the book-keyed
  // HTML cache: delete it only if WE were producing it (a partial inflate). When it was reused
  // (read-only), it is a complete valid cache — keep it so the next build still skips inflation.
  if (buildState_->tempFile) {
    buildState_->tempFile.close();
  }
  if (!buildState_->reusedHtml && !buildState_->tempPath.empty()) {
    Storage.remove(buildState_->tempPath.c_str());
  }
  // During a live build, `file` is the build's write handle and filePath its cache path
  // (both set by runBuildSetup). The header was never patched, so remove the file.
  if (file) file.close();
  if (!filePath.empty()) Storage.remove(filePath.c_str());
  if (buildState_->cssParser) {
    buildState_->cssParser->clear();
  }
  buildState_.reset();
}

std::unique_ptr<Page> Section::loadPageFromSectionFile() {
  if (currentPage < 0 || currentPage >= pageCount || (!diskLutOffset && currentPage >= static_cast<int>(lut.size()))) {
    LOG_ERR("SCT", "loadPageFromSectionFile: page %d out of LUT range (%u entries)", currentPage,
            static_cast<uint32_t>(lut.size()));
    return nullptr;
  }

  if (!file) {
    // Safety fallback: file was closed unexpectedly; reopen
    LOG_ERR("SCT", "loadPageFromSectionFile: file not open, reopening");
    if (!Storage.openFileForRead("SCT", filePath, file)) {
      return nullptr;
    }
  }

  uint32_t offset = 0;
  if (diskLutOffset) {
    if (!file.seek(diskLutOffset + static_cast<uint32_t>(currentPage) * sizeof(uint32_t)) ||
        file.read(&offset, sizeof(offset)) != sizeof(offset) || offset < header::kSize || offset >= diskLutOffset) {
      return nullptr;
    }
  } else {
    offset = lut[currentPage];
  }
  if (!file.seek(offset)) {
    LOG_ERR("SCT", "loadPageFromSectionFile: seek to page %d offset %u failed", currentPage, offset);
    return nullptr;
  }
  return Page::deserialize(file);
  // File is intentionally NOT closed; stays open for the next page load
}

uint16_t Section::activeBuildPageCount() const {
  if (!buildState_) return 0;
  return pageCount;  // pageCount is incremented by onPageComplete() as each page is written
}

void Section::watchBuildAnchor(std::string anchor) {
  // An EPUB background build still owns all anchors parsed so far, so a chapter
  // jump can attach a watcher without throwing away its existing work. FB2
  // streams old anchors to disk and keeps the existing fresh-build contract.
  if (buildState_ && buildState_->diskIndices) return;
  watchedBuildAnchor_ = std::move(anchor);
  watchedBuildPage_.reset();
  watchedAnchorCursor_ = 0;
  watchedCompactAnchorCursor_ = 0;
}

std::optional<uint16_t> Section::getBuiltAnchorPage() const {
  if (!buildState_) return std::nullopt;
  // FB2's disk writer records the watched anchor in its callback. EPUB retains
  // anchors in the parser until finalization; examine only newly appended entries
  // so a late chapter target does not trigger a full anchor scan on every slice.
  if (!watchedBuildPage_ && !watchedBuildAnchor_.empty() && buildState_->visitor) {
    const auto& anchors = buildState_->visitor->getAnchors();
    while (!watchedBuildPage_ && watchedAnchorCursor_ < anchors.size()) {
      const auto& entry = anchors[watchedAnchorCursor_++];
      if (entry.first == watchedBuildAnchor_) watchedBuildPage_ = entry.second;
    }
    uint32_t numericId = 0;
    if (!watchedBuildPage_ && parseCompactGenericAnchor(watchedBuildAnchor_, numericId)) {
      const auto& compact = buildState_->visitor->getCompactIdAnchors();
      while (!watchedBuildPage_ && watchedCompactAnchorCursor_ < compact.size()) {
        const auto& entry = compact[watchedCompactAnchorCursor_++];
        if (entry.first == numericId) watchedBuildPage_ = entry.second;
      }
    }
  }
  if (watchedBuildPage_ && *watchedBuildPage_ < pageCount) return watchedBuildPage_;
  return std::nullopt;
}

uint16_t Section::estimatedTotalPages() const {
  // No build live -> the on-disk count is exact. While building, project from how much of the
  // XHTML has been consumed (activeBuildPercent), but never below what's already laid out. At
  // 100% the stream is exhausted and pageCount is final. Too early (no pages / 0%) -> fall back
  // to the watermark. Adapted from crosspoint-reader PR #2452 by GitHub user itsthisjustin
  // ("Lazy incremental EPUB indexing").
  if (!buildState_) return pageCount;
  const int pct = activeBuildPercent();
  if (pct <= 0 || pct >= 100 || pageCount == 0) return pageCount;
  const uint32_t projected = static_cast<uint32_t>(pageCount) * 100u / static_cast<uint32_t>(pct);
  return projected > pageCount ? static_cast<uint16_t>(std::min<uint32_t>(projected, 10000u)) : pageCount;
}

bool Section::activeBuildCssDegraded() const {
  // Read the live CSS resolver's running stats: lowHeapSkips is incremented the moment the
  // resolver drops a disk lookup under heap pressure (see CssParser), so it flags a degrading
  // build mid-parse — before runBuildParse latches cssLowHeapDegraded_ at the parse end.
  return buildState_ && buildState_->cssParser && buildState_->cssParser->getResolveStats().lowHeapSkips > 0;
}

std::unique_ptr<Page> Section::loadPageFromActiveBuild(const uint16_t pageIndex) {
  if (!buildState_ || pageIndex >= pageCount) {
    LOG_ERR("SCT", "loadPageFromActiveBuild: page %u out of range (built=%u)", pageIndex, pageCount);
    return nullptr;
  }
  uint32_t offset = 0;
  if (buildState_->diskIndices) {
    if (!buildState_->indexOk || !buildState_->pageIndex.readOffset(pageIndex, offset)) return nullptr;
  } else {
    offset = buildState_->lut[pageIndex];
  }
  if (offset == 0 || offset == UINT32_MAX) {
    LOG_ERR("SCT", "loadPageFromActiveBuild: bad LUT entry %u for page %u", offset, pageIndex);
    return nullptr;
  }
  // The build writes pages to `file` without syncing per page, so its most recently written
  // sector — and the directory-entry size — may not be on the card yet. A separate read handle
  // only sees committed data, so flush the writer first; otherwise the read could seek past a
  // stale EOF or deserialize a half-written sector.
  if (file) file.flush();  // SdFat flush() == sync(): commits the cached sector + dir entry
  FsFile readHandle;
  if (!Storage.openFileForRead("SCT", filePath, readHandle)) {
    LOG_ERR("SCT", "loadPageFromActiveBuild: cannot open %s for reading", filePath.c_str());
    return nullptr;
  }
  if (!readHandle.seek(offset)) {
    LOG_ERR("SCT", "loadPageFromActiveBuild: seek to %u failed", offset);
    return nullptr;
  }
  auto page = Page::deserialize(readHandle);
  readHandle.close();
  return page;
}

static constexpr size_t WARM_PASS_SCRATCH_BYTES = 32 * 1024 + 2 * 4096 + 256;

void Section::warmAllImageCaches(const int xOffset, const int yOffset, const bool forceLoad,
                                 const bool monochromeOutput) {
  if (pageCount == 0) return;

  BuildArena* lent = (externalScratch_ && externalScratch_->valid() && !hasActiveBuild()) ? externalScratch_ : nullptr;
  std::unique_ptr<BuildArena> owned;
  if (!lent) {
    owned = makeUniqueNoThrow<BuildArena>(WARM_PASS_SCRATCH_BYTES);
    if (!owned || !owned->valid()) {
      owned.reset();
      LOG_DBG("SCT", "warmAllImageCaches: no scratch arena (%u bytes); decoding from heap",
              static_cast<uint32_t>(WARM_PASS_SCRATCH_BYTES));
    }
  }
  BuildArena* scratchArena = lent ? lent : owned.get();
  if (scratchArena) scratchArena->reset();
  image_scratch::ScopedArena scratchScope(scratchArena);

  const int savedPage = currentPage;
  int warmed = 0;
  for (int p = 0; p < static_cast<int>(pageCount); ++p) {
    currentPage = p;
    auto page = loadPageFromSectionFile();
    if (!page || !page->hasImages()) continue;
    page->warmImageCaches(renderer, xOffset, yOffset, forceLoad, monochromeOutput);
    ++warmed;
    // Each image decode can take hundreds of ms; reset the WDT between pages
    // to avoid an interrupt watchdog timeout on image-heavy chapters.
    esp_task_wdt_reset();
  }
  currentPage = savedPage;
  if (warmed > 0) {
    LOG_DBG("SCT", "warmAllImageCaches: warmed %d page(s) with images (scratch src=%s highWater=%u failedAlloc=%u)",
            warmed, lent ? "lent" : (owned ? "heap" : "none"),
            scratchArena ? static_cast<uint32_t>(scratchArena->highWater()) : 0u,
            scratchArena ? static_cast<uint32_t>(scratchArena->failedAllocSize()) : 0u);
  }
}

// Resolve TOC anchor-to-page mappings from the parser's in-memory anchor vector.
// Called after createSectionFile when anchors are already in memory.
// See buildTocBoundariesFromFile for the on-disk variant; the two are kept separate
// because the anchor resolution has fundamentally different iteration patterns
// (scan in-memory vector vs. stream from file with early exit).
void Section::buildTocBoundaries(const std::vector<std::pair<std::string, uint16_t>>& anchors,
                                 const std::vector<std::pair<uint32_t, uint16_t>>& compactAnchors) const {
  tocBoundaries.clear();
  const int startTocIndex = epub->getTocIndexForSpineIndex(spineIndex);
  if (startTocIndex < 0) return;

  // Count TOC entries for this spine and how many have anchors to resolve
  const int tocCount = epub->getTocItemsCount();
  int endTocIndex = startTocIndex;
  uint16_t unresolvedCount = 0;
  for (; endTocIndex < tocCount; ++endTocIndex) {
    const auto entry = epub->getTocItem(endTocIndex);
    if (entry.href.empty() && entry.spineIndex < 0) continue;  // Unlinked TOC group.
    if (entry.spineIndex != spineIndex) break;
    if (!entry.anchor.empty()) unresolvedCount++;
  }

  // If no TOC entries have anchors, all chapters start at page 0 and
  // getTocIndexForPage falls back to epub->getTocIndexForSpineIndex,
  // so there's nothing to resolve and no value in storing boundaries.
  if (unresolvedCount == 0) return;

  tocBoundaries.reserve(endTocIndex - startTocIndex);
  for (int i = startTocIndex; i < endTocIndex; ++i) {
    const auto entry = epub->getTocItem(i);
    if (entry.spineIndex != spineIndex) continue;
    uint16_t page = 0;
    bool resolved = entry.anchor.empty();
    if (!entry.anchor.empty()) {
      uint32_t numericId = 0;
      if (parseCompactGenericAnchor(entry.anchor, numericId)) {
        for (const auto& [key, val] : compactAnchors) {
          if (key == numericId) { page = val; resolved = true; break; }
        }
      } else {
        for (const auto& [key, val] : anchors) {
          if (key == entry.anchor) { page = val; resolved = true; break; }
        }
      }
    }
    if (resolved && page < pageCount) tocBoundaries.push_back({i, page});
  }

  // Defensive sort in case TOC entries are out of document order in a malformed epub
  std::stable_sort(tocBoundaries.begin(), tocBoundaries.end(),
            [](const TocBoundary& a, const TocBoundary& b) { return a.startPage < b.startPage; });
}

// Resolve TOC anchor-to-page mappings by scanning the section cache's on-disk anchor data.
// Called from loadSectionFile when anchors are not in memory. Caches the small set of
// TOC anchor strings first (since getTocItem does file I/O to BookMetadataCache), then
// streams through on-disk anchors matching only those, stopping as soon as all are found.
// See buildTocBoundaries for the in-memory variant.
void Section::buildTocBoundariesFromFile(FsFile& f) {
  tocBoundaries.clear();
  const int startTocIndex = epub->getTocIndexForSpineIndex(spineIndex);
  if (startTocIndex < 0) return;

  // Count TOC entries for this spine, then reserve and populate
  const int tocCount = epub->getTocItemsCount();
  int endTocIndex = startTocIndex;
  uint16_t unresolvedCount = 0;
  for (; endTocIndex < tocCount; ++endTocIndex) {
    const auto entry = epub->getTocItem(endTocIndex);
    if (entry.href.empty() && entry.spineIndex < 0) continue;  // Unlinked TOC group.
    if (entry.spineIndex != spineIndex) break;
    if (!entry.anchor.empty()) unresolvedCount++;
  }

  // If no TOC entries have anchors, all chapters start at page 0 and
  // getTocIndexForPage falls back to epub->getTocIndexForSpineIndex,
  // so there's nothing to resolve and no value in storing boundaries.
  if (unresolvedCount == 0) return;

  // Cache TOC anchor strings before scanning disk, since getTocItem() does file I/O
  struct TocAnchorEntry {
    size_t boundaryIndex;
    std::string anchor;
  };
  std::vector<TocAnchorEntry> tocAnchorsToResolve;
  tocAnchorsToResolve.reserve(unresolvedCount);
  tocBoundaries.reserve(endTocIndex - startTocIndex);
  for (int i = startTocIndex; i < endTocIndex; ++i) {
    const auto entry = epub->getTocItem(i);
    if (entry.spineIndex != spineIndex) continue;
    tocBoundaries.push_back({i, 0});
    if (!entry.anchor.empty()) {
      tocAnchorsToResolve.push_back({tocBoundaries.size() - 1, std::move(entry.anchor)});
    }
  }

  // Single pass through on-disk anchors, matching against cached TOC anchors.
  // Stop early once all TOC anchors are resolved.
  f.seek(header::kAnchorMap);
  uint32_t anchorMapOffset;
  serialization::readPod(f, anchorMapOffset);

  if (anchorMapOffset != 0) {
    f.seek(anchorMapOffset);
    uint16_t count;
    serialization::readPod(f, count);
    std::string key;
    for (uint16_t i = 0; i < count && unresolvedCount > 0; i++) {
      uint16_t page;
      serialization::readString(f, key);
      serialization::readPod(f, page);
      for (auto& tocAnchor : tocAnchorsToResolve) {
        if (!tocAnchor.anchor.empty() && key == tocAnchor.anchor) {
          tocBoundaries[tocAnchor.boundaryIndex].startPage = page;
          tocAnchor.anchor.clear();  // mark resolved
          unresolvedCount--;
          break;
        }
      }
    }
  }

  for (const auto& pending : tocAnchorsToResolve) {
    if (!pending.anchor.empty()) tocBoundaries[pending.boundaryIndex].startPage = UINT16_MAX;
  }
  tocBoundaries.erase(std::remove_if(tocBoundaries.begin(), tocBoundaries.end(),
      [this](const TocBoundary& boundary) { return boundary.startPage >= pageCount; }), tocBoundaries.end());

  // Defensive sort in case TOC entries are out of document order in a malformed epub
  std::stable_sort(tocBoundaries.begin(), tocBoundaries.end(),
            [](const TocBoundary& a, const TocBoundary& b) { return a.startPage < b.startPage; });
}

void Section::buildPageBreakLabelsFromFile(FsFile& f) {
  pageBreakLabels.clear();
  f.seek(header::kPageBreakMap);
  uint32_t pageBreakMapOffset;
  serialization::readPod(f, pageBreakMapOffset);
  if (pageBreakMapOffset == 0 || pageBreakMapOffset >= f.size()) {
    return;
  }

  f.seek(pageBreakMapOffset);
  uint16_t count;
  serialization::readPod(f, count);
  for (uint16_t i = 0; i < count; i++) {
    uint16_t page;
    std::string label;
    serialization::readPod(f, page);
    serialization::readString(f, label);
    pageBreakLabels.emplace_back(page, std::move(label));
  }
}

void Section::refreshActiveTocBoundaries() const {
  if (!buildState_ || buildState_->diskIndices || !buildState_->visitor) return;
  if (!liveTocInitialized_) {
    liveTocInitialized_ = true;
    const int first = epub->getTocIndexForSpineIndex(spineIndex);
    for (int i = first; i >= 0 && i < epub->getTocItemsCount(); ++i) {
      const auto entry = epub->getTocItem(i);
      if (entry.href.empty() && entry.spineIndex < 0) continue;
      if (entry.spineIndex != spineIndex) break;
      LiveTocTarget target{i, entry.anchor};
      if (target.anchor.empty()) target.page = 0;
      else target.compact = parseCompactGenericAnchor(target.anchor, target.compactId);
      liveTocTargets_.push_back(std::move(target));
    }
  }
  // Scan each emitted anchor once. Repainting the status bar must not reread
  // the TOC or rescan a growing paragraph-ID vector on every page turn.
  const auto& anchors = buildState_->visitor->getAnchors();
  while (tocBuildAnchorCursor_ < anchors.size()) {
    const auto& anchor = anchors[tocBuildAnchorCursor_++];
    for (auto& target : liveTocTargets_)
      if (!target.page && !target.compact && target.anchor == anchor.first) target.page = anchor.second;
  }
  const auto& compact = buildState_->visitor->getCompactIdAnchors();
  while (tocBuildCompactCursor_ < compact.size()) {
    const auto& anchor = compact[tocBuildCompactCursor_++];
    for (auto& target : liveTocTargets_)
      if (!target.page && target.compact && target.compactId == anchor.first) target.page = anchor.second;
  }
  bool changed = false;
  for (auto& target : liveTocTargets_) {
    if (target.emitted || !target.page || *target.page >= pageCount) continue;
    tocBoundaries.push_back({target.tocIndex, *target.page});
    target.emitted = true;
    changed = true;
  }
  if (changed) std::stable_sort(tocBoundaries.begin(), tocBoundaries.end(),
      [](const TocBoundary& a, const TocBoundary& b) { return a.startPage < b.startPage; });
}

int Section::getTocIndexForPage(const int page) const {
  refreshActiveTocBoundaries();
  if (tocBoundaries.empty()) {
    const int first = epub->getTocIndexForSpineIndex(spineIndex);
    if (first >= 0) {
      const auto entry = epub->getTocItem(first);
      if (entry.spineIndex == spineIndex && !entry.anchor.empty()) {
        for (int i = first - 1; i >= 0; --i) {
          const auto previous = epub->getTocItem(i);
          if (!previous.href.empty() && previous.spineIndex >= 0 && previous.spineIndex <= spineIndex) return i;
        }
      }
    }
    return first;
  }
  auto it = std::upper_bound(tocBoundaries.begin(), tocBoundaries.end(), static_cast<uint16_t>(std::max(0, page)),
                             [](uint16_t value, const TocBoundary& boundary) { return value < boundary.startPage; });
  if (it != tocBoundaries.begin()) return std::prev(it)->tocIndex;
  // Text before the first local anchor continues the preceding linked chapter.
  for (int i = tocBoundaries.front().tocIndex - 1; i >= 0; --i) {
    const auto entry = epub->getTocItem(i);
    if (!entry.href.empty() && entry.spineIndex >= 0 && entry.spineIndex <= spineIndex) return i;
  }
  return tocBoundaries.front().tocIndex;
}

std::optional<int> Section::getPageForTocIndex(const int tocIndex) const {
  refreshActiveTocBoundaries();
  for (const auto& boundary : tocBoundaries) {
    if (boundary.tocIndex == tocIndex) return boundary.startPage;
  }
  if (tocIndex < 0 || tocIndex >= epub->getTocItemsCount()) return std::nullopt;
  const auto entry = epub->getTocItem(tocIndex);
  if (entry.spineIndex == spineIndex && entry.anchor.empty() && pageCount > 0) return 0;
  return std::nullopt;
}

std::optional<Section::TocPageRange> Section::getPageRangeForTocIndex(const int tocIndex) const {
  refreshActiveTocBoundaries();
  const int total = hasActiveBuild() ? estimatedTotalPages() : pageCount;
  for (const auto& boundary : tocBoundaries) {
    if (boundary.tocIndex != tocIndex) continue;
    int end = total;
    for (const auto& next : tocBoundaries) if (next.startPage > boundary.startPage) { end = next.startPage; break; }
    return TocPageRange{boundary.startPage, end};
  }
  // Anchorless chapters and unlabelled continuation files still own their
  // entire local range up to the next known chapter anchor.
  if (tocIndex >= 0 && getTocIndexForPage(0) == tocIndex) {
    return TocPageRange{0, tocBoundaries.empty() ? total : tocBoundaries.front().startPage};
  }
  return std::nullopt;
}

std::optional<uint16_t> Section::getKnownPageForAnchor(const std::string& anchor) const {
  if (!hasActiveBuild()) return anchor.empty() && pageCount > 0 ? std::optional<uint16_t>(0) : getPageForAnchor(anchor);
  if (anchor.empty()) return pageCount > 0 ? std::optional<uint16_t>(0) : std::nullopt;
  if (!buildState_->visitor || buildState_->diskIndices) return std::nullopt;
  uint32_t numericId = 0;
  if (parseCompactGenericAnchor(anchor, numericId)) {
    for (const auto& entry : buildState_->visitor->getCompactIdAnchors())
      if (entry.first == numericId && entry.second < pageCount) return entry.second;
  } else {
    for (const auto& entry : buildState_->visitor->getAnchors())
      if (entry.first == anchor && entry.second < pageCount) return entry.second;
  }
  return std::nullopt;
}

std::optional<uint16_t> Section::getPageForAnchor(const std::string& anchor) const {
  FsFile f;
  if (!Storage.openFileForRead("SCT", filePath, f)) {
    return std::nullopt;
  }

  const uint32_t fileSize = f.size();
  f.seek(header::kAnchorMap);
  uint32_t anchorMapOffset;
  serialization::readPod(f, anchorMapOffset);
  if (anchorMapOffset == 0 || anchorMapOffset >= fileSize) {
    f.close();
    return std::nullopt;
  }

  if (!f.seek(anchorMapOffset)) return std::nullopt;
  serialization::BufferedFileReader records(f, 512);
  uint16_t count = 0;
  if (!records.readPod(count)) return std::nullopt;
  for (uint16_t i = 0; i < count; i++) {
    std::string key;
    uint16_t page = 0;
    if (!records.readString(key) || !records.readPod(page)) return std::nullopt;
    if (key == anchor) {
      f.close();
      return page < pageCount ? std::optional<uint16_t>(page) : std::nullopt;
    }
    if ((i & 255u) == 0) esp_task_wdt_reset();
  }

  f.close();
  return std::nullopt;
}

std::optional<std::string> Section::getPrintedPageLabelFromCache(const std::string& sectionsDir, int spineIndex,
                                                                 uint16_t page) {
  // Find any cache variant for spineIndex. Filename format: "<spineIndex>_<hash>.bin".
  // We pick the first match — all variants for the same spine share the same printed-page
  // anchors (those are content-derived, not render-parameter-derived).
  char prefix[16];
  snprintf(prefix, sizeof(prefix), "%d_", spineIndex);
  const auto files = Storage.listFiles(sectionsDir.c_str(), 50);
  std::string match;
  for (const auto& f : files) {
    if (f.startsWith(prefix) && f.endsWith(".bin")) {
      match = f.c_str();
      break;
    }
  }
  if (match.empty()) {
    return std::nullopt;
  }

  FsFile file;
  if (!Storage.openFileForRead("SCT", sectionsDir + "/" + match, file)) {
    return std::nullopt;
  }

  // Header version guard — refuse to read a cache written by a different layout.
  uint8_t version = 0;
  file.seek(header::kVersion);
  serialization::readPod(file, version);
  if (version != SECTION_FILE_VERSION) {
    file.close();
    return std::nullopt;
  }

  file.seek(header::kPageBreakMap);
  uint32_t pageBreakMapOffset = 0;
  serialization::readPod(file, pageBreakMapOffset);
  if (pageBreakMapOffset == 0 || pageBreakMapOffset >= file.size()) {
    file.close();
    return std::nullopt;
  }

  file.seek(pageBreakMapOffset);
  uint16_t count = 0;
  serialization::readPod(file, count);
  std::vector<std::string> labelsOnPage;
  for (uint16_t i = 0; i < count; i++) {
    uint16_t entryPage = 0;
    std::string label;
    serialization::readPod(file, entryPage);
    serialization::readString(file, label);
    if (entryPage == page) {
      labelsOnPage.push_back(std::move(label));
    } else if (entryPage > page) {
      break;
    }
  }
  file.close();

  if (labelsOnPage.empty()) {
    return std::nullopt;
  }
  if (labelsOnPage.size() == 1 || labelsOnPage.front() == labelsOnPage.back()) {
    return std::string("(") + labelsOnPage.front() + ")";
  }
  return std::string("(") + labelsOnPage.front() + "/" + labelsOnPage.back() + ")";
}

std::optional<std::string> Section::getNearestPrintedPageLabelAtOrBefore(uint16_t page) const {
  // pageBreakLabels is built in document order (i.e. ascending pageIndex), so the last
  // entry whose page is <= `page` is the "you're currently reading at or after this
  // printed page" hint. Returns the raw label (no parens, no slash-collapsing).
  std::optional<std::string> best;
  for (const auto& [labelPage, label] : pageBreakLabels) {
    if (labelPage > page) break;
    best = label;
  }
  return best;
}

std::optional<std::string> Section::getPrintedPageLabelForPage(uint16_t page) const {
  // Collect every printed-page label whose anchor lands on this exact rendered page.
  // Multiple labels can co-occur when a short device page contains more than one EPUB
  // pagebreak marker (e.g. printed pages 7 and 8 both starting within the same device page).
  // pageBreakLabels is recorded in document order, so we can short-circuit once we pass `page`.
  std::vector<std::string> labels;
  for (const auto& [labelPage, label] : pageBreakLabels) {
    if (labelPage == page) {
      labels.push_back(label);
    } else if (labelPage > page) {
      break;
    }
  }

  if (labels.empty()) {
    return std::nullopt;
  }
  if (labels.size() == 1 || labels.front() == labels.back()) {
    return std::string("(") + labels.front() + ")";
  }
  return std::string("(") + labels.front() + "/" + labels.back() + ")";
}

bool Section::readParagraphLutHeader(FsFile& outFile, uint16_t& outCount, uint32_t& outLutStart) const {
  if (!Storage.openFileForRead("SCT", filePath, outFile)) {
    return false;
  }

  const uint32_t fileSize = outFile.size();

  outFile.seek(header::kParagraphLut);
  uint32_t paragraphLutOffset;
  serialization::readPod(outFile, paragraphLutOffset);
  if (fileSize < sizeof(uint16_t) || paragraphLutOffset == 0 || paragraphLutOffset > fileSize - sizeof(uint16_t)) {
    outFile.close();
    return false;
  }

  outFile.seek(paragraphLutOffset);
  serialization::readPod(outFile, outCount);
  if (outCount == 0) {
    outFile.close();
    return false;
  }

  const uint64_t remainingBytes = static_cast<uint64_t>(fileSize) - paragraphLutOffset;
  const uint64_t requiredBytes = sizeof(uint16_t) + static_cast<uint64_t>(outCount) * PARAGRAPH_LUT_ENTRY_SIZE;
  if (remainingBytes < requiredBytes) {
    outFile.close();
    return false;
  }

  outLutStart = paragraphLutOffset + sizeof(uint16_t);

  return true;
}

std::optional<uint16_t> Section::getPageForParagraphIndex(const uint16_t pIndex) const {
  FsFile f;
  uint16_t count = 0;
  uint32_t lutStart = 0;
  if (!readParagraphLutHeader(f, count, lutStart)) {
    return std::nullopt;
  }
  const uint32_t fileSize = f.size();

  // Each LUT entry stores the paragraph index at page-break time — i.e. the last
  // <p> whose start tag had been seen while page i was being laid out. Paragraph
  // P therefore first appears on the smallest i where storedPIdx[i] >= P.
  for (uint16_t i = 0; i < count; i++) {
    const uint32_t entryOffset = paragraphLutEntryOffset(lutStart, i) + sizeof(uint32_t);
    const uint64_t requiredOffset = static_cast<uint64_t>(entryOffset) + sizeof(uint16_t);
    if (requiredOffset > fileSize) {
      f.close();
      return std::nullopt;
    }
    f.seek(entryOffset);
    uint16_t pagePIdx;
    serialization::readPod(f, pagePIdx);
    if (pagePIdx >= pIndex) {
      f.close();
      return i;
    }
  }

  f.close();
  return static_cast<uint16_t>(count - 1);
}

std::optional<uint16_t> Section::getParagraphIndexForPage(const uint16_t page) const {
  FsFile f;
  uint16_t count = 0;
  uint32_t lutStart = 0;
  if (!readParagraphLutHeader(f, count, lutStart)) {
    return std::nullopt;
  }
  if (page >= count) {
    f.close();
    return std::nullopt;
  }

  const uint32_t fileSize = f.size();
  const uint32_t entryOffset = paragraphLutEntryOffset(lutStart, page) + sizeof(uint32_t);
  const uint64_t requiredOffset = static_cast<uint64_t>(entryOffset) + sizeof(uint16_t);
  if (requiredOffset > fileSize) {
    f.close();
    return std::nullopt;
  }

  // Seek directly to the paragraphIndex field of the requested entry (skip xhtmlByteOffset)
  f.seek(entryOffset);
  uint16_t pIdx;
  serialization::readPod(f, pIdx);

  f.close();
  return pIdx;
}

std::optional<uint16_t> Section::getPageForListItemIndex(const uint16_t liIndex) const {
  if (liIndex == 0) {
    return std::nullopt;
  }

  FsFile f;
  uint16_t count = 0;
  uint32_t lutStart = 0;
  if (!readParagraphLutHeader(f, count, lutStart)) {
    return std::nullopt;
  }
  const uint32_t fileSize = f.size();

  // Mirror getPageForParagraphIndex: each entry stores the running li count at page-break
  // time, so the target li first appears on the smallest i where storedLiIdx[i] >= liIndex.
  // The listItemIndex field follows xhtmlByteOffset + paragraphIndex within each entry.
  for (uint16_t i = 0; i < count; i++) {
    const uint32_t entryOffset = paragraphLutEntryOffset(lutStart, i) + sizeof(uint32_t) + sizeof(uint16_t);
    const uint64_t requiredOffset = static_cast<uint64_t>(entryOffset) + sizeof(uint16_t);
    if (requiredOffset > fileSize) {
      f.close();
      return std::nullopt;
    }
    f.seek(entryOffset);
    uint16_t pageLiIdx;
    serialization::readPod(f, pageLiIdx);
    if (pageLiIdx >= liIndex) {
      f.close();
      return i;
    }
  }

  f.close();
  return static_cast<uint16_t>(count - 1);
}

std::optional<uint32_t> Section::getXhtmlByteOffsetForPage(const uint16_t page) const {
  FsFile f;
  uint16_t count = 0;
  uint32_t lutStart = 0;
  if (!readParagraphLutHeader(f, count, lutStart)) {
    return std::nullopt;
  }
  if (page >= count) {
    f.close();
    return std::nullopt;
  }

  const uint32_t fileSize = f.size();
  const uint32_t entryOffset = paragraphLutEntryOffset(lutStart, page);
  const uint64_t requiredOffset = static_cast<uint64_t>(entryOffset) + sizeof(uint32_t);
  if (requiredOffset > fileSize) {
    f.close();
    return std::nullopt;
  }

  f.seek(entryOffset);
  uint32_t byteOffset;
  serialization::readPod(f, byteOffset);

  f.close();
  // A zero offset means the entry was recorded post-parse (last page), so it's unusable as a hint.
  return byteOffset > 0 ? std::optional<uint32_t>{byteOffset} : std::nullopt;
}
