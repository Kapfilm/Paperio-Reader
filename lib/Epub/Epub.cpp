#include "Epub.h"

#include <Bitmap.h>
#include <BmpToBmpConverter.h>
#include <CooperativeAbort.h>
#include <Fb2.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <I18n.h>
#include <JpegToBmpConverter.h>
#include <Logging.h>
#include <PngToBmpConverter.h>
#include <Serialization.h>
#include <ZipFile.h>
#include <esp_system.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <optional>

#include "Epub/CoverCacheVersion.h"
#include "Epub/HashUtils.h"
#include "Epub/ImageFormatDetector.h"
#include "Epub/parsers/ContainerParser.h"
#include "Epub/parsers/ContentOpfParser.h"
#include "Epub/parsers/PageListSink.h"
#include "Epub/parsers/PageMapParser.h"
#include "Epub/parsers/TocNavParser.h"
#include "Epub/parsers/TocNcxParser.h"

namespace {

// Restrict cooperative cancellation to lazy image extraction. ZipFile remains
// a generic reader (metadata/CSS parsing must not abort because a button happens
// to be queued); this sink checks once per decompressed output chunk instead.
class AbortablePrint final : public Print {
 public:
  explicit AbortablePrint(Print& target) : target_(target) {}

  size_t write(const uint8_t value) override {
    if (shouldAbort()) return 0;
    return target_.write(value);
  }

  size_t write(const uint8_t* buffer, const size_t size) override {
    if (shouldAbort()) return 0;
    return target_.write(buffer, size);
  }

 private:
  Print& target_;

  static bool shouldAbort() {
    if (!CooperativeAbort::shouldAbortLongTask()) return false;
    CooperativeAbort::markAborted();
    return true;
  }
};

// Wrapper around ImageFormatDetector that reads from file and seeks to origin
ImageFormatDetector::Format detectCoverImageFormat(FsFile& imageFile) {
  if (!imageFile || !imageFile.seek(0)) {
    return ImageFormatDetector::Format::Unknown;
  }

  uint8_t header[8] = {};
  const int readBytes = imageFile.read(header, sizeof(header));
  imageFile.seek(0);

  return ImageFormatDetector::detect(header, readBytes);
}

}  // namespace

Epub::Epub(std::string filepath, const std::string& cacheDir) : filepath(std::move(filepath)) {
  HalFile source;
  if (Storage.openFileForRead("EBP", this->filepath, source)) {
    unpackedPackage = source.isDirectory();
    source.close();
  }

  constexpr char kPackageSuffix[] = "/package.epub";
  constexpr size_t kSuffixLen = sizeof(kPackageSuffix) - 1;
  if (this->filepath.size() > kSuffixLen &&
      this->filepath.compare(this->filepath.size() - kSuffixLen, kSuffixLen, kPackageSuffix) == 0) {
    const std::string parent = this->filepath.substr(0, this->filepath.size() - kSuffixLen);
    const std::string cachePrefix = cacheDir + "/";
    if (parent.compare(0, cachePrefix.size(), cachePrefix) == 0 &&
        Storage.exists((parent + Fb2::SOURCE_MARKER_FILE).c_str())) {
      cachePath = parent;
      isFb2Origin = true;
    }
  }
  if (cachePath.empty()) {
    cachePath = cacheDir + "/epub_" + std::to_string(std::hash<std::string>{}(this->filepath));
  }
}

std::string Epub::itemPath(const std::string& itemHref) const {
  const std::string normalized = FsHelpers::normalisePath(itemHref);
  return unpackedPackage ? filepath + "/" + normalized : normalized;
}

bool Epub::findContentOpfFile(std::string* contentOpfFile) const {
  const auto containerPath = "META-INF/container.xml";
  size_t containerSize;

  // Get file size without loading it all into heap
  if (!getItemSize(containerPath, &containerSize)) {
    LOG_ERR("EBP", "Could not find or size META-INF/container.xml");
    return false;
  }

  ContainerParser containerParser(containerSize);

  if (!containerParser.setup()) {
    return false;
  }

  // Stream read (reusing your existing stream logic)
  if (!readItemContentsToStream(containerPath, containerParser, 512)) {
    LOG_ERR("EBP", "Could not read META-INF/container.xml");
    return false;
  }

  // Extract the result
  if (containerParser.fullPath.empty()) {
    LOG_ERR("EBP", "Could not find valid rootfile in container.xml");
    return false;
  }

  *contentOpfFile = std::move(containerParser.fullPath);
  return true;
}

bool Epub::parseContentOpf(BookMetadataCache::BookMetadata& bookMetadata, OpfCacheMode cacheMode) {
  const unsigned long opfParseStart = millis();
  std::string contentOpfFilePath;
  if (!findContentOpfFile(&contentOpfFilePath)) {
    LOG_ERR("EBP", "Could not find content.opf in zip");
    return false;
  }

  contentBasePath = contentOpfFilePath.substr(0, contentOpfFilePath.find_last_of('/') + 1);

  LOG_DBG("EBP", "Parsing content.opf: %s", contentOpfFilePath.c_str());

  size_t contentOpfSize;
  if (!getItemSize(contentOpfFilePath, &contentOpfSize)) {
    LOG_ERR("EBP", "Could not get size of content.opf");
    return false;
  }
  LOG_DBG("EBP", "content.opf size=%zu bytes", contentOpfSize);

  ContentOpfParser opfParser(getCachePath(), getBasePath(), contentOpfSize,
                             cacheMode == OpfCacheMode::Enabled ? bookMetadataCache.get() : nullptr, isFb2Package());
  if (!opfParser.setup()) {
    LOG_ERR("EBP", "Could not setup content.opf parser");
    return false;
  }

  if (!readItemContentsToStream(contentOpfFilePath, opfParser, 1024)) {
    LOG_ERR("EBP", "Could not read content.opf");
    return false;
  }

  // Grab data from opfParser into epub
  bookMetadata.title = opfParser.title;
  bookMetadata.author = opfParser.author;
  bookMetadata.language = opfParser.language;
  bookMetadata.coverItemHref = opfParser.coverItemHref;
  bookMetadata.series = opfParser.series;
  bookMetadata.seriesIndex = opfParser.seriesIndex;
  bookMetadata.description = opfParser.description;

  // Guide-based cover fallback: if no cover found via metadata/properties,
  // or if the manifest-declared cover path is invalid, try extracting the image
  // reference from the guide's cover page XHTML.
  bool shouldTryGuideCoverFallback = bookMetadata.coverItemHref.empty();
  if (!bookMetadata.coverItemHref.empty()) {
    size_t coverItemSize = 0;
    if (!getItemSize(bookMetadata.coverItemHref, &coverItemSize)) {
      LOG_DBG("EBP", "Manifest cover not found in archive, trying guide cover fallback: %s",
              bookMetadata.coverItemHref.c_str());
      shouldTryGuideCoverFallback = true;
    }
  }

  if (shouldTryGuideCoverFallback && !opfParser.guideCoverPageHref.empty()) {
    LOG_DBG("EBP", "Trying guide cover page: %s", opfParser.guideCoverPageHref.c_str());
    size_t coverPageSize;
    uint8_t* coverPageData = readItemContentsToBytes(opfParser.guideCoverPageHref, &coverPageSize, true);
    if (coverPageData) {
      const std::string coverPageHtml(reinterpret_cast<char*>(coverPageData), coverPageSize);
      free(coverPageData);

      // Determine base path of the cover page for resolving relative image references
      std::string coverPageBase;
      const auto lastSlash = opfParser.guideCoverPageHref.rfind('/');
      if (lastSlash != std::string::npos) {
        coverPageBase = opfParser.guideCoverPageHref.substr(0, lastSlash + 1);
      }

      // Parse attributes rather than matching exact spelling/quotes. EPUB wrappers
      // commonly use single quotes, whitespace around '=', or SVG 2 href.
      struct CoverReferences {
        std::vector<std::string> paths;
        static void start(void* context, const char* name, const char** attrs) {
          auto& self = *static_cast<CoverReferences*>(context);
          const char* local = std::strrchr(name, ':');
          local = local ? local + 1 : name;
          if (std::strcmp(local, "img") != 0 && std::strcmp(local, "image") != 0) return;
          for (int i = 0; attrs[i]; i += 2) {
            if (std::strcmp(attrs[i], "src") == 0 || std::strcmp(attrs[i], "href") == 0 ||
                std::strcmp(attrs[i], "xlink:href") == 0) self.paths.emplace_back(attrs[i + 1]);
          }
        }
        static void end(void*, const char*) {}
      } references;
      SaxParser parser;
      if (parser.init(&references, CoverReferences::start, CoverReferences::end)) {
        parser.feed(reinterpret_cast<const uint8_t*>(coverPageHtml.data()), coverPageHtml.size());
        parser.finalize();
      }
      // Keep the old recovery route for malformed publisher HTML which is not
      // well-formed XML (for example an undeclared &nbsp; before the image).
      if (references.paths.empty()) {
        for (const char* pattern : {"xlink:href=\"", "src=\""}) {
          size_t pos = 0;
          while ((pos = coverPageHtml.find(pattern, pos)) != std::string::npos) {
            pos += std::strlen(pattern);
            const auto end = coverPageHtml.find('"', pos);
            if (end != std::string::npos) references.paths.emplace_back(coverPageHtml.substr(pos, end - pos));
          }
        }
      }
      std::string imageRef;
      for (const auto& ref : references.paths) {
        if (!FsHelpers::hasPngExtension(ref) && !FsHelpers::hasJpgExtension(ref)) continue;
        const auto candidate = FsHelpers::normalisePath(FsHelpers::decodeUriEscapes(coverPageBase + ref));
        size_t imageSize = 0;
        if (getItemSize(candidate, &imageSize) && imageSize != 0) { imageRef = ref; break; }
      }

      if (!imageRef.empty()) {
        bookMetadata.coverItemHref = FsHelpers::normalisePath(FsHelpers::decodeUriEscapes(coverPageBase + imageRef));
        LOG_DBG("EBP", "Found cover image from guide: %s", bookMetadata.coverItemHref.c_str());
      }
    }
  }

  auto hasReadableCover = [&](const std::string& path) {
    if (path.empty()) return false;
    size_t coverSize = 0;
    return getItemSize(path, &coverSize);
  };

  if (!unpackedPackage && !hasReadableCover(bookMetadata.coverItemHref)) {
    if (!bookMetadata.coverItemHref.empty()) {
      LOG_DBG("EBP", "Cover href unresolved, trying common cover candidates: %s", bookMetadata.coverItemHref.c_str());
    }

    // Single forward pass through the ZIP central directory.
    // For each image entry, lowercase the basename and compare against known cover stems.
    // One SD scan regardless of EPUB size — no candidate string construction, no map.
    static constexpr const char* kCoverStems[] = {
        "cover", "frontcover", "titlepage", "title", "cover-image", "coverimage",
    };

    // An unresolved nonempty href is not a successful match. Leaving it here
    // made the callback below skip every valid ZIP candidate forever.
    bookMetadata.coverItemHref.clear();
    const unsigned long coverBatchStart = millis();
    ZipFile zip(filepath);
    primeZip(zip);
    zip.streamCentralDirectoryNames([&](std::string_view path) {
      if (!bookMetadata.coverItemHref.empty()) return;  // already found
      if (!FsHelpers::hasJpgExtension(path) && !FsHelpers::hasPngExtension(path)) return;

      // Extract and lowercase the basename (after last '/').
      const size_t slash = path.rfind('/');
      const std::string_view name = (slash != std::string_view::npos) ? path.substr(slash + 1) : path;
      const size_t dot = name.rfind('.');
      const std::string_view stem = (dot != std::string_view::npos) ? name.substr(0, dot) : name;

      // Lowercase the stem into a small stack buffer — stems are short.
      char lower[64];
      if (stem.size() >= sizeof(lower)) return;
      for (size_t i = 0; i < stem.size(); ++i)
        lower[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(stem[i])));
      lower[stem.size()] = '\0';

      for (const char* s : kCoverStems) {
        if (strcmp(lower, s) == 0) {
          bookMetadata.coverItemHref = std::string{path};
          LOG_DBG("EBP", "Found cover image via ZIP scan in %lu ms: %s", millis() - coverBatchStart,
                  bookMetadata.coverItemHref.c_str());
          return;
        }
      }
    });

    if (bookMetadata.coverItemHref.empty()) {
      LOG_DBG("EBP", "Cover ZIP scan found no match (%lu ms)", millis() - coverBatchStart);
    }
  }

  bookMetadata.textReferenceHref = opfParser.textReferenceHref;

  if (!opfParser.tocNcxPath.empty()) {
    tocNcxItem = opfParser.tocNcxPath;
  }

  if (!opfParser.tocNavPath.empty()) {
    tocNavItem = opfParser.tocNavPath;
  }

  if (!opfParser.pageMapPath.empty()) {
    pageMapItem = opfParser.pageMapPath;
  }

  if (!opfParser.cssFiles.empty()) {
    cssFiles = opfParser.cssFiles;
  }

  LOG_DBG("EBP", "parseContentOpf total=%lu ms", millis() - opfParseStart);
  LOG_DBG("EBP", "Successfully parsed content.opf");
  return true;
}

