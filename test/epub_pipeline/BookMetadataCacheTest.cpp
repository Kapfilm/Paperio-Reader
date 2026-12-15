#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstring>
#include <cstdlib>
#include "Epub/BookMetadataCache.h"
#include "Epub/parsers/TocNavParser.h"
#include "Epub.h"

namespace {
class BookMetadataCacheRecovery : public ::testing::Test {
 protected:
  std::string dir;
  void SetUp() override {
    char path[] = "/tmp/paperio-book-cache-XXXXXX";
    const char* made = mkdtemp(path);
    ASSERT_NE(made, nullptr);
    dir = made;
  }
  void TearDown() override { std::filesystem::remove_all(dir); }
  void write(const std::vector<unsigned char>& bytes) {
    std::ofstream out(dir + "/book.bin", std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  }
  static std::vector<unsigned char> valid() {
    // Version 12, metadata boundary 42, no spine/TOC entries, eight empty strings.
    std::vector<unsigned char> bytes(42, 0);
    bytes[0] = 12;
    bytes[1] = 42;
    return bytes;
  }
};
TEST_F(BookMetadataCacheRecovery, RejectsEveryTruncatedHeader) {
  const auto bytes = valid();
  for (size_t n = 0; n < bytes.size(); ++n) {
    write({bytes.begin(), bytes.begin() + n});
    BookMetadataCache cache(dir);
    EXPECT_FALSE(cache.load()) << "truncated length=" << n;
  }
  write(bytes);
  BookMetadataCache complete(dir);
  EXPECT_TRUE(complete.load());
}
TEST_F(BookMetadataCacheRecovery, RejectsStringOutsideMetadataAndMissingLookupTable) {
  auto bytes = valid();
  bytes[10] = 255;  // First string length goes beyond the metadata region.
  write(bytes);
  { BookMetadataCache cache(dir); EXPECT_FALSE(cache.load()); }
  bytes = valid();
  bytes[5] = 1;  // One spine entry requires a 4-byte lookup absent from this file.
  write(bytes);
  { BookMetadataCache cache(dir); EXPECT_FALSE(cache.load()); }
}

TEST_F(BookMetadataCacheRecovery, NavResolvesFragmentsAndScopedEpubNamespace) {
  BookMetadataCache cache(dir);
  ASSERT_TRUE(cache.beginWrite());
  ASSERT_TRUE(cache.beginContentOpfPass());
  cache.createSpineEntry("OPS/nav.xhtml");
  ASSERT_TRUE(cache.endContentOpfPass());
  ASSERT_TRUE(cache.beginTocPass());

  const std::string navPath = "OPS/nav.xhtml";
  const std::string xml = R"(<html xmlns:book="http://www.idpf.org/2007/ops"><body>
      <div xmlns:book="https://example.invalid"><nav book:type="toc"><ol>
        <li><a href="#ignored">Wrong namespace</a></li>
      </ol></nav></div>
      <nav book:type="toc"><ol><li><a href="#target">Self reference</a></li></ol></nav>
      </body></html>)";
  TocNavParser parser(navPath, xml.size(), &cache, nullptr);
  ASSERT_TRUE(parser.setup());
  ASSERT_EQ(parser.write(reinterpret_cast<const uint8_t*>(xml.data()), xml.size()), xml.size());
  ASSERT_TRUE(cache.endTocPass());
  ASSERT_TRUE(cache.endWrite());
  ASSERT_TRUE(cache.buildBookBin(dir, {}, true));
  ASSERT_TRUE(cache.load());
  ASSERT_EQ(cache.getTocCount(), 1);
  const auto entry = cache.getTocEntry(0);
  EXPECT_EQ(entry.href, navPath);
  EXPECT_EQ(entry.anchor, "target");
  EXPECT_EQ(entry.spineIndex, 0);
}
// FB2 chapters are split into virtual spines; note sections also count as spines
// but deliberately do not appear in the generated TOC. Conclave has 145 spines
// and only 22 named main-text entries, below the generic EPUB 25% heuristic.
TEST_F(BookMetadataCacheRecovery, Fb2KeepsSparseNamedTocWithSyntheticFallbackEnabled) {
  const std::string package = dir + "/fb2_book/package.epub";
  std::filesystem::create_directories(package);
  std::ofstream(dir + "/fb2_book/.fb2_source") << "source.fb2";
  Epub epub(package, dir);
  ASSERT_TRUE(epub.isFb2Package());
  {
    BookMetadataCache cache(epub.getCachePath());
    ASSERT_TRUE(cache.beginWrite());
    ASSERT_TRUE(cache.beginContentOpfPass());
    for (int i = 0; i < 145; ++i) cache.createSpineEntry("chapter" + std::to_string(i) + ".xhtml");
    ASSERT_TRUE(cache.endContentOpfPass());
    ASSERT_TRUE(cache.beginTocPass());
    cache.createTocEntry("От автора", "chapter1.xhtml", "section1", 1);
    cache.createTocEntry("1. Sede vacante[2]", "chapter3.xhtml", "section3", 1);
    for (int i = 2; i < 22; ++i)
      cache.createTocEntry("Глава " + std::to_string(i), "chapter" + std::to_string(i + 3) + ".xhtml", "", 1);
    ASSERT_TRUE(cache.endTocPass());
    ASSERT_TRUE(cache.endWrite());
    ASSERT_TRUE(cache.buildBookBin(package, {}, true));
    ASSERT_TRUE(cache.load());
    ASSERT_TRUE(cache.isTocReliable());
  }
  ASSERT_TRUE(epub.load(false, true));
  epub.setSyntheticTocFallbackEnabled(true);
  EXPECT_TRUE(epub.hasReliableToc());
  EXPECT_EQ(epub.getTocItemsCount(), 22);
  EXPECT_EQ(epub.getTocItem(0).title, "От автора");
  EXPECT_EQ(epub.getTocItem(1).title, "1. Sede vacante[2]");
  EXPECT_EQ(epub.getSpineIndexForTocIndex(1), 3);
  EXPECT_EQ(epub.getTocIndexForSpineIndex(3), 1);

  // Regular EPUBs also retain valid sparse publisher chapter names.
  const std::string regular = dir + "/regular.epub";
  std::filesystem::create_directories(regular);
  Epub other(regular, dir);
  std::filesystem::create_directories(other.getCachePath());
  std::filesystem::copy_file(epub.getCachePath() + "/book.bin", other.getCachePath() + "/book.bin");
  ASSERT_TRUE(other.load(false, true));
  other.setSyntheticTocFallbackEnabled(true);
  EXPECT_TRUE(other.hasReliableToc());
  EXPECT_EQ(other.getTocItemsCount(), 22);
  EXPECT_EQ(other.getSpineIndexForTocIndex(1), 3);
}
}  // namespace

