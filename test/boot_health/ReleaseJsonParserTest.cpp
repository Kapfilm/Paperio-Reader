#include <ReleaseJsonParser.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <string_view>

namespace {
void feedByteByByte(ReleaseJsonParser& parser, std::string_view json) {
  for (const char byte : json) parser.feed(&byte, 1);
}

TEST(ReleaseJsonParserTest, StreamsDigestFromFirmwareAsset) {
  ReleaseJsonParser parser("firmware.bin");
  feedByteByByte(parser, R"([{"tag_name":"2.3.0","assets":[
    {"name":"firmware.bin","size":5082560,
     "digest":"sha256:8bc9cd17e18fd6c30a6e06f246fb0e2274b9f9741f358aca7697212f5017a105",
     "browser_download_url":"https://example.com/firmware.bin"},
    {"name":"partitions.bin","size":3072,"digest":"sha256:other"}]}])");
  ASSERT_TRUE(parser.foundTag());
  ASSERT_TRUE(parser.foundFirmware());
  EXPECT_STREQ(parser.getTagName(), "2.3.0");
  EXPECT_EQ(parser.getFirmwareSize(), 5082560u);
  EXPECT_STREQ(parser.getFirmwareDigest(),
               "sha256:8bc9cd17e18fd6c30a6e06f246fb0e2274b9f9741f358aca7697212f5017a105");
}

TEST(ReleaseJsonParserTest, MissingDigestAndMalformedDigestAreDistinguishable) {
  ReleaseJsonParser parser("firmware.bin");
  feedByteByByte(parser, R"({"tag_name":"1.0.0","assets":[
    {"name":"firmware.bin","size":100,"digest":"sha256:short"}]})");
  ASSERT_TRUE(parser.foundFirmware());
  EXPECT_NE(parser.getFirmwareDigest()[0], '\0');

  parser.reset();
  feedByteByByte(parser, R"({"tag_name":"1.0.0","assets":[
    {"name":"other","digest":"sha256:short"},{"name":"firmware.bin","size":100,"digest":null}]})");
  ASSERT_TRUE(parser.foundFirmware());
  EXPECT_STREQ(parser.getFirmwareDigest(), "");
}
}  // namespace

TEST(ReleaseJsonParserTest, SelectsOnlyTheRequestedDeviceAsset) {
  constexpr std::string_view release = R"({"tag_name":"2.3.2","assets":[
    {"name":"firmware.bin","browser_download_url":"https://example.org/legacy","size":100},
    {"name":"firmware-x4.bin","browser_download_url":"https://example.org/x4","size":104},
    {"name":"firmware-x4c.bin","browser_download_url":"https://example.org/old-classic","size":105},
    {"name":"firmware-x4-classic.bin","browser_download_url":"https://example.org/classic","size":106},
    {"name":"firmware-x3.bin","browser_download_url":"https://example.org/x3","size":103}
  ]})";

  ReleaseJsonParser x3("firmware-x3.bin");
  ReleaseJsonParser x4("firmware-x4.bin");
  ReleaseJsonParser classic("firmware-x4-classic.bin");
  ReleaseJsonParser missing("firmware-other.bin");
  for (auto* parser : {&x3, &x4, &classic, &missing}) {
    feedByteByByte(*parser, release);
    EXPECT_STREQ(parser->getTagName(), "2.3.2");
  }
  EXPECT_STREQ(x3.getFirmwareUrl(), "https://example.org/x3");
  EXPECT_STREQ(x4.getFirmwareUrl(), "https://example.org/x4");
  EXPECT_STREQ(classic.getFirmwareUrl(), "https://example.org/classic");
  EXPECT_EQ(x3.getFirmwareSize(), 103u);
  EXPECT_EQ(x4.getFirmwareSize(), 104u);
  EXPECT_EQ(classic.getFirmwareSize(), 106u);
  EXPECT_FALSE(missing.foundFirmware());
}