bool Epub::parseTocNcxFile() const {
  // the ncx file should have been specified in the content.opf file
  if (tocNcxItem.empty()) {
    LOG_DBG("EBP", "No ncx file specified");
    return false;
  }

  LOG_DBG("EBP", "Parsing toc ncx file: %s", tocNcxItem.c_str());

  size_t ncxSize = 0;
  if (!getItemSize(tocNcxItem, &ncxSize)) {
    Storage.remove((getCachePath() + "/pagelist.bin").c_str());
    return false;
  }

  // Stream <pageList> entries straight to pagelist.bin (long printed-page lists used to
  // blow the X3 heap when accumulated in a std::vector — see PageListSink).
  PageListSink ncxPageListSink(getCachePath());
  TocNcxParser ncxParser(contentBasePath, ncxSize, bookMetadataCache.get(), &ncxPageListSink);

  if (!ncxParser.setup()) {
    LOG_ERR("EBP", "Could not setup toc ncx parser");
    Storage.remove((getCachePath() + "/pagelist.bin").c_str());
    return false;
  }

  if (!readItemContentsToStream(tocNcxItem, ncxParser, 1024)) {
    LOG_ERR("EBP", "Could not stream toc ncx data");
    Storage.remove((getCachePath() + "/pagelist.bin").c_str());
    return false;
  }

  // Flush u16 count + close pagelist.bin (or remove it if no <pageList> entries were
  // streamed). The section builder later reads this file to stamp printed-page labels
  // onto rendered pages without re-parsing the NCX.
  ncxPageListSink.finalize();

  LOG_DBG("EBP", "Parsed TOC items");
  return true;
}

bool Epub::parseTocNavFile() const {
  // the nav file should have been specified in the content.opf file (EPUB 3)
  if (tocNavItem.empty()) {
    LOG_DBG("EBP", "No nav file specified");
    return false;
  }

  LOG_DBG("EBP", "Parsing toc nav file: %s", tocNavItem.c_str());

  size_t navSize = 0;
  if (!getItemSize(tocNavItem, &navSize)) {
    Storage.remove((getCachePath() + "/pagelist.bin").c_str());
    return false;
  }

  // Note: We can't use `contentBasePath` here as the nav file may be in a different folder to the content.opf
  // and the HTMLX nav file will have hrefs relative to itself
  // Stream <nav epub:type="page-list"> entries straight to pagelist.bin (see PageListSink).
  PageListSink navPageListSink(getCachePath());
  TocNavParser navParser(tocNavItem, navSize, bookMetadataCache.get(), &navPageListSink);

  if (!navParser.setup()) {
    LOG_ERR("EBP", "Could not setup toc nav parser");
    Storage.remove((getCachePath() + "/pagelist.bin").c_str());
    return false;
  }

  if (!readItemContentsToStream(tocNavItem, navParser, 1024)) {
    LOG_ERR("EBP", "Could not stream toc nav data");
    Storage.remove((getCachePath() + "/pagelist.bin").c_str());
    return false;
  }

  // Flush u16 count + close pagelist.bin (or remove it if no entries were streamed).
  navPageListSink.finalize();

  LOG_DBG("EBP", "Parsed TOC nav items");
  return true;
}

bool Epub::parsePageMapFile() const {
  // EPUB 2.01 page-map.xml: a separate top-level manifest item with media-type
  // "application/oebps-page-map+xml". Structure is a flat list of <page name="..." href="..."/>.
  if (pageMapItem.empty()) {
    LOG_DBG("EBP", "No page-map file specified");
    return false;
  }

  LOG_DBG("EBP", "Parsing page-map file: %s", pageMapItem.c_str());

  size_t pageMapSize = 0;
  if (!getItemSize(pageMapItem, &pageMapSize)) {
    Storage.remove((getCachePath() + "/pagelist.bin").c_str());
    return false;
  }

  // page-map hrefs are relative to the page-map file itself (typically content.opf's dir).
  const std::string pageMapBasePath = pageMapItem.substr(0, pageMapItem.find_last_of('/') + 1);
  // Stream page-map entries straight to pagelist.bin (see PageListSink).
  PageListSink pageMapPageListSink(getCachePath());
  PageMapParser pageMapParser(pageMapBasePath, pageMapSize, &pageMapPageListSink);

  if (!pageMapParser.setup()) {
    LOG_ERR("EBP", "Could not setup page-map parser");
    Storage.remove((getCachePath() + "/pagelist.bin").c_str());
    return false;
  }

  if (!readItemContentsToStream(pageMapItem, pageMapParser, 1024)) {
    LOG_ERR("EBP", "Could not stream page-map data");
    Storage.remove((getCachePath() + "/pagelist.bin").c_str());
    return false;
  }

  pageMapPageListSink.finalize();
  LOG_DBG("EBP", "Parsed page-map entries");
  return true;
}

void Epub::primeZip(ZipFile& zip) const {
  if (!zipDetailsCached_) return;
  ZipFile::ZipDetails d;
  d.centralDirOffset = zipCentralDirOffset_;
  d.totalEntries = zipTotalEntries_;
  d.isSet = true;
  zip.seedDetails(d);
}

void Epub::adoptZipDetails(const ZipFile& zip) const {
  const auto& d = zip.details();
  if (!d.isSet || zipDetailsCached_) return;
  zipCentralDirOffset_ = d.centralDirOffset;
  zipTotalEntries_ = d.totalEntries;
  zipDetailsCached_ = true;
}

bool Epub::computeZipFingerprint(uint64_t* out) const {
  if (unpackedPackage) return false;
  if (!zipFingerprintComputed_) {
    ZipFile zip(filepath);
    primeZip(zip);
    zipFingerprintValid_ = zip.contentFingerprint(&zipFingerprint_);
    zipFingerprintComputed_ = true;
    adoptZipDetails(zip);
  }
  if (!zipFingerprintValid_) return false;
  *out = zipFingerprint_;
  return true;
}

namespace {
constexpr uint32_t FINGERPRINT_MAGIC = 0x31504658;  // "XFP1"
constexpr const char* FINGERPRINT_FILE = "/fingerprint.bin";
}  // namespace

bool Epub::readStoredFingerprint(uint64_t* out) const {
  FsFile f;
  if (!Storage.openFileForRead("EBP", cachePath + FINGERPRINT_FILE, f)) return false;
  uint32_t magic = 0;
  uint64_t fp = 0;
  const bool ok = f.read(&magic, sizeof(magic)) == sizeof(magic) && magic == FINGERPRINT_MAGIC &&
                  f.read(&fp, sizeof(fp)) == sizeof(fp);
  f.close();
  if (ok) *out = fp;
  return ok;
}

void Epub::writeStoredFingerprint(const uint64_t fp) const {
  FsFile f;
  if (!Storage.openFileForWrite("EBP", cachePath + FINGERPRINT_FILE, f)) {
    LOG_ERR("EBP", "Could not write fingerprint sidecar");
    return;
  }
  f.write(reinterpret_cast<const uint8_t*>(&FINGERPRINT_MAGIC), sizeof(FINGERPRINT_MAGIC));
  f.write(reinterpret_cast<const uint8_t*>(&fp), sizeof(fp));
  f.close();
}

bool Epub::needsFirstOpenIndexing(const bool skipLoadingCss) const {
  // Spine/TOC cache missing -> load() rebuilds it (content.opf + TOC/NCX + book.bin).
  if (!BookMetadataCache::cacheExists(cachePath)) return true;
  // Compiled CSS rules cache missing -> load() runs the (slow) CSS compile.
  if (!skipLoadingCss && !CssParser(cachePath).hasCache()) return true;
  // Book content changed at the same path -> load() wipes the cache and rebuilds.
  uint64_t zipFp = 0, storedFp = 0;
  if (computeZipFingerprint(&zipFp) && readStoredFingerprint(&storedFp) && storedFp != zipFp) return true;
  return false;
}

void Epub::loadImageManifest() {
  // Return immediately if already loaded (e.g. during this same session).
  if (imageManifest && imageManifest->isLoaded()) return;

  imageManifest.reset(new (std::nothrow) EpubImageManifest());
  if (!imageManifest) {
    LOG_ERR("EBP", "Failed to alloc EpubImageManifest");
    return;
  }
  // Loads images.bin if present, else starts an empty cache. Either way the manifest fills
  // incrementally via ensureResolved() as section indexing first encounters each image, so
  // there is no up-front whole-book header scan.
  imageManifest->load(cachePath);
}

void Epub::discoverCssFilesFromZip() {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    LOG_ERR("EBP", "Cannot discover CSS from ZIP because book metadata cache is not loaded");
    return;
  }

  // Use streamCentralDirectoryNames (O(1) heap, fixed 256-byte stack buffer per entry)
  // instead of loadAllFileStatSlims(). The old path built a full unordered_map of every
  // ZIP entry — on EPUBs with 3000+ entries this consumed ~200 KB and crashed.
  if (unpackedPackage) return;  // generated FB2 OPF lists its stylesheet explicitly
  ZipFile zf(filepath);
  primeZip(zf);

  const size_t lastSlash = contentBasePath.find_last_of('/');
  const std::string opfDir = (lastSlash != std::string::npos) ? contentBasePath.substr(0, lastSlash + 1) : "";

  if (!zf.streamCentralDirectoryNames([&](std::string_view filePath) {
        if (!opfDir.empty() && filePath.find(opfDir) != 0) return;
        if (FsHelpers::hasCssExtension(filePath)) {
          if (std::find(cssFiles.begin(), cssFiles.end(), filePath) == cssFiles.end()) {
            LOG_DBG("EBP", "Discovered CSS file via ZIP enumeration: %.*s", (int)filePath.size(), filePath.data());
            cssFiles.push_back(std::string{filePath});
          }
        }
      })) {
    LOG_ERR("EBP", "Failed to stream ZIP central directory for CSS discovery");
  }
}

