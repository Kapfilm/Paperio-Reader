#include "activities/games/textadv/BoundedBufferedReader.h"
#include <ArduinoJson.h>
#include <gtest/gtest.h>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

namespace {
struct Source {
  std::vector<uint8_t> bytes;
  size_t position = 0;
  size_t calls = 0;
  size_t maxRead = std::numeric_limits<size_t>::max();
  bool fail = false;
  int read(uint8_t* out, size_t count) {
    ++calls;
    if (fail) return -1;
    count = std::min({count, maxRead, bytes.size() - position});
    std::copy_n(bytes.begin() + position, count, out);
    position += count;
    return static_cast<int>(count);
  }
};
Source source(const std::string& text) { return {{text.begin(), text.end()}}; }
struct Unbuffered {
  Source& source;
  size_t remaining;
  int read() {
    if (!remaining) return -1;
    uint8_t c;
    if (source.read(&c, 1) != 1) return -1;
    --remaining;
    return c;
  }
  size_t readBytes(char* out, size_t count) {
    count = std::min(count, remaining);
    const int got = source.read(reinterpret_cast<uint8_t*>(out), count);
    if (got <= 0) return 0;
    remaining -= static_cast<size_t>(got);
    return static_cast<size_t>(got);
  }
};
}

TEST(BoundedBufferedReader, StopsBeforeTheNextPackageSection) {
  auto file = source("abcdSECRET");
  textadv::BoundedBufferedReader reader(file, 4);
  for (char c : std::string("abcd")) EXPECT_EQ(reader.read(), c);
  EXPECT_EQ(reader.read(), -1);
  EXPECT_EQ(reader.remaining(), 0u);
  EXPECT_EQ(file.position, 4u);
  EXPECT_EQ(reader.readCalls(), 1u);
}

TEST(BoundedBufferedReader, ZeroLimitDoesNotTouchSource) {
  auto file = source("SECRET");
  textadv::BoundedBufferedReader reader(file, 0);
  char out[5]{};
  EXPECT_EQ(reader.read(), -1);
  EXPECT_EQ(reader.readBytes(out, sizeof(out)), 0u);
  EXPECT_EQ(file.calls, 0u);
}

TEST(BoundedBufferedReader, ShortReadsAndMixedAccessPreserveAllBytes) {
  auto file = source("0123456789abcdefNEXT");
  file.maxRead = 3;
  textadv::BoundedBufferedReader<Source, 5> reader(file, 16);
  EXPECT_EQ(reader.read(), '0');
  char out[20]{};
  EXPECT_EQ(reader.readBytes(out, 7), 7u);
  EXPECT_EQ(std::string(out, 7), "1234567");
  EXPECT_EQ(reader.read(), '8');
  EXPECT_EQ(reader.readBytes(out, sizeof(out)), 7u);
  EXPECT_EQ(std::string(out, 7), "9abcdef");
  EXPECT_EQ(reader.read(), -1);
  EXPECT_EQ(file.position, 16u);
  EXPECT_EQ(reader.remaining(), 0u);
}

TEST(BoundedBufferedReader, TruncationRetainsMissingByteCountAndDoesNotSpin) {
  auto file = source("abc");
  textadv::BoundedBufferedReader<Source, 2> reader(file, 8);
  char out[8]{};
  EXPECT_EQ(reader.readBytes(out, sizeof(out)), 3u);
  EXPECT_EQ(std::string(out, 3), "abc");
  EXPECT_EQ(reader.remaining(), 5u);
  const auto calls = file.calls;
  EXPECT_EQ(reader.read(), -1);
  EXPECT_EQ(reader.readBytes(out, 2), 0u);
  EXPECT_EQ(file.calls, calls);
}

TEST(BoundedBufferedReader, SourceErrorIsTerminal) {
  auto file = source("abc"); file.fail = true;
  textadv::BoundedBufferedReader reader(file, 3);
  EXPECT_EQ(reader.read(), -1);
  EXPECT_EQ(reader.read(), -1);
  EXPECT_EQ(reader.remaining(), 3u);
  EXPECT_EQ(file.calls, 1u);
}

TEST(BoundedBufferedReader, TruncatedJsonIsRejected) {
  auto file = source("{\"language\":\"ru\",\"strings\":{\"10\":\"hello\"}}");
  textadv::BoundedBufferedReader reader(file, file.bytes.size() - 2);
  JsonDocument document;
  EXPECT_EQ(deserializeJson(document, reader), DeserializationError::IncompleteInput);
  EXPECT_EQ(file.position, file.bytes.size() - 2);
}

TEST(BoundedBufferedReader, InstalledZorkLocaleMatchesUnbufferedParseWithBoundedSdCalls) {
  std::ifstream input(ZORK_BUFFERED_PACKAGE_PATH, std::ios::binary);
  ASSERT_TRUE(input);
  const std::vector<uint8_t> package{std::istreambuf_iterator<char>(input), {}};
  ASSERT_GT(package.size(), 12u);
  const auto word = [&](size_t at) { return uint32_t(package[at]) | uint32_t(package[at + 1]) << 8 |
      uint32_t(package[at + 2]) << 16 | uint32_t(package[at + 3]) << 24; };
  const size_t story = word(4), size = word(8);
  ASSERT_EQ(package.size(), 12u + story + size);
  Source buffered{{package.begin() + 12 + story, package.end()}};
  buffered.bytes.push_back(0xA5);
  Source original = buffered;
  textadv::BoundedBufferedReader reader(buffered, size);
  Unbuffered oldReader{original, size};
  JsonDocument actual, expected;
  ASSERT_FALSE(deserializeJson(actual, reader, DeserializationOption::NestingLimit(10)));
  ASSERT_FALSE(deserializeJson(expected, oldReader, DeserializationOption::NestingLimit(10)));
  std::string actualText, expectedText;
  serializeJson(actual, actualText); serializeJson(expected, expectedText);
  EXPECT_EQ(actualText, expectedText);
  EXPECT_EQ(actual["strings"]["71364"].as<std::string>(), expected["strings"]["71364"].as<std::string>());
  EXPECT_EQ(actual["commands"]["matchbook"].as<std::string>(), "Спичечный коробок");
  EXPECT_LE(buffered.position, size);
  EXPECT_LE(reader.readCalls(), (size + 1023) / 1024);
  EXPECT_GT(original.calls, buffered.calls * 100);
}