TEST(ReleaseJsonParserTest, ClassicStableSelectsItsOwnReleaseWithoutChangingOtherModels) {
  constexpr std::string_view releases=R"([
    {"tag_name":"2.3.6","prerelease":false,"assets":[{"name":"firmware-x4.bin","size":106,"browser_download_url":"https://example.org/2.3.6/x4"}]},
    {"tag_name":"2.3.5","prerelease":false,"assets":[{"name":"firmware-x4-classic.bin","size":105,"browser_download_url":"https://example.org/2.3.5/classic"}]},
    {"tag_name":"2.3.4","assets":[{"name":"firmware-x4-classic.bin","size":104,"browser_download_url":"https://example.org/2.3.4/classic"},{"name":"firmware-x3.bin","size":103,"browser_download_url":"https://example.org/2.3.4/x3"}]}
  ])";
  ReleaseJsonParser classic("firmware-x4-classic.bin",true);
  feedByteByByte(classic,releases);
  ASSERT_TRUE(classic.foundFirmware());EXPECT_STREQ(classic.getTagName(),"2.3.5");
  EXPECT_STREQ(classic.getFirmwareUrl(),"https://example.org/2.3.5/classic");EXPECT_EQ(classic.getFirmwareSize(),105u);
  ReleaseJsonParser x3("firmware-x3.bin");feedByteByByte(x3,releases);
  ASSERT_TRUE(x3.foundFirmware());EXPECT_STREQ(x3.getTagName(),"2.3.4");
  EXPECT_STREQ(x3.getFirmwareUrl(),"https://example.org/2.3.4/x3");
}

TEST(ReleaseJsonParserTest, ClassicStableWaitsForEligibilityFlagsAfterAssets) {
  constexpr std::string_view releases=R"([
    {"tag_name":"2.4.0","assets":[{"name":"firmware-x4-classic.bin","size":100,"browser_download_url":"https://example.org/draft"}],"draft":true},
    {"assets":[{"name":"firmware-x4-classic.bin","size":100,"browser_download_url":"https://example.org/beta"}],"tag_name":"2.3.6-rc.1","prerelease":true},
    {"tag_name":"2.3.6-rc.2","prerelease":false,"assets":[{"name":"firmware-x4-classic.bin","size":100,"browser_download_url":"https://example.org/mislabeled-beta"}]},
    {"assets":[{"name":"firmware-x4-classic.bin","size":105,"browser_download_url":"https://example.org/stable"}],"prerelease":false,"draft":false,"tag_name":"2.3.5"}
  ])";
  ReleaseJsonParser parser("firmware-x4-classic.bin",true);feedByteByByte(parser,releases);
  ASSERT_TRUE(parser.foundFirmware());EXPECT_STREQ(parser.getTagName(),"2.3.5");
  EXPECT_STREQ(parser.getFirmwareUrl(),"https://example.org/stable");
}

TEST(ReleaseJsonParserTest, SelectedReleaseIsPinnedWhenAnEntireListArrivesInOneChunk) {
  constexpr std::string_view releases=R"([
    {"tag_name":"2.3.5","assets":[{"name":"firmware-x4-classic.bin","size":105,"browser_download_url":"https://example.org/new","digest":"sha256:1111111111111111111111111111111111111111111111111111111111111111"}]},
    {"tag_name":"2.3.4","assets":[{"name":"firmware-x4-classic.bin","size":104,"browser_download_url":"https://example.org/old","digest":"sha256:2222222222222222222222222222222222222222222222222222222222222222"}]}
  ])";
  for(size_t chunk=1;chunk<=releases.size();chunk+=17){
    ReleaseJsonParser parser("firmware-x4-classic.bin",true);
    for(size_t at=0;at<releases.size();at+=chunk)parser.feed(releases.data()+at,std::min(chunk,releases.size()-at));
    ASSERT_TRUE(parser.foundFirmware());EXPECT_STREQ(parser.getTagName(),"2.3.5");EXPECT_EQ(parser.getFirmwareSize(),105u);
    EXPECT_STREQ(parser.getFirmwareUrl(),"https://example.org/new");
    EXPECT_STREQ(parser.getFirmwareDigest(),"sha256:1111111111111111111111111111111111111111111111111111111111111111");
  }
  ReleaseJsonParser parser("firmware-x4-classic.bin",true);parser.feed(releases.data(),releases.size());
  EXPECT_STREQ(parser.getTagName(),"2.3.5");EXPECT_STREQ(parser.getFirmwareUrl(),"https://example.org/new");
}

