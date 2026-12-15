#include "BookMetadataCache.h"

#include <Logging.h>
#include <Fb2.h>
#include <Serialization.h>
#include <ZipFile.h>
#include <esp_heap_caps.h>
#include <esp_system.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "FsHelpers.h"

namespace {
constexpr uint8_t BOOK_CACHE_VERSION = 12;
constexpr char bookBinFile[] = "/book.bin";
constexpr char tmpSpineBinFile[] = "/spine.bin.tmp";
constexpr char tmpTocBinFile[] = "/toc.bin.tmp";
}  // namespace

/* ============= WRITING / BUILDING FUNCTIONS ================ */

bool BookMetadataCache::beginWrite() {
  buildMode = true;
  spineCount = 0;
  tocCount = 0;
  LOG_DBG("BMC", "Entering write mode");
  return true;
}

bool BookMetadataCache::beginContentOpfPass() {
  LOG_DBG("BMC", "Beginning content opf pass");

  // Open spine file for writing
  if (!Storage.openFileForWrite("BMC", cachePath + tmpSpineBinFile, spineFile)) {
    return false;
  }
  spineWriter_.emplace(spineFile);
  return true;
}

bool BookMetadataCache::endContentOpfPass() {
  if (spineWriter_.has_value()) {
    spineWriter_->flush();
    spineWriter_.reset();
  }
  spineFile.close();
  return true;
}

bool BookMetadataCache::beginTocPass(bool sequentialSpines) {
  LOG_DBG("BMC", "Beginning toc pass");

  if (!Storage.openFileForRead("BMC", cachePath + tmpSpineBinFile, spineFile)) {
    return false;
  }
  if (!Storage.openFileForWrite("BMC", cachePath + tmpTocBinFile, tocFile)) {
    spineFile.close();
    return false;
  }
  tocWriter_.emplace(tocFile);

  // Past MAX_ADDRESSABLE_SPINES the index's int16_t spineIndex would wrap and resolve TOC entries
  // to wrong (or negative) spines. The linear scan has no such limit, so fall back to it rather
  // than build a silently-corrupt index. No known EPUB comes close; this is a correctness guard,
  // not a memory one.
  if (sequentialSpines) {
    // Generated FB2 TOC follows spine order. Keep one buffered cursor instead of a
    // throwing allocation proportional to chapter count (Bible has 3941 spines).
    sequentialSpineReader_.emplace(spineFile);
    sequentialSpineIndex_ = -1;
    sequentialSpineEntry_ = SpineEntry{};
    useSpineHrefIndex = false;
  } else if (spineCount > MAX_ADDRESSABLE_SPINES) {
    LOG_INF("BMC", "Spine count %d exceeds indexable %d; using linear TOC lookup", spineCount, MAX_ADDRESSABLE_SPINES);
    useSpineHrefIndex = false;
  } else if (spineCount >= LARGE_SPINE_THRESHOLD) {
    // The index is ~12 B/spine — 21 KB at 1732 spines (King's Avatar, the largest real book we
    // know of), against ~122 KB free here. Exhausting that would take ~10,000 spines, past the
    // addressable ceiling handled above, so there is no OOM fallback: deque's chunking already
    // removes the contiguous-block failure that was actually observed.
    spineHrefIndex.clear();
    spineHrefIndex.resize(spineCount);
    spineFile.seek(0);
    serialization::BufferedFileReader spineReader(spineFile);
    SpineEntry scratch;
    for (int i = 0; i < spineCount; i++) {
      readSpineEntry(spineReader, scratch);
      SpineHrefIndexEntry idx;
      idx.hrefHash = HashUtils::fnvHash64(scratch.href);
      idx.hrefLen = static_cast<uint16_t>(scratch.href.size());
      idx.spineIndex = static_cast<int16_t>(i);
      spineHrefIndex[i] = idx;
    }
    std::sort(spineHrefIndex.begin(), spineHrefIndex.end(),
              [](const SpineHrefIndexEntry& a, const SpineHrefIndexEntry& b) {
                return a.hrefHash < b.hrefHash || (a.hrefHash == b.hrefHash && a.hrefLen < b.hrefLen);
              });
    spineFile.seek(0);
    useSpineHrefIndex = true;
    LOG_DBG("BMC", "Using fast index for %d spine items", spineCount);
  } else {
    useSpineHrefIndex = false;
  }

  return true;
}

