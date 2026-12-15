#include <gtest/gtest.h>

#include <map>
#include <fstream>
#include <filesystem>
#include <unistd.h>
#include <memory>
#include <string>

#include "Epub/Page.h"
#include "Epub/parsers/ChapterHtmlSlimParser.h"
#include "GfxRenderer.h"

namespace {

struct HeadingWord {
  RenderStyle block;
  uint8_t sizePct;
  EpdFontFamily::Style style;
};

// Read the actual layout product, including the per-word size channel. A compact
// BlockStyle alone is insufficient if publisher spans enlarge every heading word.
std::map<std::string, HeadingWord> parseHeadingWords(const std::string& body, bool embeddedStyle = true,
                                                     const FontSizeLadder& ladder = {}, const std::string& stylesheet = {}) {
  GfxRenderer renderer;
  CssParser css("");
  if (!stylesheet.empty()) {
    char path[] = "/tmp/paperio-heading-css-XXXXXX";
    const int fd = mkstemp(path);
    EXPECT_GE(fd, 0);
    if (fd >= 0) {
      close(fd);
      { std::ofstream file(path); file << stylesheet; }
      FsFile source;
      EXPECT_TRUE(Storage.openFileForRead("TEST", path, source));
      EXPECT_TRUE(css.loadFromStream(source));
      source.close();
      std::filesystem::remove(path);
    }
  }
  std::map<std::string, HeadingWord> words;
  const std::string html = "<html><body>" + body + "</body></html>";
  ChapterHtmlSlimParser parser(
      nullptr, renderer, 1, 1.0f, false, 0, 460, 760, false, false, false,
      [&](std::unique_ptr<Page> page) {
        for (const auto& element : page->elements) {
          if (element->getTag() != TAG_PageLine) continue;
          const auto& block = *static_cast<const PageLine&>(*element).getBlock();
          for (uint16_t i = 0; i < block.wordCount(); ++i) {
            words.emplace(block.wordText(i),
                          HeadingWord{block.getRenderStyle(), block.wordSizePct(i), block.wordStyle(i)});
          }
        }
      },
      embeddedStyle, "", "", 0, {}, nullptr, &css);
  parser.setFontSizeLadder(ladder);
  EXPECT_TRUE(parser.setup(html.size()));
  EXPECT_EQ(parser.write(reinterpret_cast<const uint8_t*>(html.data()), html.size()), html.size());
  EXPECT_TRUE(parser.finalize());
  return words;
}

TEST(CompactHeadingTest, EverySemanticLevelUsesCompactScaleWithAndWithoutEmbeddedStyles) {
  const float expected[] = {1.15f, 1.08f, 1.0f, 1.0f, 1.0f, 1.0f};
  for (const bool embeddedStyle : {false, true}) {
    for (const bool publisherSize : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "embedded=" << embeddedStyle << " publisher=" << publisherSize);
      std::string body;
      for (int level = 1; level <= 6; ++level) {
        const std::string tag = "h" + std::to_string(level);
        body += "<" + tag + (publisherSize ? " style=\"font-size:3em\"" : "") + ">HEAD" + std::to_string(level) + "</" +
                tag + ">";
      }
      const auto words = parseHeadingWords(body, embeddedStyle);
      ASSERT_EQ(words.size(), 6u);
      for (int level = 1; level <= 6; ++level) {
        const auto& word = words.at("HEAD" + std::to_string(level));
        EXPECT_FLOAT_EQ(word.block.fontSizeMultiplier, expected[level - 1]);
        EXPECT_EQ(word.block.headingFontId, 0);
        EXPECT_EQ(word.block.alignment, CssTextAlign::Center);
        EXPECT_NE(static_cast<uint8_t>(word.style) & EpdFontFamily::BOLD, 0);
        EXPECT_EQ(word.sizePct, 100);
      }
    }
  }
}

TEST(CompactHeadingTest, EnlargedInlineAndAncestorStylesCannotUndoCompactHeading) {
  const auto words = parseHeadingWords(
      "<div style=\"font-size:2em\"><h1 style=\"font-size:3em\">"
      "PLAIN <span style=\"font-size:2em\">SPAN <big>BIG</big></span> "
      "<span style=\"float:left;font-size:4em\">FLOAT</span>"
      "</h1></div>");
  for (const char* text : {"PLAIN", "SPAN", "BIG", "FLOAT"}) {
    SCOPED_TRACE(text);
    ASSERT_EQ(words.count(text), 1u);
    EXPECT_FLOAT_EQ(words.at(text).block.fontSizeMultiplier, 1.15f);
    EXPECT_EQ(words.at(text).sizePct, 100);
  }
}