void Epub::parseCssFiles() const {
  // Maximum CSS file size we'll attempt to parse (uncompressed)
  // Larger files risk memory exhaustion on ESP32
  constexpr size_t MAX_CSS_FILE_SIZE = 128 * 1024;  // 128KB
  // Minimum heap required before attempting CSS parsing
  // Base heap for a compile-mode CSS parse (parser state + SD buffers + reserve); the per-file
  // gate adds the stylesheet's size on top. Replaces a flat 64 KB gate that rejected small
  // stylesheets whenever the reader opened with a resident framebuffer and modest free heap.
  constexpr size_t CSS_PARSE_BASE_HEAP_BYTES = 24 * 1024;

  if (cssFiles.empty()) {
    LOG_DBG("EBP", "No CSS files to parse, but CssParser created for inline styles");
  }

  LOG_DBG("EBP", "CSS files to parse: %zu", cssFiles.size());

  // See if we have a cached version of the CSS rules
  if (cssParser->hasCache()) {
    LOG_DBG("EBP", "CSS cache exists, skipping parseCssFiles");
    return;
  }

  // No cache yet - parse CSS files
  if (!cssParser->beginCacheCompile()) {
    LOG_ERR("EBP", "Failed to start CSS compile pipeline");
    return;
  }

  bool skippedForLowHeap = false;
  for (const auto& cssPath : cssFiles) {
    LOG_DBG("EBP", "Parsing CSS file: %s", cssPath.c_str());

    // Check CSS file size before decompressing - skip files that are too large
    size_t cssFileSize = 0;
    if (getItemSize(cssPath, &cssFileSize)) {
      if (cssFileSize > MAX_CSS_FILE_SIZE) {
        LOG_ERR("EBP", "CSS file too large (%zu bytes > %zu max), skipping: %s", cssFileSize, MAX_CSS_FILE_SIZE,
                cssPath.c_str());
        continue;
      }
    }

    // Dynamic heap gate: the compile-mode parse streams characters through fixed-size buffers and
    // stages rules to a temp SD file, so its heap need is a small base working set plus
    // per-selector bookkeeping that scales with the stylesheet — not the flat 64 KB the old gate
    // demanded (observed skipping a 3.3 KB stylesheet at 63.8 KB free, silently stripping the
    // book's styles). Base covers parser state + SD buffers + reserve; 1x file size generously
    // covers the selector-offset staging. Unknown size (lookup failed) gates on the base alone.
    const uint32_t freeHeap = ESP.getFreeHeap();
    const size_t neededHeap = CSS_PARSE_BASE_HEAP_BYTES + cssFileSize;
    if (freeHeap < neededHeap) {
      LOG_ERR("EBP", "Insufficient heap for CSS parsing (%u bytes free, need %zu), skipping: %s", freeHeap, neededHeap,
              cssPath.c_str());
      skippedForLowHeap = true;
      continue;
    }

    // Extract CSS file to temp location
    const auto tmpCssPath = getCachePath() + "/.tmp.css";
    FsFile tempCssFile;
    if (!Storage.openFileForWrite("EBP", tmpCssPath, tempCssFile)) {
      LOG_ERR("EBP", "Could not create temp CSS file");
      continue;
    }
    if (!readItemContentsToStream(cssPath, tempCssFile, 1024)) {
      LOG_ERR("EBP", "Could not read CSS file: %s", cssPath.c_str());
      tempCssFile.close();
      Storage.remove(tmpCssPath.c_str());
      continue;
    }
    tempCssFile.close();

    // Parse the CSS file
    if (!Storage.openFileForRead("EBP", tmpCssPath, tempCssFile)) {
      LOG_ERR("EBP", "Could not open temp CSS file for reading");
      Storage.remove(tmpCssPath.c_str());
      continue;
    }
    const bool compiledOk = cssParser->appendCompiledFromStream(tempCssFile);
    tempCssFile.close();
    Storage.remove(tmpCssPath.c_str());
    if (!compiledOk) {
      // Once the compile pipeline fails (I/O error or MAX_RULES hit) it stays failed for the
      // rest of this session — endCacheCompile() will discard everything below — so parsing
      // further stylesheets is pure wasted SD I/O.
      LOG_ERR("EBP", "Failed to compile CSS file: %s, aborting CSS compile", cssPath.c_str());
      break;
    }
  }

  // A stylesheet skipped for low heap must NOT produce a persisted cache: an incomplete (or
  // empty) index loads as valid on every later open — hasCache() then short-circuits the
  // re-parse — so one low-heap open would permanently strip the book's styles (observed
  // on-device). Abort instead; with no cache on disk the next open re-parses, and that
  // missing-cache path also invalidates the section caches built unstyled this session.
  if (skippedForLowHeap) {
    cssParser->abortCacheCompile();
    LOG_ERR("EBP", "CSS cache not persisted (stylesheet skipped on low heap); will re-parse on next open");
    cssParser->clear();
    return;
  }

  // Finalize compact cache for next time.
  if (!cssParser->endCacheCompile()) {
    LOG_ERR("EBP", "Failed to finalize CSS rules cache");
  }

  LOG_DBG("EBP", "Loaded %zu CSS style rules from %zu files", cssParser->ruleCount(), cssFiles.size());
  cssParser->clear();
}

// load in the meta data for the epub file
bool Epub::load(const bool buildIfMissing, const bool skipLoadingCss) {
  LOG_DBG("EBP", "Loading ePub: %s", filepath.c_str());
  tocReliability = TocReliability::Unknown;

  // Initialize spine/TOC cache
  bookMetadataCache.reset(new BookMetadataCache(cachePath));
  // Always create CssParser - needed for inline style parsing even without CSS files
  cssParser.reset(new CssParser(cachePath));

  // Detect a book replaced in place: the cache key is derived from the file path
  // only, so identical path + different content would silently serve a stale
  // cache. fingerprint.bin pins the ZIP content fingerprint the cache was built
  // from; a mismatch invalidates the entire cache dir (sections, CSS, thumbs —
  // all derived from the old bytes).
  uint64_t zipFp = 0;
  const bool haveFp = computeZipFingerprint(&zipFp);
  if (haveFp && BookMetadataCache::cacheExists(cachePath)) {
    uint64_t storedFp = 0;
    if (!readStoredFingerprint(&storedFp)) {
      // Pre-fingerprint cache (created before this firmware): adopt the current
      // content instead of forcing every existing book through a full rebuild.
      writeStoredFingerprint(zipFp);
    } else if (storedFp != zipFp) {
      LOG_INF("EBP", "Book content changed at same path, rebuilding cache");
      if (!clearCache(false, true)) return false;
    }
  }

  // Try to load existing cache first
  if (bookMetadataCache->load()) {
    if (!skipLoadingCss) {
      // Rebuild CSS cache when missing or when cache version changed (loadFromCache removes stale file)
      if (!cssParser->hasCache() || !cssParser->loadFromCache()) {
        LOG_DBG("EBP", "CSS rules cache missing or stale, attempting to parse CSS files");
        cssParser->deleteCache();

        if (!parseContentOpf(bookMetadataCache->coreMetadata, OpfCacheMode::Disabled)) {
          LOG_ERR("EBP", "Could not parse content.opf from cached bookMetadata for CSS files");
          // continue anyway - book will work without CSS and we'll still load any inline style CSS
        } else {
          // Handle case where CSS files are not listed in OPF manifest
          // but are still referenced by HTML files - discover and parse them too
          discoverCssFilesFromZip();
        }
        parseCssFiles();
        // Invalidate section caches so they are rebuilt with the new CSS
        Storage.removeDir((cachePath + "/sections").c_str());
      }
    }
    LOG_DBG("EBP", "Loaded ePub: %s", filepath.c_str());
    return true;
  }

  // If we didn't load from cache above and we aren't allowed to build, fail now
  if (!buildIfMissing) {
    return false;
  }

  // Cache doesn't exist or is invalid, build it
  LOG_DBG("EBP", "Cache not found, building spine/TOC cache");
  setupCacheDir();

  const uint32_t indexingStart = millis();

  // Begin building cache - stream entries to disk immediately
  if (!bookMetadataCache->beginWrite()) {
    LOG_ERR("EBP", "Could not begin writing cache");
    return false;
  }

  // OPF Pass
  const uint32_t opfStart = millis();
  BookMetadataCache::BookMetadata bookMetadata;
  if (!bookMetadataCache->beginContentOpfPass()) {
    LOG_ERR("EBP", "Could not begin writing content.opf pass");
    return false;
  }
  if (!parseContentOpf(bookMetadata, OpfCacheMode::Enabled)) {
    LOG_ERR("EBP", "Could not parse content.opf");
    return false;
  }
  if (!bookMetadataCache->endContentOpfPass()) {
    LOG_ERR("EBP", "Could not end writing content.opf pass");
    return false;
  }
  LOG_INF("EBP", "OPF pass completed in %lu ms", millis() - opfStart);

  // TOC Pass - try EPUB 3 nav first, fall back to NCX
  const uint32_t tocStart = millis();
  if (!bookMetadataCache->beginTocPass(isFb2Package())) {
    LOG_ERR("EBP", "Could not begin writing toc pass");
    return false;
  }

  bool tocParsed = false;
  bool navAttempted = false;

  // Try EPUB 3 nav document first (preferred)
  if (!tocNavItem.empty()) {
    navAttempted = true;
    LOG_DBG("EBP", "Attempting to parse EPUB 3 nav document");
    tocParsed = parseTocNavFile();
  }

  // Fall back to NCX if nav parsing failed or wasn't available
  if (!tocParsed && !tocNcxItem.empty()) {
    if (navAttempted && !bookMetadataCache->resetTocPassOutput()) {
      LOG_ERR("EBP", "Could not reset TOC temp output before NCX fallback");
      return false;
    }
    LOG_DBG("EBP", "Falling back to NCX TOC");
    tocParsed = parseTocNcxFile();
  }

  if (!tocParsed) {
    LOG_ERR("EBP", "Warning: Could not parse any TOC format");
    // Continue anyway - book will work without TOC
  }

  // EPUB 2.01 page-map.xml — only parse if neither NCX <pageList> nor nav page-list
  // wrote a pagelist.bin already (so an explicit NCX/nav printed-page list always wins).
  if (!pageMapItem.empty()) {
    const auto pageListPath = getCachePath() + "/pagelist.bin";
    if (!Storage.exists(pageListPath.c_str())) {
      parsePageMapFile();
    }
  }

  if (!bookMetadataCache->endTocPass()) {
    LOG_ERR("EBP", "Could not end writing toc pass");
    return false;
  }
  LOG_INF("EBP", "TOC pass completed in %lu ms", millis() - tocStart);

  // Close the cache files
  if (!bookMetadataCache->endWrite()) {
    LOG_ERR("EBP", "Could not end writing cache");
    return false;
  }

  // Build final book.bin
  const uint32_t buildStart = millis();
  if (!bookMetadataCache->buildBookBin(filepath, bookMetadata, unpackedPackage)) {
    LOG_ERR("EBP", "Could not update mappings and sizes");
    return false;
  }
  LOG_INF("EBP", "buildBookBin completed in %lu ms", millis() - buildStart);
  LOG_INF("EBP", "Total indexing completed in %lu ms", millis() - indexingStart);

  if (!bookMetadataCache->cleanupTmpFiles()) {
    LOG_DBG("EBP", "Could not cleanup tmp files - ignoring");
  }

  // Reload the cache from disk so it's in the correct state
  bookMetadataCache.reset(new BookMetadataCache(cachePath));
  if (!bookMetadataCache->load()) {
    LOG_ERR("EBP", "Failed to reload cache after writing");
    return false;
  }

  if (!skipLoadingCss) {
    // Handle case where CSS files are not listed in OPF manifest
    // but are still referenced by HTML files - discover and parse them too
    discoverCssFilesFromZip();
    // Parse CSS files after cache reload
    parseCssFiles();
    Storage.removeDir((cachePath + "/sections").c_str());
  }

  // Pin the content this cache was built from (see the staleness check above).
  if (haveFp) writeStoredFingerprint(zipFp);

  LOG_DBG("EBP", "Loaded ePub: %s", filepath.c_str());
  return true;
}

