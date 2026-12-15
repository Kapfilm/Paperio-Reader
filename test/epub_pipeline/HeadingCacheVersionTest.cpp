#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "Epub.h"
#include "Epub/BookMetadataCache.h"
#include "Epub/Page.h"
#include "Epub/Section.h"
#include "GfxRenderer.h"

namespace {
namespace fs = std::filesystem;

class HeadingCacheVersionTest : public testing::Test {
 protected:
  fs::path work;
  std::shared_ptr<Epub> epub;
  GfxRenderer renderer;

  void SetUp() override {
    char pattern[] = "/tmp/paperio-heading-cache-XXXXXX";
    const char* directory = mkdtemp(pattern);
    ASSERT_NE(directory, nullptr);
    work = directory;
    const auto package = work / "book.epub";
    fs::create_directories(package);
    const std::string html =
        "<html><body><div class=\"title\" style=\"font-size:2.2em\">"
        "<p><span style=\"font-size:2em\">HEADER</span></p></div><p>BODY</p></body></html>";
    std::ofstream(package / "chapter.xhtml") << html;
    epub = std::make_shared<Epub>(package.string(), (work / "cache").string());
    {
      BookMetadataCache metadata(epub->getCachePath());
      ASSERT_TRUE(metadata.beginWrite());
      ASSERT_TRUE(metadata.beginContentOpfPass());
      metadata.createSpineEntry("chapter.xhtml");
      ASSERT_TRUE(metadata.endContentOpfPass());
      ASSERT_TRUE(metadata.beginTocPass());
      metadata.createTocEntry("Chapter", "chapter.xhtml", "", 1);
      ASSERT_TRUE(metadata.endTocPass());
      ASSERT_TRUE(metadata.endWrite());
      ASSERT_TRUE(metadata.buildBookBin(package.string(), {}, true));
    }
    ASSERT_TRUE(epub->load(false, true));
    // Exercise the real Section path using its existing, source-only XHTML
    // cache. Rebuilding layout must keep this safe input cache available.
    fs::create_directories(fs::path(epub->getCachePath()) / "sections");
    std::ofstream(fs::path(epub->getCachePath()) / "sections/html_0.bin") << html;
  }

  void TearDown() override {
    epub.reset();
    fs::remove_all(work);
  }

  static Section::BuildParams parameters(bool embeddedStyle) {
    Section::BuildParams p;
    p.fontId = 1;
    p.viewportWidth = 460;
    p.viewportHeight = 760;
    p.embeddedStyle = embeddedStyle;
    return p;
  }

  fs::path layoutFile() const {
    const auto directory = fs::path(epub->getCachePath()) / "sections";
    for (const auto& entry : fs::directory_iterator(directory)) {
      if (entry.path().filename().string().starts_with("0_") && entry.path().extension() == ".bin")
        return entry.path();
    }
    return {};
  }

  void rejectOldCacheAndRebuild(bool oldEmbeddedStyle, bool requestedEmbeddedStyle) {
    const auto oldParams = parameters(oldEmbeddedStyle);
    const auto requested = parameters(requestedEmbeddedStyle);
    {
      Section initial(epub, 0, renderer);
      ASSERT_TRUE(initial.createSectionFile(oldParams, {}, true));
      ASSERT_TRUE(initial.loadSectionFile(oldParams));
      ASSERT_GT(initial.pageCount, 0);
    }
    const auto oldLayout = layoutFile();
    ASSERT_FALSE(oldLayout.empty());
    {
      std::fstream file(oldLayout, std::ios::binary | std::ios::in | std::ios::out);
      ASSERT_TRUE(file);
      const int currentVersion = file.get();
      ASSERT_GT(currentVersion, 75) << "Compact publisher headings must invalidate v75 layouts";
      file.seekp(0);
      file.put(75);
      ASSERT_TRUE(file);
    }
    {
      Section reopened(epub, 0, renderer);
      EXPECT_FALSE(reopened.loadSectionFile(requested));
      EXPECT_EQ(reopened.pageCount, 0);
    }
    EXPECT_FALSE(fs::exists(oldLayout));
    EXPECT_TRUE(fs::exists(fs::path(epub->getCachePath()) / "sections/html_0.bin"));

    Section rebuilt(epub, 0, renderer);
    ASSERT_TRUE(rebuilt.createSectionFile(requested, {}, true));
    ASSERT_TRUE(rebuilt.loadSectionFile(requested));
    rebuilt.currentPage = 0;
    const auto page = rebuilt.loadPageFromSectionFile();
    ASSERT_NE(page, nullptr);
    bool headerFound = false;
    bool bodyFound = false;
    for (const auto& element : page->elements) {
      if (element->getTag() != TAG_PageLine) continue;
      const auto& block = *static_cast<const PageLine&>(*element).getBlock();
      for (uint16_t i = 0; i < block.wordCount(); ++i) {
        const std::string text = block.wordText(i);
        if (text == "HEADER") {
          headerFound = true;
          EXPECT_FLOAT_EQ(block.getRenderStyle().fontSizeMultiplier, 1.15f);
          EXPECT_EQ(block.wordSizePct(i), 100);
        }
        if (text == "BODY") {
          bodyFound = true;
          EXPECT_FLOAT_EQ(block.getRenderStyle().fontSizeMultiplier, 1.0f);
          EXPECT_EQ(block.wordSizePct(i), 100);
        }
      }
    }
    EXPECT_TRUE(headerFound);
    EXPECT_TRUE(bodyFound);
  }
};

TEST_F(HeadingCacheVersionTest, RejectsOldUnstyledLayoutAndRebuildsCompactPublisherHeading) {
  rejectOldCacheAndRebuild(false, false);
}

TEST_F(HeadingCacheVersionTest, RejectsOldStyledLayoutAndRebuildsCompactPublisherHeading) {
  rejectOldCacheAndRebuild(true, true);
}

TEST_F(HeadingCacheVersionTest, StyledReaderRejectsOldNoCssFallbackBeforeRebuilding) {
  rejectOldCacheAndRebuild(false, true);
}
}  // namespace
