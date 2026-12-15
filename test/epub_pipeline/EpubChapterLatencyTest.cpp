#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <cstdlib>
#include "Arduino.h"
#include "Epub.h"
#include "Epub/BookMetadataCache.h"
#include "Epub/Page.h"
#include "Epub/Section.h"
#include "GfxRenderer.h"

namespace {
std::string textOf(const Page& page) {
  std::string text;
  for (const auto& element : page.elements) {
    if (element->getTag() != TAG_PageLine) continue;
    const auto& block = *static_cast<const PageLine&>(*element).getBlock();
    for (uint16_t i = 0; i < block.wordCount(); ++i) text += std::string(block.wordText(i)) + ' ';
  }
  return text;
}
class EpubChapterLatencyTest : public testing::Test {
 protected:
  std::filesystem::path work;
  std::shared_ptr<Epub> epub;
  GfxRenderer renderer;
  void SetUp() override {
    char path[] = "/tmp/paperio-chapter-latency-XXXXXX";
    ASSERT_NE(mkdtemp(path), nullptr); work = path;
    const auto package = work / "book.epub";
    std::filesystem::create_directories(package);
    std::string html = "<html><body><p>FIRSTPAGE starts here.</p>";
    for (int i = 0; i < 1200; ++i) {
      if (i == 3) html += "<p id=\"chosen\">CHOSEN chapter starts here.</p>";
      if (i == 400) html += "<p id=\"id12345\">COMPACT chapter starts here.</p>";
      if (i == 1100) html += "<p id=\"late\">LATE chapter starts here.</p>";
      html += "<p>Ordinary prose fills the long chapter while the chosen page can already be read. "
              "The completed layout must keep exactly the same navigation coordinates.</p>";
    }
    html += "</body></html>";
    std::ofstream(package / "chapter.xhtml") << html;
    epub = std::make_shared<Epub>(package.string(), (work / "cache").string());
    {
      BookMetadataCache metadata(epub->getCachePath());
      ASSERT_TRUE(metadata.beginWrite()); ASSERT_TRUE(metadata.beginContentOpfPass());
      metadata.createSpineEntry("chapter.xhtml");
      ASSERT_TRUE(metadata.endContentOpfPass()); ASSERT_TRUE(metadata.beginTocPass());
      metadata.createTocEntry("Start", "chapter.xhtml", "", 1);
      metadata.createTocEntry("Chosen", "chapter.xhtml", "chosen", 1);
      metadata.createTocEntry("Late", "chapter.xhtml", "late", 1);
      metadata.createTocEntry("Compact", "chapter.xhtml", "id12345", 1);
      ASSERT_TRUE(metadata.endTocPass()); ASSERT_TRUE(metadata.endWrite());
      ASSERT_TRUE(metadata.buildBookBin(package.string(), {}, true));
    }
    ASSERT_TRUE(epub->load(false, true));
    ASSERT_FALSE(epub->isFb2Package());
    std::filesystem::create_directories(std::filesystem::path(epub->getCachePath()) / "sections");
    std::ofstream(std::filesystem::path(epub->getCachePath()) / "sections/html_0.bin") << html;
    testMillisValue = 0; testMillisStep = 1;
  }
  void TearDown() override {
    testMillisStep = 0; epub.reset(); std::filesystem::remove_all(work);
  }
  Section::BuildParams params() const {
    Section::BuildParams p; p.fontId = 1; p.viewportWidth = 460; p.viewportHeight = 760;
    return p;
  }
  void checkTarget(const std::string& anchor, int tocIndex, const std::string& expectedText, bool attachDuringBuild = false) {
    Section section(epub, 0, renderer);
    bool watching = !attachDuringBuild;
    if (!anchor.empty() && watching) section.watchBuildAnchor(anchor);
    std::optional<uint16_t> firstPage;
    uint16_t pagesWhenVisible = 0;
    int percentWhenVisible = 100;
    std::string earlyText;
    bool complete = false;
    for (int i = 0; i < 10000; ++i) {
      const auto result = section.stepSectionBuild(params(), 1, {}, true);
      ASSERT_NE(result, Section::BuildStep::Failed);
      if (!watching && section.hasActiveBuild() && section.activeBuildPageCount() > 5) {
        section.watchBuildAnchor(anchor); watching = true;
      }
      if (!firstPage && watching && section.hasActiveBuild()) {
        const auto page = anchor.empty() && section.activeBuildPageCount() > 0
                              ? std::optional<uint16_t>(0) : section.getBuiltAnchorPage();
        if (page) {
          auto live = section.loadPageFromActiveBuild(*page);
          ASSERT_NE(live, nullptr);
          firstPage = page; earlyText = textOf(*live);
          pagesWhenVisible = section.activeBuildPageCount();
          percentWhenVisible = section.activeBuildPercent();
        }
      }
      if (result == Section::BuildStep::Done) { complete = true; break; }
    }
    ASSERT_TRUE(complete); ASSERT_TRUE(firstPage);
    EXPECT_LT(percentWhenVisible, 100);
    EXPECT_LT(pagesWhenVisible, section.pageCount);
    EXPECT_NE(earlyText.find(expectedText), std::string::npos);
    EXPECT_EQ(section.getPageForTocIndex(tocIndex), firstPage);
    section.currentPage = *firstPage;
    auto finished = section.loadPageFromSectionFile(); ASSERT_NE(finished, nullptr);
    EXPECT_EQ(textOf(*finished), earlyText);
    Section warm(epub, 0, renderer);
    ASSERT_TRUE(warm.loadSectionFile(params()));
    EXPECT_FALSE(warm.hasActiveBuild());
    EXPECT_EQ(warm.pageCount, section.pageCount);
    EXPECT_EQ(warm.getPageForTocIndex(tocIndex), firstPage);
  }
};
TEST_F(EpubChapterLatencyTest, AnchorlessChapterFirstPageAppearsBeforeEndOfIndexing) {
  checkTarget("", 0, "FIRSTPAGE");
}
TEST_F(EpubChapterLatencyTest, SelectedAnchorPageAppearsBeforeEndAndMatchesWarmCache) {
  checkTarget("chosen", 1, "CHOSEN");
}
TEST_F(EpubChapterLatencyTest, ChapterSelectionCanReuseAnchorsFromAnAlreadyRunningBuild) {
  checkTarget("chosen", 1, "CHOSEN", true);
}
TEST_F(EpubChapterLatencyTest, CompactNumericAnchorAppearsEarlyAndMatchesFinalCache) {
  checkTarget("id12345", 3, "COMPACT");
}
TEST_F(EpubChapterLatencyTest, LaterAnchorNeverDisplaysAnEarlierChapter) {
  checkTarget("late", 2, "LATE");
}
TEST_F(EpubChapterLatencyTest, MissingAnchorDoesNotDisplayAnUnrelatedEarlyPage) {
  Section section(epub, 0, renderer);
  section.watchBuildAnchor("missing");
  bool complete = false;
  for (int i = 0; i < 10000; ++i) {
    const auto result = section.stepSectionBuild(params(), 1, {}, true);
    ASSERT_NE(result, Section::BuildStep::Failed);
    EXPECT_FALSE(section.getBuiltAnchorPage());
    if (result == Section::BuildStep::Done) { complete = true; break; }
  }
  ASSERT_TRUE(complete);
  EXPECT_FALSE(section.getPageForAnchor("missing"));
}

}