bool BookMetadataCache::resetTocPassOutput() {
  if (!buildMode) {
    LOG_DBG("BMC", "resetTocPassOutput called but not in build mode");
    return false;
  }

  tocWriter_.reset();  // discard buffered records from the abandoned parse
  if (tocFile) {
    tocFile.close();
  }

  if (!Storage.openFileForWrite("BMC", cachePath + tmpTocBinFile, tocFile)) {
    LOG_ERR("BMC", "Could not reopen TOC temp file for reset");
    return false;
  }
  tocWriter_.emplace(tocFile);

  tocCount = 0;
  LOG_DBG("BMC", "Reset TOC temp output for fallback parse");
  return true;
}

bool BookMetadataCache::endTocPass() {
  if (tocWriter_.has_value()) {
    tocWriter_->flush();
    tocWriter_.reset();
  }
  tocFile.close();
  sequentialSpineReader_.reset();
  spineFile.close();

  spineHrefIndex.clear();
  spineHrefIndex.shrink_to_fit();
  useSpineHrefIndex = false;

  return true;
}

bool BookMetadataCache::endWrite() {
  if (!buildMode) {
    LOG_DBG("BMC", "endWrite called but not in build mode");
    return false;
  }

  buildMode = false;
  LOG_DBG("BMC", "Wrote %d spine, %d TOC entries", spineCount, tocCount);
  return true;
}

