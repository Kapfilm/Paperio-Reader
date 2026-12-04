#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace textadv_ui {
struct ReplyTranscriptLayout {
  std::vector<std::string> lines;
  size_t replyLine = 0;
};

// Wrap the visible history and locate the reply in the SAME pass. Counting a
// separately wrapped prefix can disagree on CRLFs, empty lines and trimming.
template<class WrapParagraph>
ReplyTranscriptLayout wrapReplyTranscript(const std::string& transcript, size_t replyStart,
                                         WrapParagraph&& wrapParagraph) {
  ReplyTranscriptLayout result;
  size_t anchor = std::min(replyStart, transcript.size());
  while (anchor < transcript.size() && (transcript[anchor] == '\r' || transcript[anchor] == '\n')) ++anchor;
  bool found = false;
  size_t at = 0;
  while (at <= transcript.size()) {
    auto end = transcript.find('\n', at);
    if (end == std::string::npos) end = transcript.size();
    auto paragraph = transcript.substr(at, end - at);
    if (!paragraph.empty() && paragraph.back() == '\r') paragraph.pop_back();
    if (!found && anchor <= end) {
      result.replyLine = result.lines.size();
      found = true;
    }
    if (paragraph.empty()) result.lines.emplace_back();
    else {
      auto wrapped = wrapParagraph(paragraph);
      if (wrapped.empty()) result.lines.emplace_back();
      else result.lines.insert(result.lines.end(), wrapped.begin(), wrapped.end());
    }
    if (end == transcript.size()) break;
    at = end + 1;
  }
  result.replyLine = std::min(result.replyLine, result.lines.size() - 1);
  return result;
}

// Shift the page grid so that the current reply starts at the top. The leading
// history page may be shorter; every line still belongs to exactly one page.
class ReplyPagination {
 public:
  ReplyPagination(size_t totalLines, size_t linesPerPage, size_t replyLine)
      : total_(std::max(size_t{1}, totalLines)), count_(std::max(size_t{1}, linesPerPage)),
        offset_(std::min(replyLine, total_ - 1) % count_) {}

  size_t pageCount() const {
    const size_t remaining = total_ - offset_;
    return (offset_ ? 1 : 0) + remaining / count_ + (remaining % count_ ? 1 : 0);
  }
  size_t pageForLine(size_t line) const {
    line = std::min(line, total_ - 1);
    if (offset_ && line < offset_) return 0;
    return (offset_ ? 1 : 0) + (line - offset_) / count_;
  }
  size_t firstLine(size_t page) const {
    page = std::min(page, pageCount() - 1);
    if (offset_ && page == 0) return 0;
    return offset_ + (page - (offset_ ? 1 : 0)) * count_;
  }
  size_t endLine(size_t page) const {
    page = std::min(page, pageCount() - 1);
    if (offset_ && page == 0) return offset_;
    const size_t first = firstLine(page);
    return first + std::min(count_, total_ - first);
  }

 private:
  size_t total_, count_, offset_;
};
}  // namespace textadv_ui