TEST_F(BookMetadataCacheRecovery, SequentialTocHandlesBibleSizeRepeatedBackwardAndMissingTargets) {
  BookMetadataCache cache(dir);
  ASSERT_TRUE(cache.beginWrite());
  ASSERT_TRUE(cache.beginContentOpfPass());
  for (int i = 0; i < 3941; ++i) cache.createSpineEntry("chapter" + std::to_string(i));
  ASSERT_TRUE(cache.endContentOpfPass());
  ASSERT_TRUE(cache.beginTocPass(true));
  for (int i = 0; i < 3941; ++i) cache.createTocEntry(std::to_string(i), "chapter" + std::to_string(i), "", 1);
  cache.createTocEntry("repeat", "chapter3940", "", 1);
  cache.createTocEntry("back", "chapter2", "", 1);
  cache.createTocEntry("missing", "missing", "", 1);
  cache.createTocEntry("first", "chapter0", "", 1);
  ASSERT_TRUE(cache.endTocPass());
  ASSERT_TRUE(cache.endWrite());
  // Inspect the streamed temp records directly: no package/ZIP needed for this lookup test.
  std::ifstream in(dir + "/toc.bin.tmp", std::ios::binary);
  auto string = [&]() { uint32_t size = 0; in.read(reinterpret_cast<char*>(&size), 4); in.seekg(size, std::ios::cur); };
  for (int i = 0; i < 3945; ++i) {
    string(); string(); string();
    uint8_t level; int16_t spine;
    in.read(reinterpret_cast<char*>(&level), 1);
    in.read(reinterpret_cast<char*>(&spine), 2);
    ASSERT_TRUE(in.good());
    const int expected = i < 3941 ? i : i == 3941 ? 3940 : i == 3942 ? 2 : i == 3943 ? -1 : 0;
    EXPECT_EQ(spine, expected) << i;
  }
}