bool BookMetadataCache::buildBookBin(const std::string& epubPath, const BookMetadata& metadata,
                                     const bool unpackedPackage) {
  LOG_DBG("BMC", "buildBookBin start: free=%lu contig=%lu", static_cast<unsigned long>(esp_get_free_heap_size()),
          static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT)));
  // Open all three files, writing to meta, reading from spine and toc
  if (!Storage.openFileForWrite("BMC", cachePath + bookBinFile, bookFile)) {
    return false;
  }

  if (!Storage.openFileForRead("BMC", cachePath + tmpSpineBinFile, spineFile)) {
    bookFile.close();
    return false;
  }

  if (!Storage.openFileForRead("BMC", cachePath + tmpTocBinFile, tocFile)) {
    bookFile.close();
    spineFile.close();
    return false;
  }

  constexpr uint32_t headerASize = sizeof(BOOK_CACHE_VERSION) + /* LUT Offset */ sizeof(uint32_t) + sizeof(spineCount) +
                                   sizeof(tocCount) + sizeof(uint8_t) /* tocReliable */;
  const uint32_t metadataSize = metadata.title.size() + metadata.author.size() + metadata.language.size() +
                                metadata.coverItemHref.size() + metadata.textReferenceHref.size() +
                                metadata.series.size() + metadata.seriesIndex.size() + metadata.description.size() +
                                sizeof(uint32_t) * 8;
  const uint32_t lutSize = sizeof(uint32_t) * spineCount + sizeof(uint32_t) * tocCount;
  const uint32_t lutOffset = headerASize + metadataSize;

  // Buffered views for the whole compile: the loops below issue tens of thousands of tiny
  // field reads/writes (measured 22.6 s of pure FsFile call overhead for a 1732-spine book);
  // batching them into 4 KB transfers is the entire fix. 3 x 4 KB heap for the duration of
  // the build only — inside the first-open released-framebuffer window. Each wrapper
  // degrades to pass-through if its buffer cannot be allocated.
  serialization::BufferedFileWriter bookWriter(bookFile);
  serialization::BufferedFileReader spineReader(spineFile);
  serialization::BufferedFileReader tocReader(tocFile);

  // Header A. tocReliable is patched at the end once the TOC scan below has computed it.
  const uint32_t tocReliableHeaderPos =
      sizeof(BOOK_CACHE_VERSION) + sizeof(uint32_t) /* lutOffset */ + sizeof(spineCount) + sizeof(tocCount);
  bookWriter.writePod(BOOK_CACHE_VERSION);
  bookWriter.writePod(lutOffset);
  bookWriter.writePod(spineCount);
  bookWriter.writePod(tocCount);
  bookWriter.writePod(static_cast<uint8_t>(0));  // placeholder for tocReliable
  // Metadata
  bookWriter.writeString(metadata.title);
  bookWriter.writeString(metadata.author);
  bookWriter.writeString(metadata.language);
  bookWriter.writeString(metadata.coverItemHref);
  bookWriter.writeString(metadata.textReferenceHref);
  bookWriter.writeString(metadata.series);
  bookWriter.writeString(metadata.seriesIndex);
  bookWriter.writeString(metadata.description);

  // Scratch entries reused across all read loops below. Their internal
  // std::strings keep the capacity of the longest href/title encountered, so
  // each subsequent readSpineEntry / readTocEntry call reuses that allocation
  // instead of churning hundreds of small heap blocks during the build.
  SpineEntry spineScratch;
  TocEntry tocScratch;

  // Loop through spine entries, writing LUT positions
  spineReader.seek(0);
  for (int i = 0; i < spineCount; i++) {
    uint32_t pos = spineReader.position();
    readSpineEntry(spineReader, spineScratch);
    bookWriter.writePod(pos + lutOffset + lutSize);
  }
  // Total bytes of spine records — the offset the TOC records start at in book.bin.
  const uint32_t spineBytesTotal = spineReader.position();

  // Loop through toc entries, writing LUT positions
  tocReader.seek(0);
  for (int i = 0; i < tocCount; i++) {
    uint32_t pos = tocReader.position();
    readTocEntry(tocReader, tocScratch);
    bookWriter.writePod(pos + lutOffset + lutSize + spineBytesTotal);
  }

  // LUTs complete
  // Loop through spines from spine file matching up TOC indexes, calculating cumulative size and writing to book.bin

  // Build spineIndex->tocIndex mapping in one pass (O(n) instead of O(n*m)).
  // Also count distinct spines referenced by the TOC so tocReliable can be persisted in the
  // header below — without this, every first-page load on a large book pays an O(tocCount)
  // seek-heavy scan in Epub::hasReliableToc().
  //
  // Deque, not vector: only ~3.5 KB at 1732 spines, but a vector demands it as ONE contiguous
  // block, and bare operator new abort()s under -fno-exceptions on a fragmented heap — the same
  // failure class the targets/spineSizes deques below were introduced to avoid. This was the one
  // spine-sized table here that never got that treatment.
  std::deque<int16_t> spineToTocIndex(spineCount, -1);
  int distinctSpinesReferenced = 0;
  tocReader.seek(0);
  for (int j = 0; j < tocCount; j++) {
    readTocEntry(tocReader, tocScratch);
    if (tocScratch.spineIndex >= 0 && tocScratch.spineIndex < spineCount) {
      if (spineToTocIndex[tocScratch.spineIndex] == -1) {
        spineToTocIndex[tocScratch.spineIndex] = static_cast<int16_t>(j);
        distinctSpinesReferenced++;
      }
    }
  }

  // Chapters can span many spine files (or use anchors in one file). A sparse
  // publisher TOC is still useful whenever its links resolve into the book.
  tocReliable = distinctSpinesReferenced > 0;

  ZipFile zip(epubPath);
  // Pre-open zip file to speed up size calculations
  if (!unpackedPackage && !zip.open()) {
    LOG_ERR("BMC", "Could not open EPUB zip for size calculations");
    bookFile.close();
    spineFile.close();
    tocFile.close();
    return false;
  }
  // Match bounded groups of spine entries against the buffered ZIP directory.
  // Each group gets one sequential scan even when a full-book table would not fit.
  constexpr size_t maxBatch = 256;
  constexpr size_t bytesPerEntry = sizeof(ZipFile::SizeTarget) + sizeof(uint32_t);
  const size_t freeHeap = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  const size_t contiguousHeap = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  size_t batchSize = !unpackedPackage && spineCount >= LARGE_SPINE_THRESHOLD
                         ? std::min({maxBatch, static_cast<size_t>(spineCount), freeHeap / (4 * bytesPerEntry),
                                     contiguousHeap / (2 * sizeof(ZipFile::SizeTarget))})
                         : 0;
  std::unique_ptr<ZipFile::SizeTarget[]> targets;
  std::unique_ptr<uint32_t[]> spineSizes;
  while (batchSize >= LARGE_SPINE_THRESHOLD) {
    targets.reset(new (std::nothrow) ZipFile::SizeTarget[batchSize]);
    spineSizes.reset(new (std::nothrow) uint32_t[batchSize]);
    if (targets && spineSizes) break;
    targets.reset();
    spineSizes.reset();
    batchSize /= 2;
  }
  if (!targets) batchSize = 0;
  std::deque<uint32_t> fb2ApproxSizes;
  const bool fb2SizesAvailable = unpackedPackage && Fb2::loadApproxChapterSizes(cachePath, fb2ApproxSizes);

  uint32_t cumSize = 0;
  spineReader.seek(0);
  int lastSpineTocIndex = -1;
  std::string pathScratch;
  size_t nextBatch = 0;
  for (size_t i = 0; i < spineCount; i++) {
    if (batchSize && i == nextBatch) {
      const uint32_t offset = spineReader.position();
      const size_t count = std::min(batchSize, spineCount - i);
      for (size_t j = 0; j < count; ++j) {
        readSpineEntry(spineReader, spineScratch);
        FsHelpers::normalisePath(spineScratch.href, pathScratch);
        targets[j] = {HashUtils::fnvHash64(pathScratch.c_str(), pathScratch.size()),
                      static_cast<uint16_t>(pathScratch.size()), static_cast<uint16_t>(j)};
      }
      std::sort(targets.get(), targets.get() + count, [](const auto& a, const auto& b) {
        return a.hash < b.hash || (a.hash == b.hash && a.len < b.len);
      });
      std::fill_n(spineSizes.get(), count, UINT32_MAX);
      zip.fillUncompressedSizes({targets.get(), count}, {spineSizes.get(), count});
      spineReader.seek(offset);
      nextBatch += count;
    }
    readSpineEntry(spineReader, spineScratch);
    spineScratch.tocIndex = spineToTocIndex[i];
    if (spineScratch.tocIndex == -1) spineScratch.tocIndex = lastSpineTocIndex;
    lastSpineTocIndex = spineScratch.tocIndex;

    size_t itemSize = 0;
    if (unpackedPackage) {
      itemSize = fb2SizesAvailable && i < fb2ApproxSizes.size() ? fb2ApproxSizes[i]
                                                              : Fb2::getApproxChapterSize(cachePath, i);
    } else if (batchSize && spineSizes[i % batchSize] != UINT32_MAX) {
      itemSize = spineSizes[i % batchSize];
    } else {
      FsHelpers::normalisePath(spineScratch.href, pathScratch);
      if (!zip.getInflatedFileSize(pathScratch.c_str(), &itemSize)) {
        LOG_ERR("BMC", "Warning: Could not get size for spine item: %s", pathScratch.c_str());
      }
    }

    cumSize += itemSize;
    spineScratch.cumulativeSize = cumSize;

    // Write out spine data to book.bin
    writeSpineEntry(bookWriter, spineScratch);
  }
  // Close opened zip file
  if (!unpackedPackage) zip.close();

  // Loop through toc entries from toc file writing to book.bin
  tocReader.seek(0);
  for (int i = 0; i < tocCount; i++) {
    readTocEntry(tocReader, tocScratch);
    writeTocEntry(bookWriter, tocScratch);
  }

  // Patch tocReliable placeholder in header A. Everything buffered must be on disk before the
  // out-of-band seek writes through the raw file handle.
  bookWriter.flush();
  bookFile.seek(tocReliableHeaderPos);
  serialization::writePod(bookFile, static_cast<uint8_t>(tocReliable ? 1 : 0));

  bookFile.close();
  spineFile.close();
  tocFile.close();

  LOG_DBG("BMC", "Successfully built book.bin");
  LOG_DBG("BMC", "buildBookBin end: free=%lu contig=%lu", static_cast<unsigned long>(esp_get_free_heap_size()),
          static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT)));
  return true;
}