TEST(ReleaseJsonParserTest, TagsAndAssetsFromDifferentReleasesCannotBeCombined) {
  constexpr std::string_view releases=R"([
    {"tag_name":"9.0.0","assets":[{"name":"firmware-x4.bin","size":900}]},
    {"assets":[{"name":"firmware-x4-classic.bin","size":888,"browser_download_url":"https://example.org/no-tag"}]},
    {"tag_name":"2.3.5","assets":[{"name":"firmware-x4-classic.bin","size":105,"browser_download_url":"https://example.org/correct"}]}
  ])";
  ReleaseJsonParser parser("firmware-x4-classic.bin",true);feedByteByByte(parser,releases);
  ASSERT_TRUE(parser.foundFirmware());EXPECT_STREQ(parser.getTagName(),"2.3.5");EXPECT_EQ(parser.getFirmwareSize(),105u);
  EXPECT_STREQ(parser.getFirmwareUrl(),"https://example.org/correct");
}

TEST(ReleaseJsonParserTest, StrictStableSelectionIsNotReadyBeforeTheReleaseEnds) {
  ReleaseJsonParser parser("firmware-x4-classic.bin",true);
  constexpr std::string_view prefix=R"({"tag_name":"2.3.5","assets":[{"name":"firmware-x4-classic.bin","size":105,"browser_download_url":"https://example.org/classic"}])";
  feedByteByByte(parser,prefix);EXPECT_FALSE(parser.foundFirmware());
  feedByteByByte(parser,R"(,"prerelease":true})");EXPECT_FALSE(parser.foundFirmware());
  parser.reset();feedByteByByte(parser,prefix);feedByteByByte(parser,R"(,"prerelease":false})");
  EXPECT_TRUE(parser.foundFirmware());EXPECT_STREQ(parser.getTagName(),"2.3.5");
}

TEST(ReleaseJsonParserTest, LegacyLatestAndBetaPathsRetainEarlyAssetReadiness) {
  constexpr std::string_view prefix=R"({"tag_name":"2.3.4","assets":[{"name":"firmware-x4.bin","size":104,"browser_download_url":"https://example.org/x4"})";
  ReleaseJsonParser parser("firmware-x4.bin");feedByteByByte(parser,prefix);
  ASSERT_TRUE(parser.foundTag());ASSERT_TRUE(parser.foundFirmware());EXPECT_STREQ(parser.getTagName(),"2.3.4");
  constexpr std::string_view beta=R"([{"tag_name":"2.3.6-rc.1","prerelease":true,"assets":[{"name":"firmware-x4-classic.bin","size":106,"browser_download_url":"https://example.org/beta"}]}])";
  ReleaseJsonParser classic("firmware-x4-classic.bin");feedByteByByte(classic,beta);
  EXPECT_TRUE(classic.foundFirmware());EXPECT_STREQ(classic.getTagName(),"2.3.6-rc.1");
}

TEST(ReleaseJsonParserTest, ClassicOnlyReleaseDoesNotLookLikeAnX3OrX4Update) {
  constexpr std::string_view release=R"({"tag_name":"2.3.5","assets":[{"name":"firmware-x4-classic.bin","size":105,"browser_download_url":"https://example.org/classic"}]})";
  for(const char* name:{"firmware-x3.bin","firmware-x4.bin"}){
    ReleaseJsonParser parser(name);feedByteByByte(parser,release);
    EXPECT_TRUE(parser.foundTag());EXPECT_FALSE(parser.foundFirmware());
  }
}