bool Epub::loadForCover() {
  // Cover-only load: get coverItemHref WITHOUT building the spine/TOC book.bin (which, on a huge
  // book, is both slow and the site of the large manifest-index build). Used by RecentBooks / Home
  // cover thumbnails so showing a thumbnail never triggers a full-book parse.
  bookMetadataCache.reset(new BookMetadataCache(cachePath));
  cssParser.reset(new CssParser(cachePath));  // constructed for API symmetry; not parsed here

  // Fast path: a book.bin already exists — it carries coverItemHref, no OPF parse needed.
  if (bookMetadataCache->load()) {
    const auto& href = bookMetadataCache->coreMetadata.coverItemHref;
    size_t imageSize = 0;
    if (coverImageCachedValidOnly() || (!href.empty() && getItemSize(href, &imageSize) && imageSize != 0)) return true;
    // Older book.bin files may contain an absent/broken cover reference. Repair
    // only that field; never invalidate spine indexes, reading positions or notes.
    BookMetadataCache::BookMetadata repaired;
    if (parseContentOpf(repaired, OpfCacheMode::Disabled))
      bookMetadataCache->coreMetadata.coverItemHref = std::move(repaired.coverItemHref);
    return true;
  }

  // No cache: metadata-only OPF parse. OpfCacheMode::Disabled passes a null cache to ContentOpfParser,
  // so NO manifest item index / .items.bin / spine cache is built — only title/author/coverItemHref
  // are extracted. This is the whole point: a 1732-spine book contributes no giant index here.
  if (!parseContentOpf(bookMetadataCache->coreMetadata, OpfCacheMode::Disabled)) {
    LOG_INF("EBP", "loadForCover: content.opf parse failed for %s", filepath.c_str());
    return false;
  }
  if (bookMetadataCache->coreMetadata.coverItemHref.empty()) {
    return false;  // no discoverable cover — caller shows a placeholder
  }
  // Mark loaded so ensureCoverImageCached()'s isLoaded() gate passes. Spine/TOC stay empty — the
  // caller uses only the cover path (documented on loadForCover / markCoverMetadataLoaded).
  bookMetadataCache->markCoverMetadataLoaded();
  return true;
}

bool Epub::loadForMetadata() {
  // Metadata-only load: see the header for why this exists (issue #104 — the series-sequel scan used
  // to full-load every EPUB in the folder). Structured exactly like loadForCover(); the only
  // difference is which field the caller goes on to read, so neither marks the other's data valid.
  bookMetadataCache.reset(new BookMetadataCache(cachePath));
  cssParser.reset(new CssParser(cachePath));  // constructed for API symmetry; not parsed here

  // Fast path: an existing book.bin already carries title/author/series, no OPF parse needed.
  if (bookMetadataCache->load()) {
    return true;
  }

  // No cache: metadata-only OPF parse. OpfCacheMode::Disabled passes a null cache to
  // ContentOpfParser, so no manifest item index / .items.bin / spine cache is built.
  if (!parseContentOpf(bookMetadataCache->coreMetadata, OpfCacheMode::Disabled)) {
    LOG_INF("EBP", "loadForMetadata: content.opf parse failed for %s", filepath.c_str());
    return false;
  }
  // Mark loaded for API symmetry with loadForCover(); spine/TOC stay empty and must not be used.
  bookMetadataCache->markCoverMetadataLoaded();
  return true;
}

bool Epub::clearCache(const bool preserveThumbs, const bool preserveUserState) const {
  if (!Storage.exists(cachePath.c_str())) {
    LOG_DBG("EPB", "Cache does not exist, no action needed");
    return true;
  }

  // The FB2 package and its source indexes live in the same directory as the
  // EPUB-derived caches. Never remove that directory from the Epub layer;
  // Fb2::clearCache() owns full-package invalidation and preserves user state.
  if (isFb2Origin) {
    bool success = true;
    for (const auto* directory : {"/sections", "/spine_src", "/img"}) {
      const std::string path = cachePath + directory;
      if (Storage.exists(path.c_str()) && !Storage.removeDir(path.c_str())) success = false;
    }
    for (const char* name : {"/book.bin", "/spine.bin.tmp", "/toc.bin.tmp", "/css_rules.cache", "/images.bin",
                             "/footnotes.bin", "/pagelist.bin"}) {
      const std::string path = cachePath + name;
      if (Storage.exists(path.c_str()) && !Storage.remove(path.c_str())) success = false;
    }
    if (!preserveThumbs) {
      for (const char* name : {"/cover.bmp", "/cover_crop.bmp", "/cover.img"}) {
        const std::string path = cachePath + name;
        if (Storage.exists(path.c_str()) && !Storage.remove(path.c_str())) success = false;
      }
    }
    return success;
  }

  if (!preserveThumbs && !preserveUserState) {
    if (!Storage.removeDir(cachePath.c_str())) {
      LOG_ERR("EPB", "Failed to clear cache");
      return false;
    }
    LOG_DBG("EPB", "Cache cleared successfully");
    return true;
  }

  FsFile dir = Storage.open(cachePath.c_str());
  if (!dir || !dir.isDirectory()) {
    LOG_ERR("EPB", "Failed to open cache dir for selective clear");
    if (dir) dir.close();
    return false;
  }

  char nameBuf[128];
  bool anyFailed = false;
  for (FsFile f = dir.openNextFile(); f; f = dir.openNextFile()) {
    const size_t nameLength = f.getName(nameBuf, sizeof(nameBuf));
    const bool isDirectory = f.isDirectory();
    f.close();
    if (!nameLength || nameLength == sizeof(nameBuf) - 1) {
      anyFailed = true;
      continue;
    }

    const std::string name(nameBuf);
    if (preserveThumbs && (FsHelpers::hasBmpExtension(name) || name == "cover.img" ||
                           "/" + name == CoverCacheVersion::MARKER)) {
      continue;
    }
    if (preserveUserState && (name == "progress.bin" || name == "progress.bin.bak" || name == "stats.bin" ||
                              name == "bookmarks.bin" || name == "reader_settings.bin")) {
      continue;
    }

    const std::string fullPath = cachePath + "/" + name;
    if (!(isDirectory ? Storage.removeDir(fullPath.c_str()) : Storage.remove(fullPath.c_str()))) {
      LOG_ERR("EPB", "Failed to remove cache file: %s", fullPath.c_str());
      anyFailed = true;
    }
  }
  dir.close();

  if (!anyFailed) LOG_DBG("EPB", "Cache cleared successfully");
  return !anyFailed;
}

void Epub::setupCacheDir() const {
  if (Storage.exists(cachePath.c_str())) {
    return;
  }

  Storage.mkdir(cachePath.c_str());
}

const std::string& Epub::getCachePath() const { return cachePath; }

const std::string& Epub::getPath() const { return filepath; }

const std::string& Epub::getTitle() const {
  static std::string blank;
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    return blank;
  }

  return bookMetadataCache->coreMetadata.title;
}

const std::string& Epub::getAuthor() const {
  static std::string blank;
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    return blank;
  }

  return bookMetadataCache->coreMetadata.author;
}

const std::string& Epub::getLanguage() const {
  static std::string blank;
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    return blank;
  }

  return bookMetadataCache->coreMetadata.language;
}

const std::string& Epub::getSeries() const {
  static std::string blank;
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    return blank;
  }
  return bookMetadataCache->coreMetadata.series;
}

const std::string& Epub::getSeriesIndex() const {
  static std::string blank;
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    return blank;
  }
  return bookMetadataCache->coreMetadata.seriesIndex;
}

const std::string& Epub::getDescription() const {
  static std::string blank;
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    return blank;
  }
  return bookMetadataCache->coreMetadata.description;
}

std::string Epub::getCoverBmpPath(bool cropped) const {
  CoverCacheVersion::ensureCurrent(cachePath);
  const auto coverFileName = std::string("cover") + (cropped ? "_crop" : "");
  return cachePath + "/" + coverFileName + ".bmp";
}

std::string Epub::getCoverImageCachePath() const { return cachePath + "/cover.img"; }

std::string Epub::getCoverItemHref() const {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) return "";
  return bookMetadataCache->coreMetadata.coverItemHref;
}

bool Epub::coverImageCachedValidOnly() const {
  const auto coverCachePath = getCoverImageCachePath();
  if (!Storage.exists(coverCachePath.c_str())) return false;
  FsFile existing;
  if (!Storage.openFileForRead("EBP", coverCachePath, existing)) {
    existing.close();
    return true;  // can't open to validate — assume valid, let the decode fail if needed
  }
  const bool nonEmpty = existing.size() > 0;
  const auto fmt = detectCoverImageFormat(existing);
  existing.close();
  return nonEmpty && fmt != ImageFormatDetector::Format::Unknown;
}

bool Epub::coverImageCachedAndValid(bool allowExtract) const {
  // Fast path: already-extracted and valid — no inflate needed in either mode.
  if (coverImageCachedValidOnly()) return true;
  // Not cached. Only the extracting mode may inflate it now; the non-extracting mode
  // defers to a sliced extractor so a multi-MB inflate never runs in one loop() tick.
  return allowExtract && ensureCoverImageCached();
}