TEST(CompactHeadingTest, SmallerAndSuperscriptWordsSurviveWithoutLeakingIntoFollowingProse) {
  const auto words = parseHeadingWords(
      "<h1>HEADER <span style=\"font-size:0.8em\">SMALL</span> <sup>SUP</sup></h1>"
      "<p>BODY <span style=\"font-size:2em\">LARGE</span> TAIL</p>");
  ASSERT_EQ(words.size(), 6u);
  EXPECT_FLOAT_EQ(words.at("HEADER").block.fontSizeMultiplier, 1.15f);
  EXPECT_EQ(words.at("SMALL").sizePct, 80);
  EXPECT_EQ(words.at("SUP").sizePct, 50);
  EXPECT_NE(static_cast<uint8_t>(words.at("SUP").style) & EpdFontFamily::SUP, 0);
  for (const char* text : {"BODY", "LARGE", "TAIL"}) {
    EXPECT_FLOAT_EQ(words.at(text).block.fontSizeMultiplier, 1.0f);
    EXPECT_EQ(static_cast<uint8_t>(words.at(text).style) & EpdFontFamily::BOLD, 0);
  }
  EXPECT_EQ(words.at("BODY").sizePct, 100);
  EXPECT_EQ(words.at("LARGE").sizePct, 200);
  EXPECT_EQ(words.at("TAIL").sizePct, 100);
}

TEST(CompactHeadingTest, RealFontLadderAndAuxiliaryBudgetPreserveEffectiveHeadingSize) {
  FontSizeLadder ladder;
  ladder.addRung(1, 100);
  ladder.addRung(2, 115);
  ladder.addRung(3, 108);
  const auto words = parseHeadingWords("<h1>FIRST</h1><h2>SECOND</h2><h3>THIRD</h3>", true, ladder);
  ASSERT_EQ(words.size(), 3u);
  EXPECT_EQ(words.at("FIRST").block.headingFontId, 2);
  EXPECT_FLOAT_EQ(words.at("FIRST").block.fontSizeMultiplier, 1.0f);
  // The first heading claims the one auxiliary-font slot; H2 must retain its
  // requested scale when its different nearest native font cannot be loaded.
  EXPECT_EQ(words.at("SECOND").block.headingFontId, 0);
  EXPECT_FLOAT_EQ(words.at("SECOND").block.fontSizeMultiplier, 1.08f);
  EXPECT_EQ(words.at("THIRD").block.headingFontId, 0);
  EXPECT_FLOAT_EQ(words.at("THIRD").block.fontSizeMultiplier, 1.0f);
}

TEST(CompactHeadingTest, LineBreakWithinHeadingRetainsCompactSizeOnBothLines) {
  const auto words = parseHeadingWords("<h1>FIRST<br/>SECOND</h1><p>BODY</p>");
  EXPECT_FLOAT_EQ(words.at("FIRST").block.fontSizeMultiplier, 1.15f);
  EXPECT_FLOAT_EQ(words.at("SECOND").block.fontSizeMultiplier, 1.15f);
  EXPECT_FLOAT_EQ(words.at("BODY").block.fontSizeMultiplier, 1.0f);
}