bool BookMetadataCache::cleanupTmpFiles() const {
  const auto spineBinFile = cachePath + tmpSpineBinFile;
  if (Storage.exists(spineBinFile.c_str())) {
    Storage.remove(spineBinFile.c_str());
  }
  const auto tocBinFile = cachePath + tmpTocBinFile;
  if (Storage.exists(tocBinFile.c_str())) {
    Storage.remove(tocBinFile.c_str());
  }
  return true;
}

uint32_t BookMetadataCache::writeSpineEntry(FsFile& file, const SpineEntry& entry) const {
  const uint32_t pos = file.position();
  serialization::writeString(file, entry.href);
  serialization::writePod(file, entry.cumulativeSize);
  serialization::writePod(file, entry.tocIndex);
  return pos;
}

uint32_t BookMetadataCache::writeTocEntry(FsFile& file, const TocEntry& entry) const {
  const uint32_t pos = file.position();
  serialization::writeString(file, entry.title);
  serialization::writeString(file, entry.href);
  serialization::writeString(file, entry.anchor);
  serialization::writePod(file, entry.level);
  serialization::writePod(file, entry.spineIndex);
  return pos;
}

uint32_t BookMetadataCache::writeSpineEntry(serialization::BufferedFileWriter& out, const SpineEntry& entry) const {
  const uint32_t pos = out.position();
  out.writeString(entry.href);
  out.writePod(entry.cumulativeSize);
  out.writePod(entry.tocIndex);
  return pos;
}