bool Epub::ensureCoverImageCached() const {
  const auto coverCachePath = getCoverImageCachePath();
  if (Storage.exists(coverCachePath.c_str())) {
    FsFile existing;
    if (Storage.openFileForRead("EBP", coverCachePath, existing)) {
      const auto fmt = detectCoverImageFormat(existing);
      existing.close();
      if (fmt != ImageFormatDetector::Format::Unknown) return true;
    } else {
      existing.close();
      return true;  // can't open to validate — assume valid, let generateThumbBmp fail if needed
    }
    LOG_ERR("EBP", "Cached cover.img has unsupported format, deleting: %s", coverCachePath.c_str());
    Storage.remove(coverCachePath.c_str());
  }

  // Sidecar cover: a managed .cover.jpg/.cover.png, then a legacy
  // .jpg/.jpeg/.png/.bmp beside the source book, takes priority over the
  // embedded image. FB2 is read through a generated package, so resolve that
  // package back to the user's original .fb2/.zip before looking beside it.
  const std::string coverBookPath = isFb2Origin ? Fb2::resolveOriginalPath(filepath) : filepath;
  const auto sep = coverBookPath.find_last_of("/\\");
  auto dot = coverBookPath.rfind('.');
  if (FsHelpers::checkFileExtension(coverBookPath, ".fb2.zip") && dot != std::string::npos && dot >= 4) dot -= 4;
  if (dot != std::string::npos && (sep == std::string::npos || dot > sep)) {
    const std::string base = coverBookPath.substr(0, dot);
    for (const char* ext :
         {".cover.jpg", ".cover.jpeg", ".cover.png", ".cover.bmp", ".cover.JPG", ".cover.JPEG", ".cover.PNG",
          ".cover.BMP", ".jpg", ".jpeg", ".png", ".bmp", ".JPG", ".JPEG", ".PNG", ".BMP"}) {
      const std::string candidate = base + ext;
      if (Storage.exists(candidate.c_str())) {
        LOG_DBG("EBP", "Using sidecar cover: %s", candidate.c_str());
        FsFile src;
        if (!Storage.openFileForRead("EBP", candidate, src)) break;
        FsFile dst;
        if (!Storage.openFileForWrite("EBP", coverCachePath, dst)) {
          src.close();
          break;
        }
        uint8_t buf[512];
        int n;
        while ((n = src.read(buf, sizeof(buf))) > 0) dst.write(buf, n);
        src.close();
        dst.close();
        if (Storage.exists(coverCachePath.c_str())) {
          LOG_DBG("EBP", "Sidecar cover cached: %s", coverCachePath.c_str());
          return true;
        }
        break;
      }
    }
  }

  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    LOG_ERR("EBP", "Cannot extract cover image, cache not loaded");
    return false;
  }

  const auto coverImageHref = bookMetadataCache->coreMetadata.coverItemHref;
  if (coverImageHref.empty()) {
    LOG_ERR("EBP", "No known cover image");
    return false;
  }

  FsFile coverFile;
  if (!Storage.openFileForWrite("EBP", coverCachePath, coverFile)) return false;

  if (!readItemContentsToStream(coverImageHref, coverFile, 1024)) {
    LOG_ERR("EBP", "Failed to read cover image from EPUB: %s", coverImageHref.c_str());
    coverFile.close();
    Storage.remove(coverCachePath.c_str());
    return false;
  }

  coverFile.close();

  if (!Storage.openFileForRead("EBP", coverCachePath, coverFile)) return false;
  const bool empty = coverFile.size() == 0;
  const auto fmt = empty ? ImageFormatDetector::Format::Unknown : detectCoverImageFormat(coverFile);
  coverFile.close();
  if (empty || fmt == ImageFormatDetector::Format::Unknown) {
    LOG_ERR("EBP", "Cover image %s: %s", empty ? "extracted as empty file" : "has unsupported format",
            coverImageHref.c_str());
    Storage.remove(coverCachePath.c_str());
    return false;
  }

  LOG_DBG("EBP", "Cover image cached: %s", coverCachePath.c_str());
  return true;
}

namespace {
// A cover/thumbnail BMP whose write was interrupted (reboot/abort mid-decode) is left truncated:
// the header is intact but the pixel rows are short, so it passes a size>0 / exists check yet
// cannot be drawn (GFX "Failed to read row N"). Reuse a cached BMP only if it actually holds all
// its declared rows; otherwise the caller must regenerate it. Returns false for a 0-byte sentinel
// too (callers handle that separately as a permanent-failure marker).
bool coverBmpComplete(const std::string& path) {
  FsFile f;
  if (!Storage.openFileForRead("EBP", path, f)) return false;
  if (f.size() == 0) {
    f.close();
    return false;
  }
  Bitmap bmp(f);
  // Reject 2 bpp: covers cached by an earlier firmware are 2-bit, which still
  // parses fine but has already been quantized to four levels. Treating those as
  // valid would pin every existing book to the old format forever, so reject them
  // here and let the caller regenerate once.
  // BMP sidecars may legitimately be 1/4/8/24/32 bpp; all are drawable.
  const bool ok = bmp.parseHeaders() == BmpReaderError::Ok && bmp.isComplete() && bmp.getBpp() != 2;
  f.close();
  return ok;
}
}  // namespace

bool Epub::generateCoverBmp(bool cropped) const {
  // Reuse only a COMPLETE cached BMP; a truncated one (interrupted write) must be regenerated.
  if (coverBmpComplete(getCoverBmpPath(cropped))) return true;
  Storage.remove(getCoverBmpPath(cropped).c_str());  // drop any partial before regenerating

  if (!ensureCoverImageCached()) return false;

  const auto coverCachePath = getCoverImageCachePath();
  FsFile coverImage;
  if (!Storage.openFileForRead("EBP", coverCachePath, coverImage)) return false;

  const auto detectedFormat = detectCoverImageFormat(coverImage);
  if (detectedFormat == ImageFormatDetector::Format::Jpeg) {
    LOG_DBG("EBP", "Generating BMP from JPEG cover image (%s mode)", cropped ? "cropped" : "fit");
  } else if (detectedFormat == ImageFormatDetector::Format::Png) {
    LOG_DBG("EBP", "Generating BMP from PNG cover image (%s mode)", cropped ? "cropped" : "fit");
  } else if (detectedFormat == ImageFormatDetector::Format::Bmp) {
    LOG_DBG("EBP", "Using BMP cover image (%s mode)", cropped ? "cropped" : "fit");
  } else {
    LOG_ERR("EBP", "Cover image has unsupported format");
    coverImage.close();
    return false;
  }

  FsFile coverBmp;
  if (!Storage.openFileForWrite("EBP", getCoverBmpPath(cropped), coverBmp)) {
    coverImage.close();
    return false;
  }

  // 8-bit: this cover is drawn only by the sleep screen, which dithers at draw time
  // and can apply the adaptive tone filter. Quantizing to 4 levels here would throw
  // away the tonal range that filter needs. Thumbnails stay 1-bit -- they are drawn
  // on the home screen's BW-plane path and are a different artifact entirely.
  bool success = false;
  if (detectedFormat == ImageFormatDetector::Format::Jpeg) {
    success = JpegToBmpConverter::jpegFileToBmpStream(coverImage, coverBmp, cropped, /*grayscale8Bit=*/true);
  } else if (detectedFormat == ImageFormatDetector::Format::Png) {
    success = PngToBmpConverter::pngFileToBmpStream(coverImage, coverBmp, cropped, /*grayscale8Bit=*/true);
  } else {
    uint8_t buffer[1024];
    success = coverImage.seek(0);
    while (success && coverImage.available()) {
      const int count = coverImage.read(buffer, sizeof(buffer));
      if (count <= 0 || coverBmp.write(buffer, count) != static_cast<size_t>(count)) success = false;
    }
  }

  coverImage.close();
  coverBmp.close();

  if (!success) {
    LOG_ERR("EBP", "Failed to generate BMP from cover image");
    Storage.remove(getCoverBmpPath(cropped).c_str());
  }

  LOG_DBG("EBP", "Generated BMP from cover image, success: %s", success ? "yes" : "no");
  return success;
}

std::string Epub::getThumbBmpPath() const {
  CoverCacheVersion::ensureCurrent(cachePath);
  return cachePath + "/thumb_[HEIGHT].bmp";
}
std::string Epub::getThumbBmpPath(int height) const {
  CoverCacheVersion::ensureCurrent(cachePath);
  return cachePath + "/thumb_" + std::to_string(height) + ".bmp";
}
std::string Epub::getThumbBmpPath(int width, int height) const {
  CoverCacheVersion::ensureCurrent(cachePath);
  return cachePath + "/thumb_" + std::to_string(width) + "x" + std::to_string(height) + ".bmp";
}

void Epub::writeThumbSentinel(const std::string& thumbPath) {
  FsFile thumbBmp;
  Storage.openFileForWrite("EBP", thumbPath, thumbBmp);
  thumbBmp.close();
}

ThumbResult Epub::generateThumbBmp(int height, bool allowExtract) const {
  {
    FsFile existing;
    if (Storage.openFileForRead("EBP", getThumbBmpPath(height), existing)) {
      const uint32_t sz = existing.size();
      existing.close();
      if (sz == 0) {  // 0-byte sentinel — a prior pass proved this cover structurally absent.
        LOG_DBG("EBP", "Sentinel found for h=%d thumb, skipping retry", height);
        return ThumbResult::StructurallyAbsent;
      }
      // size>0 is not "done": a thumb truncated by an interrupted write must be regenerated, not
      // returned as valid (the caller's completeness check would otherwise reject it forever and
      // loop). Reuse only a complete BMP; else fall through (openFileForWrite below truncates it).
      if (coverBmpComplete(getThumbBmpPath(height))) return ThumbResult::Ok;
      LOG_DBG("EBP", "Existing h=%d thumb is truncated — regenerating", height);
    }
  }

  // No cover item at all is structural — record a sentinel now regardless of allowExtract,
  // since no amount of extraction or retry can conjure a cover that the OPF doesn't declare.
  if (getCoverItemHref().empty() && !coverImageCachedValidOnly()) {
    LOG_DBG("EBP", "No cover item for h=%d — writing structural sentinel", height);
    writeThumbSentinel(getThumbBmpPath(height));
    return ThumbResult::StructurallyAbsent;
  }

  if (!coverImageCachedAndValid(allowExtract)) {
    // cover.img not yet extracted (or extraction failed transiently). No sentinel — let the
    // sliced extractor produce it, or retry next pass/boot. The caller counts these.
    LOG_DBG("EBP", "cover.img not cached/valid for h=%d — transient, deferring", height);
    return ThumbResult::TransientFail;
  }

  FsFile coverImage;
  if (!Storage.openFileForRead("EBP", getCoverImageCachePath(), coverImage)) return ThumbResult::TransientFail;

  const auto detectedFormat = detectCoverImageFormat(coverImage);
  if (detectedFormat == ImageFormatDetector::Format::Unknown) {
    // Cover extracted but its format is unsupported — structural, re-extraction yields the same
    // bytes. Sentinel so we stop trying.
    LOG_ERR("EBP", "Cached cover image is not a supported format — writing structural sentinel");
    coverImage.close();
    writeThumbSentinel(getThumbBmpPath(height));
    return ThumbResult::StructurallyAbsent;
  }

  FsFile thumbBmp;
  if (!Storage.openFileForWrite("EBP", getThumbBmpPath(height), thumbBmp)) {
    coverImage.close();
    return ThumbResult::TransientFail;
  }

  const int thumbW = static_cast<int>(height * 0.6f);
  bool success = false;
  if (detectedFormat == ImageFormatDetector::Format::Jpeg) {
    LOG_DBG("EBP", "Generating thumb BMP from JPEG cover image");
    success = JpegToBmpConverter::jpegFileTo1BitBmpStreamWithSize(coverImage, thumbBmp, thumbW, height);
  } else if (detectedFormat == ImageFormatDetector::Format::Png) {
    LOG_DBG("EBP", "Generating thumb BMP from PNG cover image");
    success = PngToBmpConverter::pngFileTo1BitBmpStreamWithSize(coverImage, thumbBmp, thumbW, height);
  } else if (detectedFormat == ImageFormatDetector::Format::Bmp) {
    LOG_DBG("EBP", "Generating thumb BMP from BMP cover image");
    success = BmpToBmpConverter::bmpFileTo1BitBmpStreamWithSize(coverImage, thumbBmp, thumbW, height);
  }

  coverImage.close();
  thumbBmp.close();

  if (!success) {
    // Whether aborted for input or a plain decode failure, this is transient: drop the partial
    // thumb (never leave it as a false sentinel) and let the caller retry / count it.
    LOG_DBG("EBP", "Thumb decode for h=%d did not complete — removing partial, transient", height);
    Storage.remove(getThumbBmpPath(height).c_str());
    return ThumbResult::TransientFail;
  }
  LOG_DBG("EBP", "Generated thumb BMP from cover image (h=%d)", height);
  return ThumbResult::Ok;
}