TEST(CompactHeadingTest, HotelPublisherTitleContainersStayCompactAcrossChildParagraphs) {
  const std::string css = ".title {font-size:2.2em;font-weight:bold;text-align:center;}"
                          ".title1 {font-size:1.8em;font-weight:bold;text-align:center;}"
                          ".p {text-indent:0;text-align:inherit;}";
  for (const bool embedded : {false, true}) {
    const auto words = parseHeadingWords(
        "<div class=\"title\"><p class=\"p\">AUTHOR</p><p class=\"p\">HOTEL</p></div>"
        "<div class=\"title1\"><p class=\"p\"><span style=\"font-size:3em\">MONDAY</span></p>"
        "<p class=\"p\">EVENING</p></div><p>BODY</p>", embedded, {}, css);
    for (const char* text : {"AUTHOR", "HOTEL", "MONDAY", "EVENING", "BODY"}) ASSERT_EQ(words.count(text), 1u);
    for (const char* text : {"AUTHOR", "HOTEL"}) EXPECT_FLOAT_EQ(words.at(text).block.fontSizeMultiplier, 1.15f);
    for (const char* text : {"MONDAY", "EVENING"}) EXPECT_FLOAT_EQ(words.at(text).block.fontSizeMultiplier, 1.08f);
    for (const char* text : {"AUTHOR", "HOTEL", "MONDAY", "EVENING"}) {
      EXPECT_EQ(words.at(text).sizePct, 100);
      EXPECT_NE(static_cast<uint8_t>(words.at(text).style) & EpdFontFamily::BOLD, 0);
    }
    EXPECT_FLOAT_EQ(words.at("BODY").block.fontSizeMultiplier, 1.0f);
    EXPECT_EQ(static_cast<uint8_t>(words.at("BODY").style) & EpdFontFamily::BOLD, 0);
  }
}

TEST(CompactHeadingTest, ExplicitHeadingRolesAndClassesDoNotShrinkOrdinaryLargeProse) {
  const auto words = parseHeadingWords(
      "<p class=\"chapter-title\" style=\"font-size:3em\">CHAPTER</p>"
      "<div role=\"heading\" aria-level=\"2\" style=\"font-size:3em\"><p>ROLE</p></div>"
      "<p class=\"title10\" style=\"font-size:2em\">PROSE</p>"
      "<p>PLAIN</p>");
  EXPECT_FLOAT_EQ(words.at("CHAPTER").block.fontSizeMultiplier, 1.15f);
  EXPECT_FLOAT_EQ(words.at("ROLE").block.fontSizeMultiplier, 1.08f);
  EXPECT_FLOAT_EQ(words.at("PROSE").block.fontSizeMultiplier, 2.0f);
  EXPECT_FLOAT_EQ(words.at("PLAIN").block.fontSizeMultiplier, 1.0f);
}

TEST(CompactHeadingTest, EmptyHeadingTailCannotEnlargeFollowingBodyParagraph) {
  for (const std::string& heading : {
           "<h1>HEAD<br/></h1>", "<h1></h1>",
           "<div class=\"title\"><p>HEAD</p><p></p></div>",
           "<div class=\"title1\"><p>HEAD<br/></p></div>"}) {
    SCOPED_TRACE(heading);
    for (const bool embedded : {false, true}) {
      FontSizeLadder ladder;
      ladder.addRung(1, 100); ladder.addRung(2, 115);
      const auto words = parseHeadingWords(heading + "<p>FIRST</p><p>SECOND</p>", embedded, ladder);
      for (const char* text : {"FIRST", "SECOND"}) {
        ASSERT_EQ(words.count(text), 1u);
        EXPECT_FLOAT_EQ(words.at(text).block.fontSizeMultiplier, 1.0f);
        EXPECT_EQ(words.at(text).block.headingFontId, 0);
        EXPECT_EQ(words.at(text).sizePct, 100);
        EXPECT_EQ(static_cast<uint8_t>(words.at(text).style) & EpdFontFamily::BOLD, 0);
      }
    }
  }
}

TEST(CompactHeadingTest, BlagoeSlovoHeadingBreaksAndEmptyAnchorDoNotChangeBodySize) {
  const auto words = parseHeadingWords(
      "<h1 id=\"calibre_toc_21\" class=\"calibre6\"><a id=\"TOC_id33\" class=\"calibre10\"></a>"
      "<strong class=\"calibre7\">HEADER</strong><br class=\"calibre8\"/>"
      "<br class=\"calibre8\"/></h1>"
      "<div id=\"TOC_id34\" class=\"calibre13\"></div>"
      "<p class=\"paragraph\">FIRST</p><p class=\"paragraph\">SECOND</p>");
  for (const char* text : {"FIRST", "SECOND"}) {
    ASSERT_EQ(words.count(text), 1u);
    EXPECT_FLOAT_EQ(words.at(text).block.fontSizeMultiplier, 1.0f);
    EXPECT_EQ(words.at(text).block.headingFontId, 0);
    EXPECT_EQ(words.at(text).sizePct, 100);
  }
}

}  // namespace
