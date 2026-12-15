#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#include <cstdlib>
#include "Arduino.h"
#include "BuildArena.h"
#include "Epub.h"
#include "Epub/BookMetadataCache.h"
#include "Epub/Page.h"
#include "Epub/Section.h"
#include "GfxRenderer.h"

namespace {
namespace fs = std::filesystem;
std::vector<uint8_t> bytesOf(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
fs::path pixelCacheOf(const std::string& imagePath) {
  const auto dot = imagePath.rfind('.');
  return (dot == std::string::npos ? imagePath : imagePath.substr(0, dot)) + ".1bit.pxc";
}
class EarlyBuildImageTest : public testing::Test {
 protected:
  fs::path work;
  GfxRenderer renderer;
  void SetUp() override {
    char path[] = "/tmp/paperio-early-image-XXXXXX";
    ASSERT_NE(mkdtemp(path), nullptr); work = path;
    testMillisValue = 0; testMillisStep = 1;
  }
  void TearDown() override {
    testMillisStep = 0;
    image_scratch::set(nullptr);
    fs::remove_all(work);
  }
  void checkLivePage(const char* corpus, const char* entry, const char* extension) {
    const auto package = work / "book.epub";
    fs::create_directories(package);
    const auto source = package / (std::string("picture.") + extension);
    Epub imageSource(corpus, (work / "extract-cache").string());
    ASSERT_TRUE(imageSource.extractItemToFile(entry, source.string()));
    std::string html = "<html><body><img src=\"picture." + std::string(extension) +
                       "\" width=\"120\" height=\"80\"/><p>EARLY first image page.</p>";
    for (int i = 0; i < 900; ++i)
      html += "<p>Later text continues while the image page is already available for reading.</p>";
    html += "</body></html>";
    std::ofstream(package / "chapter.xhtml") << html;
    auto epub = std::make_shared<Epub>(package.string(), (work / "cache").string());
    {
      BookMetadataCache metadata(epub->getCachePath());
      ASSERT_TRUE(metadata.beginWrite()); ASSERT_TRUE(metadata.beginContentOpfPass());
      metadata.createSpineEntry("chapter.xhtml");
      ASSERT_TRUE(metadata.endContentOpfPass()); ASSERT_TRUE(metadata.beginTocPass());
      metadata.createTocEntry("Chapter", "chapter.xhtml", "", 1);
      ASSERT_TRUE(metadata.endTocPass()); ASSERT_TRUE(metadata.endWrite());
      ASSERT_TRUE(metadata.buildBookBin(package.string(), {}, true));
    }
    ASSERT_TRUE(epub->load(false, true));
    fs::create_directories(fs::path(epub->getCachePath()) / "sections");
    std::ofstream(fs::path(epub->getCachePath()) / "sections/html_0.bin") << html;
    std::vector<uint8_t> borrowed(64 * 1024, 0xa5);
    BuildArena parserArena(borrowed.data(), borrowed.size());
    Section section(epub, 0, renderer);
    section.setExternalBuildScratch(&parserArena);
    Section::BuildParams params;
    params.fontId = 1; params.viewportWidth = 460; params.viewportHeight = 760;
    std::unique_ptr<Page> page;
    for (int i = 0; i < 10000 && !page; ++i) {
      const auto result = section.stepSectionBuild(params, 1, {}, true);
      ASSERT_NE(result, Section::BuildStep::Failed);
      ASSERT_TRUE(section.hasActiveBuild());
      if (section.activeBuildPageCount() > 0) page = section.loadPageFromActiveBuild(0);
    }
    ASSERT_NE(page, nullptr);
    ASSERT_TRUE(page->hasImages());
    ASSERT_TRUE(page->hasUncachedImages(true, true));
    const auto before = borrowed;
    const auto used = parserArena.used();
    {
      // Deliberately install the parser's live arena as an ambient trap. Image
      // preparation must temporarily detach it, without resetting/writing it.
      image_scratch::ScopedArena ambient(&parserArena);
      EXPECT_TRUE(page->prepareImagesDuringBuild(renderer, 0, 0, true));
      EXPECT_EQ(image_scratch::get(), &parserArena);
    }
    EXPECT_EQ(parserArena.used(), used);
    EXPECT_EQ(borrowed, before);
    EXPECT_TRUE(section.hasActiveBuild());
    EXPECT_FALSE(page->hasUncachedImages(true, true));
    std::vector<fs::path> caches;
    for (const auto& element : page->elements) {
      if (element->getTag() != TAG_PageImage) continue;
      const auto& image = static_cast<const PageImage&>(*element).getImageBlock();
      EXPECT_TRUE(image.hasPixelCache());
      caches.push_back(pixelCacheOf(image.getImagePath()));
    }
    ASSERT_FALSE(caches.empty());
    const auto cachedBytes = bytesOf(caches.front());
    ASSERT_GT(cachedBytes.size(), 6u);
    // Warm reuse does not depend on either the source file or a decoder. Keep
    // the pixel cache but remove the original image and its extracted copy.
    fs::remove(source);
    for (const auto& element : page->elements) {
      if (element->getTag() == TAG_PageImage)
        fs::remove(static_cast<const PageImage&>(*element).getImageBlock().getImagePath());
    }
    EXPECT_TRUE(page->prepareImagesDuringBuild(renderer, 0, 0, true));
    EXPECT_EQ(bytesOf(caches.front()), cachedBytes);
    EXPECT_EQ(borrowed, before);
    bool done = false;
    for (int i = 0; i < 10000; ++i) {
      const auto result = section.stepSectionBuild(params, 1, {}, true);
      ASSERT_NE(result, Section::BuildStep::Failed);
      if (result == Section::BuildStep::Done) { done = true; break; }
    }
    EXPECT_TRUE(done);
    EXPECT_GT(section.pageCount, 1);
    Section warm(epub, 0, renderer);
    ASSERT_TRUE(warm.loadSectionFile(params));
    EXPECT_EQ(warm.pageCount, section.pageCount);
  }
};
TEST_F(EarlyBuildImageTest, PngPageCanPrepareBeforeSectionEndsWithoutTouchingParserArena) {
  checkLivePage(CORPUS_DIR "/test_png_images.epub", "OEBPS/images/png_format.png", "png");
}
TEST_F(EarlyBuildImageTest, JpegPageCanPrepareBeforeSectionEndsWithoutTouchingParserArena) {
  checkLivePage(CORPUS_DIR "/test_jpeg_images.epub", "OEBPS/images/jpeg_format.jpg", "jpg");
}
TEST_F(EarlyBuildImageTest, MissingSourceDoesNotCreateFakeReadyCache) {
  Page page;
  const auto path = (work / "missing.png").string();
  page.elements.push_back(std::make_shared<PageImage>(std::make_shared<ImageBlock>(path, 100, 100, "missing"), 0, 0));
  EXPECT_FALSE(page.prepareImagesDuringBuild(renderer, 0, 0, true));
  EXPECT_TRUE(page.hasUncachedImages(true, true));
  EXPECT_FALSE(fs::exists(pixelCacheOf(path)));
}
TEST_F(EarlyBuildImageTest, PlaceholderPolicySkipsDecodeUntilForced) {
  Page page;
  const auto path = (work / "large.png").string();
  page.elements.push_back(std::make_shared<PageImage>(std::make_shared<ImageBlock>(path, 900, 900, "large"), 0, 0));
  EXPECT_TRUE(page.prepareImagesDuringBuild(renderer, 0, 0, false));
  EXPECT_FALSE(fs::exists(pixelCacheOf(path)));
  EXPECT_TRUE(page.hasPlaceholderImages(false, true));
  EXPECT_FALSE(page.prepareImagesDuringBuild(renderer, 0, 0, true));
  EXPECT_FALSE(fs::exists(pixelCacheOf(path)));
}
}