ThumbResult Epub::generateThumbBmp(int width, int height, bool allowExtract, bool crop) const {
  {
    FsFile existing;
    if (Storage.openFileForRead("EBP", getThumbBmpPath(width, height), existing)) {
      const uint32_t sz = existing.size();
      existing.close();
      if (sz == 0) {  // 0-byte sentinel — a prior pass proved this cover structurally absent.
        LOG_DBG("EBP", "Sentinel found for %dx%d thumb, skipping retry", width, height);
        return ThumbResult::StructurallyAbsent;
      }
      // size>0 is not "done": a thumb truncated by an interrupted write must be regenerated, not
      // returned as valid (the caller's completeness check would otherwise reject it forever and
      // loop). Reuse only a complete BMP; else fall through (openFileForWrite below truncates it).
      if (coverBmpComplete(getThumbBmpPath(width, height))) return ThumbResult::Ok;
      LOG_DBG("EBP", "Existing %dx%d thumb is truncated — regenerating", width, height);
    }
  }

  // No cover item at all is structural — record a sentinel now regardless of allowExtract,
  // since no amount of extraction or retry can conjure a cover that the OPF doesn't declare.
  if (getCoverItemHref().empty() && !coverImageCachedValidOnly()) {
    LOG_DBG("EBP", "No cover item for %dx%d — writing structural sentinel", width, height);
    writeThumbSentinel(getThumbBmpPath(width, height));
    return ThumbResult::StructurallyAbsent;
  }

  if (!coverImageCachedAndValid(allowExtract)) {
    // cover.img not yet extracted (or extraction failed transiently). No sentinel — let the
    // sliced extractor produce it, or retry next pass/boot. The caller counts these.
    LOG_DBG("EBP", "cover.img not cached/valid for %dx%d — transient, deferring", width, height);
    return ThumbResult::TransientFail;
  }

  FsFile coverImage;
  if (!Storage.openFileForRead("EBP", getCoverImageCachePath(), coverImage)) return ThumbResult::TransientFail;

  const auto detectedFormat = detectCoverImageFormat(coverImage);
  if (detectedFormat == ImageFormatDetector::Format::Unknown) {
    // Cover extracted but its format is unsupported — structural, re-extraction yields the same
    // bytes. Sentinel so we stop trying.
    LOG_ERR("EBP", "Cached cover image is not a supported format — writing structural sentinel");
    coverImage.close();
    writeThumbSentinel(getThumbBmpPath(width, height));
    return ThumbResult::StructurallyAbsent;
  }

  FsFile thumbBmp;
  if (!Storage.openFileForWrite("EBP", getThumbBmpPath(width, height), thumbBmp)) {
    coverImage.close();
    return ThumbResult::TransientFail;
  }

  bool success = false;
  if (detectedFormat == ImageFormatDetector::Format::Jpeg) {
    LOG_DBG("EBP", "Generating %dx%d thumb BMP from JPEG cover image", width, height);
    success = JpegToBmpConverter::jpegFileTo1BitBmpStreamWithSize(coverImage, thumbBmp, width, height, crop);
  } else if (detectedFormat == ImageFormatDetector::Format::Png) {
    LOG_DBG("EBP", "Generating %dx%d thumb BMP from PNG cover image", width, height);
    success = PngToBmpConverter::pngFileTo1BitBmpStreamWithSize(coverImage, thumbBmp, width, height, crop);
  } else if (detectedFormat == ImageFormatDetector::Format::Bmp) {
    LOG_DBG("EBP", "Generating %dx%d thumb BMP from BMP cover image", width, height);
    success = BmpToBmpConverter::bmpFileTo1BitBmpStreamWithSize(coverImage, thumbBmp, width, height, crop);
  }

  coverImage.close();
  thumbBmp.close();

  if (!success) {
    // Whether aborted for input or a plain decode failure, this is transient: drop the partial
    // thumb (never leave it as a false sentinel) and let the caller retry / count it.
    LOG_DBG("EBP", "Thumb decode for %dx%d did not complete — removing partial, transient", width, height);
    Storage.remove(getThumbBmpPath(width, height).c_str());
    return ThumbResult::TransientFail;
  }
  LOG_DBG("EBP", "Generated %dx%d thumb BMP from cover image", width, height);
  return ThumbResult::Ok;
}

uint8_t* Epub::readItemContentsToBytes(const std::string& itemHref, size_t* size, const bool trailingNullByte) const {
  if (itemHref.empty()) {
    LOG_DBG("EBP", "Failed to read item, empty href");
    return nullptr;
  }

  const std::string path = itemPath(itemHref);

  if (isFb2Origin && !Storage.exists(path.c_str())) {
    Fb2::decodeImageOnDemand(path, nullptr);
  }
  if (unpackedPackage) {
    FsFile file;
    if (!Storage.openFileForRead("EBP", path, file) || file.isDirectory()) return nullptr;
    const size_t bytes = file.size();
    auto* content = static_cast<uint8_t*>(malloc(bytes + (trailingNullByte ? 1u : 0u)));
    if (!content) {
      file.close();
      return nullptr;
    }
    const int got = file.read(content, bytes);
    file.close();
    if (got != static_cast<int>(bytes)) {
      free(content);
      return nullptr;
    }
    if (trailingNullByte) content[bytes] = '\0';
    if (size) *size = bytes;
    return content;
  }

  ZipFile zip(filepath);
  primeZip(zip);
  const auto content = zip.readFileToMemory(path.c_str(), size, trailingNullByte);
  adoptZipDetails(zip);
  if (!content) {
    LOG_DBG("EBP", "Failed to read item %s", path.c_str());
    return nullptr;
  }

  return content;
}

bool Epub::readItemContentsToStream(const std::string& itemHref, Print& out, const size_t chunkSize,
                                    const bool abortable) const {
  if (itemHref.empty()) {
    LOG_DBG("EBP", "Failed to read item, empty href");
    return false;
  }

  const std::string path = itemPath(itemHref);
  if (isFb2Origin) {
    int chapterIndex = -1;
    const size_t prefixPos = itemHref.rfind("chapter_");
    if (prefixPos != std::string::npos) chapterIndex = std::atoi(itemHref.c_str() + prefixPos + 8);
    if (chapterIndex >= 0) return Fb2::renderChapterOnDemand(cachePath, chapterIndex, out, nullptr);
    if (!Storage.exists(path.c_str())) Fb2::decodeImageOnDemand(path, nullptr);
  }
  if (unpackedPackage) {
    FsFile file;
    if (!Storage.openFileForRead("EBP", path, file) || file.isDirectory()) return false;
    const size_t bufferSize = std::max<size_t>(chunkSize, 1);
    auto buffer = std::unique_ptr<uint8_t[]>(new (std::nothrow) uint8_t[bufferSize]);
    if (!buffer) {
      file.close();
      return false;
    }
    bool ok = true;
    while (file.available() > 0) {
      if (abortable && CooperativeAbort::shouldAbortLongTask()) {
        CooperativeAbort::markAborted();
        ok = false;
        break;
      }
      const int got = file.read(buffer.get(), bufferSize);
      if (got <= 0 || out.write(buffer.get(), static_cast<size_t>(got)) != static_cast<size_t>(got)) {
        ok = false;
        break;
      }
    }
    file.close();
    return ok;
  }
  ZipFile zip(filepath);
  primeZip(zip);
  AbortablePrint abortableOut(out);
  Print& sink = abortable ? static_cast<Print&>(abortableOut) : out;
  const bool ok = zip.readFileToStream(path.c_str(), sink, chunkSize);
  adoptZipDetails(zip);
  return ok;
}

size_t Epub::readItemHeaderBytes(const std::string& itemHref, uint8_t* outBuf, const size_t maxBytes) const {
  if (itemHref.empty() || !outBuf || maxBytes == 0) return 0;
  const std::string path = itemPath(itemHref);
  if (isFb2Origin && !Storage.exists(path.c_str())) Fb2::decodeImageOnDemand(path, nullptr);
  if (unpackedPackage) {
    FsFile file;
    if (!Storage.openFileForRead("EBP", path, file) || file.isDirectory()) return 0;
    const int got = file.read(outBuf, maxBytes);
    file.close();
    return got > 0 ? static_cast<size_t>(got) : 0;
  }
  ZipFile zip(filepath);
  primeZip(zip);
  const size_t got = zip.readBytesFromEntry(path.c_str(), outBuf, maxBytes);
  adoptZipDetails(zip);
  return got;
}

bool Epub::readItemContentsToStreamWithArena(const std::string& itemHref, Print& out, BuildArena* arena) const {
  if (unpackedPackage) return readItemContentsToStream(itemHref, out, 4096, true);
  const std::string path = FsHelpers::normalisePath(itemHref);
  ZipFile zip(filepath);
  primeZip(zip);

  // EntryReader is the only deflate path in ZipFile that can take an arena; readFileToStream
  // always mallocs. Same 1 KB chunk size as that path, so the SD write pattern is unchanged.
  ZipFile::EntryReader reader(zip, 1024, arena);
  const bool opened = reader.open(path.c_str());
  adoptZipDetails(zip);
  if (!opened) return false;

  // Let SDMMC transfer multi-sector blocks. Keep the small stack buffer as a
  // low-memory fallback; the inflater already owns the arena until close().
  constexpr size_t blockBytes = 4096;
  std::unique_ptr<uint8_t[]> block(new (std::nothrow) uint8_t[blockBytes]);
  uint8_t fallback[512];
  uint8_t* const buffer = block ? block.get() : fallback;
  const size_t capacity = block ? blockBytes : sizeof(fallback);
  bool done = false;
  while (!done) {
    if (CooperativeAbort::shouldAbortLongTask()) {
      CooperativeAbort::markAborted();
      return false;
    }
    size_t produced = 0;
    if (!reader.step(buffer, capacity, &produced, &done)) {
      LOG_ERR("EBP", "Arena extract failed mid-stream: %s", path.c_str());
      return false;
    }
    if (produced > 0 && out.write(buffer, produced) != produced) {
      LOG_ERR("EBP", "Failed to write all extracted bytes: %s", path.c_str());
      return false;
    }
  }
  return true;
}