uint32_t BookMetadataCache::writeTocEntry(serialization::BufferedFileWriter& out, const TocEntry& entry) const {
  const uint32_t pos = out.position();
  out.writeString(entry.title);
  out.writeString(entry.href);
  out.writeString(entry.anchor);
  out.writePod(entry.level);
  out.writePod(entry.spineIndex);
  return pos;
}

void BookMetadataCache::readSpineEntry(serialization::BufferedFileReader& in, SpineEntry& out) const {
  in.readString(out.href);
  in.readPod(out.cumulativeSize);
  in.readPod(out.tocIndex);
}

void BookMetadataCache::readTocEntry(serialization::BufferedFileReader& in, TocEntry& out) const {
  in.readString(out.title);
  in.readString(out.href);
  in.readString(out.anchor);
  in.readPod(out.level);
  in.readPod(out.spineIndex);
}

// Note: for the LUT to be accurate, this **MUST** be called for all spine items before `addTocEntry` is ever called
// this is because in this function we're marking positions of the items
void BookMetadataCache::createSpineEntry(const std::string& href) {
  if (!buildMode || !spineFile || !spineWriter_.has_value()) {
    LOG_DBG("BMC", "createSpineEntry called but not in build mode");
    return;
  }

  const SpineEntry entry(href, 0, -1);
  writeSpineEntry(*spineWriter_, entry);
  spineCount++;
}

void BookMetadataCache::createTocEntry(const std::string& title, const std::string& href, const std::string& anchor,
                                       const uint8_t level) {
  if (!buildMode || !tocFile || !spineFile || !tocWriter_.has_value()) {
    LOG_DBG("BMC", "createTocEntry called but not in build mode");
    return;
  }

  int16_t spineIndex = -1;

  if (href.empty()) {
    // Unlinked EPUB 3 TOC group.
  } else if (sequentialSpineReader_) {
    // Exact comparison also handles repeated targets. A backwards target wraps
    // once; missing targets scan at most one full spine, never loop forever.
    if (sequentialSpineIndex_ >= 0 && sequentialSpineEntry_.href == href) {
      spineIndex = static_cast<int16_t>(sequentialSpineIndex_);
    } else {
      for (uint32_t checked = 0; checked < spineCount; ++checked) {
        if (++sequentialSpineIndex_ >= spineCount) {
          sequentialSpineIndex_ = 0;
          sequentialSpineReader_->seek(0);
        }
        readSpineEntry(*sequentialSpineReader_, sequentialSpineEntry_);
        if (sequentialSpineEntry_.href == href) {
          spineIndex = static_cast<int16_t>(sequentialSpineIndex_);
          break;
        }
      }
    }
  } else if (useSpineHrefIndex) {
    uint64_t targetHash = HashUtils::fnvHash64(href);
    uint16_t targetLen = static_cast<uint16_t>(href.size());

    auto it =
        std::lower_bound(spineHrefIndex.begin(), spineHrefIndex.end(), SpineHrefIndexEntry{targetHash, targetLen, 0},
                         [](const SpineHrefIndexEntry& a, const SpineHrefIndexEntry& b) {
                           return a.hrefHash < b.hrefHash || (a.hrefHash == b.hrefHash && a.hrefLen < b.hrefLen);
                         });

    while (it != spineHrefIndex.end() && it->hrefHash == targetHash && it->hrefLen == targetLen) {
      spineIndex = it->spineIndex;
      break;
    }

    if (spineIndex == -1) {
      LOG_DBG("BMC", "createTocEntry: Could not find spine item for TOC href %s", href.c_str());
    }
  } else {
    spineFile.seek(0);
    for (int i = 0; i < spineCount; i++) {
      auto spineEntry = readSpineEntry(spineFile);
      if (spineEntry.href == href) {
        spineIndex = static_cast<int16_t>(i);
        break;
      }
    }
    if (spineIndex == -1) {
      LOG_DBG("BMC", "createTocEntry: Could not find spine item for TOC href %s", href.c_str());
    }
  }

  const TocEntry entry(title, href, anchor, level, spineIndex);
  writeTocEntry(*tocWriter_, entry);
  tocCount++;
}

