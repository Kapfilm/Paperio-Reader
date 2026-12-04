#include <gtest/gtest.h>
#include "activities/games/textadv/ReplyPagination.h"

namespace {
auto wrap(size_t characters) {
  return [characters](const std::string& text) {
    std::vector<std::string> lines;
    size_t begin = 0, units = 0;
    for (size_t at = 0; at < text.size();) {
      if (units == characters) { lines.push_back(text.substr(begin, at - begin)); begin = at; units = 0; }
      ++at;
      while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xc0) == 0x80) ++at;
      ++units;
    }
    lines.push_back(text.substr(begin));
    return lines;
  };
}
}

TEST(ReplyPagination, EveryReplyStartsAtTheTopForAllPageSizesAndHistoryPositions) {
  for (size_t total : {size_t{1}, size_t{2}, size_t{7}, size_t{23}, size_t{64}, size_t{131}}) {
    for (size_t count : {size_t{1}, size_t{2}, size_t{3}, size_t{8}, size_t{17}, size_t{21}, size_t{25}}) {
      for (size_t anchor = 0; anchor < total; ++anchor) {
        const textadv_ui::ReplyPagination pages(total, count, anchor);
        EXPECT_EQ(pages.firstLine(pages.pageForLine(anchor)), anchor);
        size_t next = 0;
        for (size_t page = 0; page < pages.pageCount(); ++page) {
          EXPECT_EQ(pages.firstLine(page), next);
          EXPECT_GT(pages.endLine(page), next);
          EXPECT_LE(pages.endLine(page) - next, count);
          for (size_t line = next; line < pages.endLine(page); ++line) EXPECT_EQ(pages.pageForLine(line), page);
          next = pages.endLine(page);
        }
        EXPECT_EQ(next, total);
      }
    }
  }
}

TEST(ReplyPagination, LeadingPartialHistoryPageHasNoOverlapOrMissingLines) {
  const textadv_ui::ReplyPagination pages(38, 10, 23);
  ASSERT_EQ(pages.pageCount(), 5u);
  EXPECT_EQ(pages.firstLine(0), 0u); EXPECT_EQ(pages.endLine(0), 3u);
  EXPECT_EQ(pages.firstLine(1), 3u); EXPECT_EQ(pages.endLine(1), 13u);
  EXPECT_EQ(pages.firstLine(2), 13u); EXPECT_EQ(pages.endLine(2), 23u);
  EXPECT_EQ(pages.firstLine(3), 23u); EXPECT_EQ(pages.endLine(3), 33u);
  EXPECT_EQ(pages.firstLine(4), 33u); EXPECT_EQ(pages.endLine(4), 38u);
  EXPECT_EQ(pages.firstLine(999), 33u);
}

TEST(ReplyPagination, EmptyAndOutOfRangeValuesHaveASafeSinglePage) {
  const textadv_ui::ReplyPagination pages(0, 0, 999);
  EXPECT_EQ(pages.pageCount(), 1u); EXPECT_EQ(pages.firstLine(999), 0u);
  EXPECT_EQ(pages.endLine(999), 1u); EXPECT_EQ(pages.pageForLine(999), 0u);
}

TEST(ReplyPagination, WrapPreservesEmptyParagraphsAndCrLfButAnchorsTheCommand) {
  const std::string old = "История.\r\n\r\n";
  const std::string transcript = old + "\r\n> Осмотреть\r\nНачало ответа.\r\n\r\nКонец.\r\n";
  const auto layout = textadv_ui::wrapReplyTranscript(transcript, old.size(), wrap(100));
  ASSERT_EQ(layout.lines.size(), 8u);
  EXPECT_EQ(layout.lines[0], "История."); EXPECT_TRUE(layout.lines[1].empty());
  EXPECT_TRUE(layout.lines[2].empty()); EXPECT_EQ(layout.replyLine, 3u);
  EXPECT_EQ(layout.lines[layout.replyLine], "> Осмотреть");
  EXPECT_EQ(layout.lines[4], "Начало ответа."); EXPECT_TRUE(layout.lines[5].empty());
  EXPECT_EQ(layout.lines[6], "Конец."); EXPECT_TRUE(layout.lines[7].empty());
}

TEST(ReplyPagination, EmptyTranscriptAndEndAnchorStayWithinWrappedLines) {
  const auto empty = textadv_ui::wrapReplyTranscript("", 99, wrap(20));
  ASSERT_EQ(empty.lines.size(), 1u); EXPECT_EQ(empty.replyLine, 0u);
  const auto trailing = textadv_ui::wrapReplyTranscript("Ответ.\n", 999, wrap(20));
  ASSERT_EQ(trailing.lines.size(), 2u); EXPECT_EQ(trailing.replyLine, 1u);
}

TEST(ReplyPagination, ReanchorAfterBusyRenderAndHistoryTrimOpensLongReplyAtItsBeginning) {
  constexpr size_t limit = 24000;
  std::string transcript;
  for (int i = 0; i < 7900; ++i) transcript += "а\n";
  size_t replyStart = transcript.size();
  transcript += "\n> Осмотреть\n";
  const auto interim = textadv_ui::wrapReplyTranscript(transcript, replyStart, wrap(18));
  const size_t oldPage = textadv_ui::ReplyPagination(interim.lines.size(), 20, interim.replyLine).pageForLine(interim.replyLine);
  transcript += "Начало ответа.\n";
  for (int i = 0; i < 120; ++i) transcript += "Продолжение ответа. ";
  transcript += "\nКонец ответа.\n";
  ASSERT_GT(transcript.size(), limit);
  size_t erase = transcript.size() - limit;
  const auto newline = transcript.find('\n', erase);
  if (newline != std::string::npos) erase = newline + 1;
  transcript.erase(0, erase);
  replyStart = replyStart > erase ? replyStart - erase : 0;
  const auto completed = textadv_ui::wrapReplyTranscript(transcript, replyStart, wrap(18));
  const textadv_ui::ReplyPagination pages(completed.lines.size(), 20, completed.replyLine);
  ASSERT_GE(oldPage, pages.pageCount());  // old numeric page would clamp to the END
  const auto first = pages.firstLine(pages.pageForLine(completed.replyLine));
  ASSERT_EQ(first, completed.replyLine);
  EXPECT_EQ(completed.lines[first], "> Осмотреть");
  EXPECT_EQ(completed.lines[first + 1], "Начало ответа.");
  EXPECT_LT(first + 20, completed.lines.size());
}

TEST(ReplyPagination, RussianWrappingChangesLayoutWithoutLosingTheReplyAnchor) {
  const std::string history = "Очень длинное старое описание комнаты.\n\n";
  const std::string text = history + "> Взять меч\nНовый ответ продолжается на нескольких строках.\n";
  for (size_t width : {size_t{8}, size_t{13}, size_t{24}, size_t{50}}) {
    const auto layout = textadv_ui::wrapReplyTranscript(text, history.size(), wrap(width));
    const textadv_ui::ReplyPagination pages(layout.lines.size(), 3, layout.replyLine);
    EXPECT_EQ(pages.firstLine(pages.pageForLine(layout.replyLine)), layout.replyLine);
    EXPECT_EQ(layout.lines[layout.replyLine].substr(0, 2), "> ");
  }
}