bool Epub::extractItemToFileOnce(const std::string& itemHref, const std::string& destPath, BuildArena* arena) const {
  FsFile destFile;
  if (!Storage.openFileForWrite("EBP", destPath, destFile)) {
    LOG_ERR("EBP", "Failed to open dest for extract: %s", destPath.c_str());
    return false;
  }
  const bool ok = arena ? readItemContentsToStreamWithArena(itemHref, destFile, arena)
                        : readItemContentsToStream(itemHref, destFile, 4096, /*abortable=*/true);
  destFile.flush();
  destFile.close();
  if (!ok) Storage.remove(destPath.c_str());
  return ok;
}

bool Epub::extractItemToFile(const std::string& itemHref, const std::string& destPath, BuildArena* arena) const {
  if (itemHref.empty() || destPath.empty()) return false;
  if (arena) {
    if (extractItemToFileOnce(itemHref, destPath, arena)) return true;
    if (CooperativeAbort::wasAborted()) return false;
    // EntryReader does NOT fall back to the heap once it has been given an arena — a short
    // arena just makes open() fail. Retry on the heap so passing one can only ever add a way
    // to succeed. extractItemToFileOnce() removed the partial file, so this starts clean.
    LOG_DBG("EBP", "Arena extract failed for %s, retrying on the heap", itemHref.c_str());
  }
  return extractItemToFileOnce(itemHref, destPath, nullptr);
}

bool Epub::getItemSize(const std::string& itemHref, size_t* size) const {
  const std::string path = itemPath(itemHref);
  if (unpackedPackage) {
    FsFile file;
    if (!Storage.openFileForRead("EBP", path, file) || file.isDirectory()) return false;
    *size = file.size();
    file.close();
    return true;
  }
  ZipFile zip(filepath);
  primeZip(zip);
  const bool ok = zip.getInflatedFileSize(path.c_str(), size);
  adoptZipDetails(zip);
  return ok;
}

void Epub::ensureSpineStats() const {
  if (spineStatsResolved_) return;
  spineStatsResolved_ = true;  // one attempt per book instance; on failure fall back to scans
  if (unpackedPackage) return;

  const int spineCount = getSpineItemsCount();
  if (spineCount <= 0) return;

  // Heap gate: the deque needs ~sizeof(FileStatSlim) per spine plus a transient targets deque
  // of the same order during the walk. Require comfortable headroom so a genuinely low heap
  // falls back to per-spine scans (correct, slower) instead of aborting under -fno-exceptions.
  const size_t perSpine = sizeof(ZipFile::FileStatSlim) + sizeof(ZipFile::SizeTarget);
  const size_t needed = static_cast<size_t>(spineCount) * perSpine + 32u * 1024u;
  if (esp_get_free_heap_size() < needed) {
    LOG_INF("EBP", "spine-stat cache skipped (need %lu, free %lu) — falling back to per-spine scans",
            static_cast<unsigned long>(needed), static_cast<unsigned long>(esp_get_free_heap_size()));
    return;
  }

  ZipFile zip(filepath);
  primeZip(zip);

  // Build sorted (hash,len)->spineIndex targets, one central-directory walk resolves all stats.
  std::deque<ZipFile::SizeTarget> targets;
  targets.resize(spineCount);
  std::string pathScratch;
  // Records are contiguous in book.bin. A random getSpineItem(i) here would
  // perform two SD seeks per chapter on every reopen, before the first page.
  if (!bookMetadataCache->visitSpineEntries([&](int i, const BookMetadataCache::SpineEntry& entry) {
        // Hrefs are already URI-decoded; normalize like the ZIP directory keys.
        FsHelpers::normalisePath(entry.href, pathScratch);
        targets[i] = {HashUtils::fnvHash64(pathScratch.c_str(), pathScratch.size()),
                      static_cast<uint16_t>(pathScratch.size()), static_cast<uint16_t>(i)};
        return true;
      })) {
    LOG_INF("EBP", "Could not stream spine targets — falling back to per-spine scans");
    return;
  }
  std::sort(targets.begin(), targets.end(), [](const ZipFile::SizeTarget& a, const ZipFile::SizeTarget& b) {
    return a.hash < b.hash || (a.hash == b.hash && a.len < b.len);
  });

  spineStats_.assign(spineCount, ZipFile::FileStatSlim{});
  const int matched = zip.fillFileStats(targets, spineStats_);
  adoptZipDetails(zip);
  targets.clear();
  targets.shrink_to_fit();

  if (matched != spineCount) {
    // Some spines didn't match the batch walk (hash mismatch / odd names). Keep the cache — the
    // matched entries still short-circuit; unmatched ones (localHeaderOffset==0) fall back per-call.
    LOG_INF("EBP", "spine-stat cache matched %d/%d — unmatched spines fall back to per-spine scans", matched,
            spineCount);
  }
  spineStatsUsable_ = matched > 0;
}

bool Epub::getSpineItemStat(const int spineIndex, ZipFile::FileStatSlim* out) const {
  if (!out || spineIndex < 0) return false;
  if (unpackedPackage) return false;
  ensureSpineStats();

  if (spineStatsUsable_ && spineIndex < static_cast<int>(spineStats_.size())) {
    const ZipFile::FileStatSlim& s = spineStats_[spineIndex];
    // A matched entry has a non-zero local-header offset. Offset 0 is the archive's FIRST local
    // header — in an EPUB that is always the uncompressed `mimetype` entry (spec-mandated first,
    // STORED), never a spine XHTML, so 0 unambiguously means "unmatched in the batch walk" here.
    // A false 0 would only cost this one spine a fallback scan (still correct), not a wrong result.
    if (s.localHeaderOffset != 0) {
      *out = s;
      return true;
    }
  }

  // Fallback: single linear scan for this spine (cache disabled or this spine unmatched).
  ZipFile zip(filepath);
  primeZip(zip);
  const std::string entryPath = FsHelpers::normalisePath(getSpineItem(spineIndex).href);
  const bool ok = zip.loadFileStatSlim(entryPath.c_str(), out);
  adoptZipDetails(zip);
  return ok;
}

bool Epub::getSpineItemInflatedSize(const int spineIndex, size_t* size) const {
  if (bookMetadataCache && bookMetadataCache->isLoaded() && spineIndex >= 0 &&
      spineIndex < bookMetadataCache->getSpineCount()) {
    const size_t cumSize = getSpineItem(spineIndex).cumulativeSize;
    if (cumSize > 0) {
      const size_t prevCumSize = (spineIndex > 0) ? getSpineItem(spineIndex - 1).cumulativeSize : 0;
      *size = cumSize - prevCumSize;
      return true;
    }
  }
  return getItemSize(getSpineItem(spineIndex).href, size);
}

int Epub::getSpineItemsCount() const {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    return 0;
  }
  return bookMetadataCache->getSpineCount();
}

size_t Epub::getCumulativeSpineItemSize(const int spineIndex) const { return getSpineItem(spineIndex).cumulativeSize; }

BookMetadataCache::SpineEntry Epub::getSpineItem(const int spineIndex) const {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    LOG_ERR("EBP", "getSpineItem called but cache not loaded");
    return {};
  }

  if (spineIndex < 0 || spineIndex >= bookMetadataCache->getSpineCount()) {
    LOG_ERR("EBP", "getSpineItem index:%d is out of range", spineIndex);
    return bookMetadataCache->getSpineEntry(0);
  }

  return bookMetadataCache->getSpineEntry(spineIndex);
}

BookMetadataCache::TocEntry Epub::getTocItem(const int tocIndex) const {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    LOG_DBG("EBP", "getTocItem called but cache not loaded");
    return {};
  }

  if (syntheticTocFallbackEnabled && !hasReliableToc()) {
    const int spineCount = bookMetadataCache->getSpineCount();
    if (tocIndex < 0 || tocIndex >= spineCount) {
      LOG_DBG("EBP", "getTocItem synthetic index:%d is out of range", tocIndex);
      return {};
    }

    const auto spine = bookMetadataCache->getSpineEntry(tocIndex);
    return BookMetadataCache::TocEntry(tr(STR_SECTION_PREFIX) + std::to_string(tocIndex + 1), spine.href, "", 1,
                                       static_cast<int16_t>(tocIndex));
  }

  if (tocIndex < 0 || tocIndex >= bookMetadataCache->getTocCount()) {
    LOG_DBG("EBP", "getTocItem index:%d is out of range", tocIndex);
    return {};
  }

  return bookMetadataCache->getTocEntry(tocIndex);
}

std::deque<uint8_t> Epub::readTocLevels() const {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) return {};
  if (syntheticTocFallbackEnabled && !hasReliableToc()) {
    return std::deque<uint8_t>(bookMetadataCache->getSpineCount(), 1);
  }
  return bookMetadataCache->readTocLevels();
}

int Epub::getTocItemsCount() const {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    return 0;
  }

  if (syntheticTocFallbackEnabled && !hasReliableToc()) {
    return bookMetadataCache->getSpineCount();
  }

  return bookMetadataCache->getTocCount();
}

// work out the section index for a toc index
int Epub::getSpineIndexForTocIndex(const int tocIndex) const {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    LOG_ERR("EBP", "getSpineIndexForTocIndex called but cache not loaded");
    return 0;
  }

  if (syntheticTocFallbackEnabled && !hasReliableToc()) {
    if (tocIndex < 0 || tocIndex >= bookMetadataCache->getSpineCount()) {
      LOG_ERR("EBP", "getSpineIndexForTocIndex synthetic tocIndex %d out of range", tocIndex);
      return 0;
    }
    return tocIndex;
  }

  if (tocIndex < 0 || tocIndex >= bookMetadataCache->getTocCount()) {
    LOG_ERR("EBP", "getSpineIndexForTocIndex: tocIndex %d out of range", tocIndex);
    return 0;
  }

  const int spineIndex = bookMetadataCache->getTocEntry(tocIndex).spineIndex;
  if (spineIndex < 0) {
    LOG_DBG("EBP", "Section not found for TOC index %d", tocIndex);
    return 0;
  }

  return spineIndex;
}

bool Epub::hasReliableToc() const {
  if (tocReliability != TocReliability::Unknown) {
    return tocReliability == TocReliability::Reliable;
  }

  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    tocReliability = TocReliability::Unreliable;
    return false;
  }

  // New caches record whether TOC links resolve, independently of how many
  // spine files a chapter spans. Recheck old negative decisions with a sequential
  // scan once per book opening, preserving existing caches and reading progress.
  const bool reliable = bookMetadataCache->isTocReliable() || bookMetadataCache->hasNavigableToc();
  tocReliability = reliable ? TocReliability::Reliable : TocReliability::Unreliable;
  return reliable;
}

int Epub::getTocIndexForSpineIndex(const int spineIndex) const {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    LOG_ERR("EBP", "getTocIndexForSpineIndex called but cache not loaded");
    return -1;
  }

  if (spineIndex < 0 || spineIndex >= bookMetadataCache->getSpineCount()) {
    LOG_ERR("EBP", "getTocIndexForSpineIndex: spineIndex %d out of range", spineIndex);
    return -1;
  }

  if (syntheticTocFallbackEnabled && !hasReliableToc()) {
    return spineIndex;
  }

  const int first = bookMetadataCache->getSpineEntry(spineIndex).tocIndex;
  if (first < 0 || isFb2Origin) return first;
  const auto owner = bookMetadataCache->getTocEntry(first);
  if (owner.spineIndex == spineIndex) return first;
  // The persisted spine table carries the FIRST chapter of the preceding
  // file. A continuation belongs to that file's LAST linked chapter instead.
  int last = first;
  for (int i = first + 1; i < bookMetadataCache->getTocCount(); ++i) {
    const auto entry = bookMetadataCache->getTocEntry(i);
    if (entry.spineIndex < 0 || entry.href.empty()) continue;
    if (entry.spineIndex != owner.spineIndex) break;
    last = i;
  }
  return last;
}