/* ============= READING / LOADING FUNCTIONS ================ */

bool BookMetadataCache::cacheExists(const std::string& cachePath) {
  return Storage.exists((cachePath + bookBinFile).c_str());
}

bool BookMetadataCache::load() {
  if (!Storage.openFileForRead("BMC", cachePath + bookBinFile, bookFile)) {
    return false;
  }

  loaded = false;
  const auto reject = [this]() {
    bookFile.close();
    LOG_ERR("BMC", "Incomplete or invalid book cache header");
    return false;
  };
  const auto readExact = [this](auto& value) {
    return bookFile.read(&value, sizeof(value)) == sizeof(value);
  };
  uint8_t version = 0;
  uint8_t tocReliableByte = 0;
  if (!readExact(version) || version != BOOK_CACHE_VERSION || !readExact(lutOffset) ||
      !readExact(spineCount) || !readExact(tocCount) || !readExact(tocReliableByte)) return reject();
  const size_t fileSize = bookFile.size();
  const size_t lutSize = (static_cast<size_t>(spineCount) + tocCount) * sizeof(uint32_t);
  if (lutOffset < bookFile.position() || lutOffset > fileSize || lutSize > fileSize - lutOffset) return reject();
  tocReliable = (tocReliableByte != 0);

  // Validate lengths against the metadata region BEFORE allocating strings.
  // Interrupted writes must not be accepted as a warm cache by the home screen.
  const auto readMetadata = [&](std::string& value) {
    uint32_t length = 0;
    if (bookFile.position() > lutOffset || lutOffset - bookFile.position() < sizeof(length) ||
        !readExact(length) || length > serialization::MAX_STRING_LENGTH ||
        length > lutOffset - bookFile.position()) return false;
    value.resize(length);
    return length == 0 || bookFile.read(value.data(), length) == length;
  };
  if (!readMetadata(coreMetadata.title) || !readMetadata(coreMetadata.author) ||
      !readMetadata(coreMetadata.language) || !readMetadata(coreMetadata.coverItemHref) ||
      !readMetadata(coreMetadata.textReferenceHref) || !readMetadata(coreMetadata.series) ||
      !readMetadata(coreMetadata.seriesIndex) || !readMetadata(coreMetadata.description) ||
      bookFile.position() != lutOffset) return reject();

  loaded = true;
  LOG_DBG("BMC", "Loaded cache data: %d spine, %d TOC entries", spineCount, tocCount);
  return true;
}

BookMetadataCache::SpineEntry BookMetadataCache::getSpineEntry(const int index) {
  if (!loaded) {
    LOG_ERR("BMC", "getSpineEntry called but cache not loaded");
    return {};
  }

  if (index < 0 || index >= static_cast<int>(spineCount)) {
    LOG_ERR("BMC", "getSpineEntry index %d out of range", index);
    return {};
  }

  // Seek to spine LUT item, read from LUT and get out data
  bookFile.seek(lutOffset + sizeof(uint32_t) * index);
  uint32_t spineEntryPos;
  serialization::readPod(bookFile, spineEntryPos);
  bookFile.seek(spineEntryPos);
  return readSpineEntry(bookFile);
}