TEST_F(BookMetadataCacheRecovery, Epub3NavKeepsUnlinkedGroupAndLinkedChaptersInOrder) {
  const std::string package = dir + "/package.epub";
  std::filesystem::create_directories(package);
  BookMetadataCache cache(dir);
  ASSERT_TRUE(cache.beginWrite());
  ASSERT_TRUE(cache.beginContentOpfPass());
  cache.createSpineEntry("book.xhtml");
  ASSERT_TRUE(cache.endContentOpfPass());
  ASSERT_TRUE(cache.beginTocPass());
  const std::string nav = R"(<html><body><nav epub:type="toc"><ol>
    <li><a href="book.xhtml#intro">Introduction</a></li>
    <li><span>Part <span>One</span></span><ol>
      <li><a href="book.xhtml#first">First chapter</a></li>
      <li><a href="book.xhtml#second"><span>Second chapter</span></a></li>
    </ol></li></ol></nav></body></html>)";
  const std::string base;
  TocNavParser parser(base, nav.size(), &cache, nullptr);
  ASSERT_TRUE(parser.setup());
  ASSERT_EQ(parser.write(reinterpret_cast<const uint8_t*>(nav.data()), nav.size()), nav.size());
  ASSERT_TRUE(cache.endTocPass());
  ASSERT_TRUE(cache.endWrite());
  ASSERT_TRUE(cache.buildBookBin(package, {}, true));
  ASSERT_TRUE(cache.load());
  ASSERT_EQ(cache.getTocCount(), 4);
  EXPECT_EQ(cache.readTocLevels(), (std::deque<uint8_t>{1, 1, 2, 2}));
  EXPECT_EQ(cache.getTocEntry(0).anchor, "intro");
  EXPECT_EQ(cache.getTocEntry(1).title, "Part One");
  EXPECT_EQ(cache.getTocEntry(1).level, 1);
  EXPECT_EQ(cache.getTocEntry(1).spineIndex, -1);
  EXPECT_EQ(cache.getTocEntry(2).level, 2);
  EXPECT_EQ(cache.getTocEntry(2).anchor, "first");
  EXPECT_EQ(cache.getTocEntry(3).title, "Second chapter");
  EXPECT_EQ(cache.getTocEntry(3).anchor, "second");
}