std::optional<Epub::TocChapter> Epub::getLogicalTocChapter(const int tocIndex) const {
  const int count = getTocItemsCount();
  if (tocIndex < 0 || tocIndex >= count) return std::nullopt;
  const auto start = getTocItem(tocIndex);
  const int spineCount = getSpineItemsCount();
  if (start.href.empty() || start.spineIndex < 0 || start.spineIndex >= spineCount) return std::nullopt;
  TocChapter chapter{tocIndex, start.spineIndex, start.anchor, spineCount, {}};
  for (int i = tocIndex + 1; i < count; ++i) {
    const auto next = getTocItem(i);
    if (next.href.empty() || next.spineIndex < start.spineIndex || next.spineIndex >= spineCount) continue;
    if (next.spineIndex == start.spineIndex && next.anchor == start.anchor) continue;
    chapter.endSpine = next.spineIndex;
    chapter.endAnchor = next.anchor;
    break;
  }
  return chapter;
}

bool Epub::getLogicalChapterBounds(const int spineIndex, int& startIndex, int& endIndex) const {
  startIndex = spineIndex;
  endIndex = spineIndex;
  if (spineIndex < 0 || spineIndex >= getSpineItemsCount()) return false;
  if (isFb2Origin) return Fb2::getLogicalChapterBounds(cachePath, spineIndex, startIndex, endIndex);
  return true;
}

size_t Epub::getBookSize() const {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded() || bookMetadataCache->getSpineCount() == 0) {
    return 0;
  }
  return getCumulativeSpineItemSize(getSpineItemsCount() - 1);
}

int Epub::getSpineIndexForTextReference() const {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) {
    LOG_ERR("EBP", "getSpineIndexForTextReference called but cache not loaded");
    return 0;
  }
  LOG_DBG("EBP", "Core Metadata: cover(%d)=%s, textReference(%d)=%s",
          bookMetadataCache->coreMetadata.coverItemHref.size(), bookMetadataCache->coreMetadata.coverItemHref.c_str(),
          bookMetadataCache->coreMetadata.textReferenceHref.size(),
          bookMetadataCache->coreMetadata.textReferenceHref.c_str());

  if (bookMetadataCache->coreMetadata.textReferenceHref.empty()) {
    // there was no textReference in epub, so we return 0 (the first chapter)
    return 0;
  }

  // loop through spine items to get the correct index matching the text href
  const int spineCount = getSpineItemsCount();
  for (int i = 0; i < spineCount; i++) {
    if (getSpineItem(i).href == bookMetadataCache->coreMetadata.textReferenceHref) {
      LOG_DBG("EBP", "Text reference %s found at index %d", bookMetadataCache->coreMetadata.textReferenceHref.c_str(),
              i);
      return i;
    }
  }
  // This should not happen, as we checked for empty textReferenceHref earlier
  LOG_DBG("EBP", "Section not found for text reference");
  return 0;
}

// Calculate progress in book (returns 0.0-1.0)
float Epub::calculateProgress(const int currentSpineIndex, const float currentSpineRead) const {
  const size_t bookSize = getBookSize();
  if (bookSize == 0) {
    return 0.0f;
  }
  const size_t prevChapterSize = (currentSpineIndex >= 1) ? getCumulativeSpineItemSize(currentSpineIndex - 1) : 0;
  const size_t curChapterSize = getCumulativeSpineItemSize(currentSpineIndex) - prevChapterSize;
  const float sectionProgSize = currentSpineRead * static_cast<float>(curChapterSize);
  const float totalProgress = static_cast<float>(prevChapterSize) + sectionProgSize;
  return totalProgress / static_cast<float>(bookSize);
}

void Epub::streamPrintedPageEntries(
    const std::string& path,
    const std::function<bool(const std::string&, const std::string&, const std::string&)>& visit) {
  if (!Storage.exists(path.c_str())) {
    return;
  }
  FsFile f;
  if (!Storage.openFileForRead("EBP", path, f)) {
    return;
  }
  uint16_t count = 0;
  serialization::readPod(f, count);
  // Reused across iterations — labels/hrefs are short, so this never grows into the ~200 KB block
  // the full list would reserve. count is never used to pre-size anything: a corrupt/oversized
  // count simply runs the loop until readString hits EOF or a malformed field and we stop.
  std::string href, anchor, label;
  for (uint16_t i = 0; i < count; i++) {
    if (!serialization::readString(f, href) || !serialization::readString(f, anchor) ||
        !serialization::readString(f, label)) {
      break;  // malformed / oversized field: stop rather than risk desync
    }
    if (!visit(href, anchor, label)) {
      break;
    }
  }
  f.close();
}

// Mirror of parsePrintedPageLabel (EpubReaderActivity): non-empty, all digits, <= 999999.
static std::optional<int> parseNumericPageLabel(const std::string& label) {
  if (label.empty()) return std::nullopt;
  int value = 0;
  for (char c : label) {
    if (c < '0' || c > '9') return std::nullopt;
    value = value * 10 + (c - '0');
    if (value > 999999) return std::nullopt;
  }
  return value;
}

bool Epub::hasNumericPrintedPages() const {
  bool found = false;
  streamPrintedPageEntries(getCachePath() + "/pagelist.bin",
                           [&](const std::string&, const std::string&, const std::string& label) {
                             if (parseNumericPageLabel(label)) {
                               found = true;
                               return false;  // short-circuit
                             }
                             return true;
                           });
  return found;
}

bool Epub::getPrintedPageLabelRange(int& minLabel, int& maxLabel) const {
  int lo = std::numeric_limits<int>::max();
  int hi = std::numeric_limits<int>::min();
  streamPrintedPageEntries(getCachePath() + "/pagelist.bin",
                           [&](const std::string&, const std::string&, const std::string& label) {
                             if (const auto n = parseNumericPageLabel(label)) {
                               if (*n < lo) lo = *n;
                               if (*n > hi) hi = *n;
                             }
                             return true;
                           });
  if (hi < lo) return false;  // no numeric labels
  minLabel = lo;
  maxLabel = hi;
  return true;
}

std::optional<Epub::PrintedPageEntry> Epub::findPrintedPageByLabel(int target) const {
  std::optional<PrintedPageEntry> match;
  streamPrintedPageEntries(getCachePath() + "/pagelist.bin",
                           [&](const std::string& href, const std::string& anchor, const std::string& label) {
                             if (const auto n = parseNumericPageLabel(label); n && *n == target) {
                               match = PrintedPageEntry{href, anchor, label};
                               return false;  // first match wins (file order)
                             }
                             return true;
                           });
  return match;
}

int Epub::resolveHrefToSpineIndex(const std::string& href, const int sourceSpineIndex) const {
  if (!bookMetadataCache || !bookMetadataCache->isLoaded()) return -1;
  const size_t hashPos = href.find('#');
  const std::string path = FsHelpers::decodeUriEscapes(href.substr(0, hashPos));
  const bool validSource = sourceSpineIndex >= 0 && sourceSpineIndex < getSpineItemsCount();
  if (path.empty()) return validSource ? sourceSpineIndex : -1;
  // External URI schemes must never fall back to a similarly named book file.
  if (path.find(':') != std::string::npos || path.compare(0, 2, "//") == 0) return -1;
  const auto findExact = [this](const std::string& target) {
    if (isFb2Package()) {
      // Generated FB2 paths encode their spine position. Validate the entire path
      // against the indexed entry; a matching basename in a different directory
      // must not send the reader to an unrelated note. No in-memory index needed.
      constexpr char prefix[] = "chapter_";
      constexpr char suffix[] = ".xhtml";
      constexpr size_t prefixLength = sizeof(prefix) - 1;
      constexpr size_t suffixLength = sizeof(suffix) - 1;
      const size_t basename = target.find_last_of('/') + 1;
      const size_t digitsBegin = basename + prefixLength;
      if (target.size() <= digitsBegin + suffixLength || target.compare(basename, prefixLength, prefix) != 0 ||
          target.compare(target.size() - suffixLength, suffixLength, suffix) != 0)
        return -1;
      const size_t end = target.size() - suffixLength;
      if (end > digitsBegin + 1 && target[digitsBegin] == '0') return -1;
      int index = 0;
      for (size_t pos = digitsBegin; pos < end; ++pos) {
        const char c = target[pos];
        if (c < '0' || c > '9') return -1;
        const int digit = c - '0';
        // Bound every step before multiplying, including maliciously long input.
        const int maxIndex = getSpineItemsCount() - 1;
        if (maxIndex < digit || index > (maxIndex - digit) / 10) return -1;
        index = index * 10 + digit;
      }
      const std::string indexedHref = getSpineItem(index).href;
      if (indexedHref == target) return index;
      // Older FB2 XHTML stored OPF-relative "text/chapter_N.xhtml" links.
      // Warm metadata loading does not restore contentBasePath. Resolve this
      // exact generated alias against the indexed entry, without a spine scan
      // or a basename fallback accepting arbitrary directories.
      const size_t textDir = indexedHref.rfind("/text/");
      return target.compare(0, 5, "text/") == 0 && textDir != std::string::npos &&
                     indexedHref.substr(textDir + 1) == target
                 ? index
                 : -1;
    }
    for (int i = 0; i < getSpineItemsCount(); ++i) {
      if (getSpineItem(i).href == target) return i;
    }
    return -1;
  };
  // XHTML links are relative to the document containing them, not the OPF.
  if (validSource && path.front() != '/') {
    const std::string source = getSpineItem(sourceSpineIndex).href;
    const size_t slash = source.find_last_of('/');
    const std::string base = slash == std::string::npos ? "" : source.substr(0, slash + 1);
    const int match = findExact(FsHelpers::normalisePath(base + path));
    if (match >= 0) return match;
  }
  const std::string target = FsHelpers::normalisePath(path.front() == '/' ? path.substr(1) : path);
  if (const int match = findExact(target); match >= 0) return match;
  if (const int match = findExact(FsHelpers::normalisePath(contentBasePath + path)); match >= 0) return match;
  // FB2 packages have canonical generated paths; do not conceal a broken path
  // with the legacy EPUB basename fallback (which also scans the whole spine).
  if (isFb2Package()) return -1;
  // Legacy converters sometimes flatten paths. Only accept an unambiguous basename;
  // never let an early basename match shadow a later exact path.
  const std::string filename = target.substr(target.find_last_of('/') + 1);
  int candidate = -1;
  for (int i = 0; i < getSpineItemsCount(); ++i) {
    const std::string spine = getSpineItem(i).href;
    if (spine.substr(spine.find_last_of('/') + 1) != filename) continue;
    if (candidate >= 0) return -1;
    candidate = i;
  }
  return candidate;
}