bool BookMetadataCache::visitSpineEntries(const std::function<bool(int, const SpineEntry&)>& visitor) {
  if (!loaded || !visitor) return false;
  if (spineCount == 0) return true;
  // Use a separate handle so callbacks may read other metadata, and early exit
  // cannot move the shared random-access reader behind a buffered window.
  const std::string path = cachePath + bookBinFile;
  FsFile stream, offsets;
  if (!Storage.openFileForRead("BMC", path, stream) ||
      !Storage.openFileForRead("BMC", path, offsets)) return false;
  const size_t fileSize = stream.size();
  const size_t entriesStart = static_cast<size_t>(lutOffset) +
                              (static_cast<size_t>(spineCount) + tocCount) * sizeof(uint32_t);
  if (entriesStart > fileSize || !offsets.seek(lutOffset)) return false;
  serialization::BufferedFileReader lookup(offsets, 512);
  uint32_t expectedOffset = 0;
  if (!lookup.readPod(expectedOffset) || expectedOffset < entriesStart || expectedOffset >= fileSize ||
      !stream.seek(expectedOffset)) return false;
  serialization::BufferedFileReader reader(stream);
  SpineEntry entry;
  for (int i = 0; i < spineCount; ++i) {
    // Check every LUT entry while streaming both files. This preserves the
    // random accessor's addressing contract and rejects interrupted/corrupt maps.
    if ((i > 0 && !lookup.readPod(expectedOffset)) || expectedOffset != reader.position()) return false;
    uint32_t hrefBytes = 0;
    if (!reader.readPod(hrefBytes) || hrefBytes > serialization::MAX_STRING_LENGTH ||
        reader.position() > fileSize || hrefBytes > fileSize - reader.position()) return false;
    entry.href.resize(hrefBytes);
    if ((hrefBytes && !reader.read(entry.href.data(), hrefBytes)) ||
        !reader.readPod(entry.cumulativeSize) || !reader.readPod(entry.tocIndex)) return false;
    if (!visitor(i, entry)) return true;
  }
  return true;
}

BookMetadataCache::TocEntry BookMetadataCache::getTocEntry(const int index) {
  if (!loaded) {
    LOG_ERR("BMC", "getTocEntry called but cache not loaded");
    return {};
  }

  if (index < 0 || index >= static_cast<int>(tocCount)) {
    LOG_ERR("BMC", "getTocEntry index %d out of range", index);
    return {};
  }

  // Seek to TOC LUT item, read from LUT and get out data
  bookFile.seek(lutOffset + sizeof(uint32_t) * spineCount + sizeof(uint32_t) * index);
  uint32_t tocEntryPos;
  serialization::readPod(bookFile, tocEntryPos);
  bookFile.seek(tocEntryPos);
  return readTocEntry(bookFile);
}

bool BookMetadataCache::hasNavigableToc() {
  if (!loaded || tocCount == 0 || spineCount == 0) return false;
  // Older caches persisted a 25% coverage heuristic. Repair the decision without
  // reindexing the book or doing a seek per entry. Epub memoizes this result.
  bookFile.seek(lutOffset + sizeof(uint32_t) * spineCount);
  uint32_t firstEntry = 0;
  serialization::readPod(bookFile, firstEntry);
  bookFile.seek(firstEntry);
  TocEntry entry;
  for (int i = 0; i < tocCount; ++i) {
    readTocEntry(bookFile, entry);
    if (entry.spineIndex >= 0 && entry.spineIndex < spineCount) return true;
  }
  return false;
}

std::deque<uint8_t> BookMetadataCache::readTocLevels() {
  std::deque<uint8_t> levels;
  if (!loaded || tocCount == 0) return levels;

  // TOC entries are written contiguously. Read the first offset once to avoid
  // jumping between the lookup table and the data for every chapter.
  bookFile.seek(lutOffset + sizeof(uint32_t) * spineCount);
  uint32_t firstEntry = 0;
  serialization::readPod(bookFile, firstEntry);
  bookFile.seek(firstEntry);
  TocEntry entry;
  for (int i = 0; i < tocCount; ++i) {
    readTocEntry(bookFile, entry);
    levels.push_back(entry.level);
  }
  return levels;
}

void BookMetadataCache::readSpineEntry(FsFile& file, SpineEntry& out) const {
  serialization::readString(file, out.href);
  serialization::readPod(file, out.cumulativeSize);
  serialization::readPod(file, out.tocIndex);
}

void BookMetadataCache::readTocEntry(FsFile& file, TocEntry& out) const {
  serialization::readString(file, out.title);
  serialization::readString(file, out.href);
  serialization::readString(file, out.anchor);
  serialization::readPod(file, out.level);
  serialization::readPod(file, out.spineIndex);
}

BookMetadataCache::SpineEntry BookMetadataCache::readSpineEntry(FsFile& file) const {
  SpineEntry entry;
  readSpineEntry(file, entry);
  return entry;
}

BookMetadataCache::TocEntry BookMetadataCache::readTocEntry(FsFile& file) const {
  TocEntry entry;
  readTocEntry(file, entry);
  return entry;
}