TEST_F(BookMetadataCacheRecovery, HotelSparseTocSurvivesOldNegativeCacheDecision) {
  const auto package = dir + "/hotel.epub";
  std::filesystem::create_directories(package);
  Epub epub(package, dir);
  {
    BookMetadataCache cache(epub.getCachePath());
    ASSERT_TRUE(cache.beginWrite());
    ASSERT_TRUE(cache.beginContentOpfPass());
    for (int i = 0; i < 26; ++i) cache.createSpineEntry("part" + std::to_string(i) + ".xhtml");
    ASSERT_TRUE(cache.endContentOpfPass());
    ASSERT_TRUE(cache.beginTocPass());
    const char* names[] = {"Понедельник. Вечер", "Вторник", "Среда", "Четверг", "Пятница"};
    const int targets[] = {4, 7, 12, 17, 22};
    for (int i = 0; i < 5; ++i)
      cache.createTocEntry(names[i], "part" + std::to_string(targets[i]) + ".xhtml", "id" + std::to_string(i + 1), 1);
    ASSERT_TRUE(cache.endTocPass());
    ASSERT_TRUE(cache.endWrite());
    ASSERT_TRUE(cache.buildBookBin(package, {}, true));
    ASSERT_TRUE(cache.load());
    ASSERT_TRUE(cache.isTocReliable());
  }
  // Header byte 9 was false in existing firmware for this valid 5/26 TOC.
  { std::fstream file(epub.getCachePath() + "/book.bin", std::ios::in | std::ios::out | std::ios::binary);
    file.seekp(9); file.put(0); }
  ASSERT_TRUE(epub.load(false, true));
  epub.setSyntheticTocFallbackEnabled(true);
  EXPECT_TRUE(epub.hasReliableToc());
  EXPECT_EQ(epub.getTocItemsCount(), 5);
  EXPECT_EQ(epub.getTocItem(0).title, "Понедельник. Вечер");
  EXPECT_EQ(epub.getTocItem(4).anchor, "id5");
  EXPECT_EQ(epub.getSpineIndexForTocIndex(4), 22);
}

TEST_F(BookMetadataCacheRecovery, UnresolvableTocStillUsesSectionFallback) {
  const auto package = dir + "/broken.epub";
  std::filesystem::create_directories(package);
  Epub epub(package, dir);
  {
    BookMetadataCache cache(epub.getCachePath());
    ASSERT_TRUE(cache.beginWrite()); ASSERT_TRUE(cache.beginContentOpfPass());
    cache.createSpineEntry("text.xhtml");
    ASSERT_TRUE(cache.endContentOpfPass()); ASSERT_TRUE(cache.beginTocPass());
    cache.createTocEntry("Missing", "missing.xhtml", "", 1);
    ASSERT_TRUE(cache.endTocPass()); ASSERT_TRUE(cache.endWrite());
    ASSERT_TRUE(cache.buildBookBin(package, {}, true));
  }
  ASSERT_TRUE(epub.load(false, true)); epub.setSyntheticTocFallbackEnabled(true);
  EXPECT_FALSE(epub.hasReliableToc());
  EXPECT_EQ(epub.getTocItemsCount(), 1);
  EXPECT_EQ(epub.getTocItem(0).href, "text.xhtml");
}


namespace {
void buildSpineWalkFixture(BookMetadataCache& cache, const std::string& dir, const int count) {
  ASSERT_TRUE(cache.beginWrite());
  ASSERT_TRUE(cache.beginContentOpfPass());
  for (int i = 0; i < count; ++i)
    cache.createSpineEntry("OPS/chapter-" + std::to_string(i) + ".xhtml");
  ASSERT_TRUE(cache.endContentOpfPass());
  ASSERT_TRUE(cache.beginTocPass());
  if (count > 0) cache.createTocEntry("Start", "OPS/chapter-0.xhtml", "start", 1);
  ASSERT_TRUE(cache.endTocPass());
  ASSERT_TRUE(cache.endWrite());
  ASSERT_TRUE(cache.buildBookBin(dir, {}, true));
  ASSERT_TRUE(cache.load());
}
}

TEST_F(BookMetadataCacheRecovery, SequentialSpinesMatchRandomLookupWithTwoSeeksInsteadOf3464) {
  BookMetadataCache cache(dir);
  constexpr int count = 1732;
  buildSpineWalkFixture(cache, dir, count);
  std::vector<BookMetadataCache::SpineEntry> expected;
  test_file_io::resetSeeks();
  for (int i = 0; i < count; ++i) expected.push_back(cache.getSpineEntry(i));
  EXPECT_EQ(test_file_io::seeks, 2u * count);
  test_file_io::resetSeeks();
  int seen = 0;
  ASSERT_TRUE(cache.visitSpineEntries([&](int index, const BookMetadataCache::SpineEntry& entry) {
    EXPECT_EQ(index, seen++);
    EXPECT_EQ(entry.href, expected[index].href);
    EXPECT_EQ(entry.cumulativeSize, expected[index].cumulativeSize);
    EXPECT_EQ(entry.tocIndex, expected[index].tocIndex);
    return true;
  }));
  EXPECT_EQ(seen, count);
  EXPECT_EQ(test_file_io::seeks, 2u);
}

TEST_F(BookMetadataCacheRecovery, SequentialSpineCallbackMayReadMetadataAndStopEarly) {
  BookMetadataCache cache(dir);
  buildSpineWalkFixture(cache, dir, 8);
  int seen = 0;
  ASSERT_TRUE(cache.visitSpineEntries([&](int index, const BookMetadataCache::SpineEntry& entry) {
    EXPECT_EQ(entry.href, cache.getSpineEntry(index).href);
    EXPECT_EQ(cache.getTocEntry(0).title, "Start");
    return ++seen < 3;
  }));
  EXPECT_EQ(seen, 3);
  EXPECT_EQ(cache.getSpineEntry(7).href, "OPS/chapter-7.xhtml");
  int all = 0;
  ASSERT_TRUE(cache.visitSpineEntries([&](int, const auto&) { ++all; return true; }));
  EXPECT_EQ(all, 8);
}

TEST_F(BookMetadataCacheRecovery, SequentialSpinesRejectBadOffsetsAndTruncatedRecords) {
  {
    BookMetadataCache cache(dir);
    buildSpineWalkFixture(cache, dir, 4);
  }
  const auto path = dir + "/book.bin";
  std::ifstream source(path, std::ios::binary);
  const std::vector<char> validBytes((std::istreambuf_iterator<char>(source)), {});
  source.close();
  uint32_t lut = 0;
  std::memcpy(&lut, validBytes.data() + 1, sizeof(lut));
  // First offset outside the file, a non-contiguous second record, and short payload.
  for (int failure = 0; failure < 3; ++failure) {
    auto bytes = validBytes;
    if (failure == 0) {
      const uint32_t bad = bytes.size() + 1;
      std::memcpy(bytes.data() + lut, &bad, sizeof(bad));
    } else if (failure == 1) {
      uint32_t bad = 0;
      std::memcpy(&bad, bytes.data() + lut + 4, 4);
      ++bad;
      std::memcpy(bytes.data() + lut + 4, &bad, 4);
    } else {
      uint32_t first = 0;
      std::memcpy(&first, bytes.data() + lut, 4);
      bytes.resize(first + 6);
    }
    { std::ofstream out(path, std::ios::binary); out.write(bytes.data(), bytes.size()); }
    BookMetadataCache cache(dir);
    ASSERT_TRUE(cache.load());
    EXPECT_FALSE(cache.visitSpineEntries([](int, const auto&) { return true; })) << failure;
  }
}

TEST_F(BookMetadataCacheRecovery, SequentialSpinesHandleEmptyUnloadedAndMissingCaches) {
  BookMetadataCache cache(dir);
  EXPECT_FALSE(cache.visitSpineEntries([](int, const auto&) { return true; }));
  buildSpineWalkFixture(cache, dir, 0);
  bool called = false;
  EXPECT_TRUE(cache.visitSpineEntries([&](int, const auto&) { called = true; return true; }));
  EXPECT_FALSE(called);
  EXPECT_FALSE(cache.visitSpineEntries({}));
  // A previously-loaded index whose backing file disappears must not yield stale targets.
  { BookMetadataCache populated(dir); buildSpineWalkFixture(populated, dir, 2);
    std::filesystem::remove(dir + "/book.bin");
    EXPECT_FALSE(populated.visitSpineEntries([](int, const auto&) { return true; })); }
}
