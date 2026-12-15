#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace textadv_ui::chips {
struct Box {
  int x = 0, y = 0, width = 0, height = 0;
  bool truncated = false;
};
struct Layout {
  std::vector<Box> boxes;
  int rows = 0;
  int requiredHeight = 0;
  bool fits = true;
  bool labelsFit = true;
};

// Greedy reading order: left to right, then the next row. Coordinates are
// relative to the available area. No item is dropped to make the result fit.
// The caller can retry a smaller font when fits/labelsFit is false.
// maxChipWidth optionally caps dense cards; when truncated is true, the UI
// should show the selected label in full outside the dense grid.
inline Layout layout(int width, int height, const std::vector<int>& textWidths,
                     int textHeight, int paddingX = 8, int paddingY = 4, int gap = 6,
                     int maxChipWidth = 0) {
  Layout result;
  if (textWidths.empty()) return result;
  result.boxes.reserve(textWidths.size());
  if (width <= 0 || height < 0 || textHeight <= 0) {
    result.boxes.resize(textWidths.size());
    for (auto& box : result.boxes) box.truncated = true;
    result.fits = result.labelsFit = false;
    return result;
  }
  const int64_t px = std::max(0, paddingX), py = std::max(0, paddingY);
  const int64_t spacing = std::max(0, gap);
  const int cap = maxChipWidth > 0 ? std::min(width, maxChipWidth) : width;
  const int64_t rowHeight = std::min<int64_t>(std::numeric_limits<int>::max(), int64_t(textHeight) + py * 2);
  int64_t x = 0, y = 0;
  result.rows = 1;
  for (int measured : textWidths) {
    const int64_t natural = std::max(0, measured) + px * 2;
    const int boxWidth = static_cast<int>(std::min<int64_t>(cap, natural));
    const bool truncated = natural > boxWidth;
    if (x && x + boxWidth > width) {
      x = 0;
      y += rowHeight + spacing;
      ++result.rows;
    }
    result.boxes.push_back({static_cast<int>(x),
                            static_cast<int>(std::min<int64_t>(y, std::numeric_limits<int>::max())),
                            boxWidth, static_cast<int>(rowHeight), truncated});
    result.labelsFit = result.labelsFit && !truncated;
    x += boxWidth + spacing;
  }
  const int64_t required = y + rowHeight;
  result.requiredHeight = static_cast<int>(std::min<int64_t>(required, std::numeric_limits<int>::max()));
  result.fits = required <= height;
  return result;
}

// Repeat the controls, reserve a next-page card, and keep every item in
// reading order. A single item is retained even on impossibly small screens.
template<class Item, class Fits>
std::vector<std::vector<Item>> paginate(const std::vector<Item>& items, size_t controlsCount,
                                      const Item& nextPage, Fits fits) {
  controlsCount = std::min(controlsCount, items.size());
  const std::vector<Item> controls(items.begin(), items.begin() + controlsCount);
  std::vector<std::vector<Item>> pages;
  auto current = controls;
  for (size_t i = controlsCount; i < items.size(); ++i) {
    auto trial = current;
    trial.push_back(items[i]); trial.insert(trial.begin() + controlsCount, nextPage);
    if (current.size() > controlsCount && !fits(trial)) {
      pages.push_back(std::move(current)); current = controls;
    }
    current.push_back(items[i]);
  }
  pages.push_back(std::move(current));
  return pages;
}

struct FontMetrics {
  int id = 0, lineHeight = 0;
  std::vector<int> widths;
};
struct MultilineFontMetrics {
  int id = 0, lineHeight = 0;
  std::vector<std::vector<int>> lineWidths;
};
template<class Measure> std::vector<std::string> wrapLabel(const std::string& text, int width, Measure measure) {
  std::vector<std::string> result;
  std::string line;
  for (size_t at = 0; at < text.size();) {
    while (at < text.size() && text[at] == ' ') ++at;
    if (at == text.size()) break;
    const auto end = text.find(' ', at);
    const auto word = text.substr(at, end == std::string::npos ? end : end - at);
    const auto next = line.empty() ? word : line + " " + word;
    if (!line.empty() && measure(next) > width) { result.push_back(line); line = word; }
    else line = next;
    if (end == std::string::npos) break;
    at = end + 1;
  }
  if (!line.empty() || result.empty()) result.push_back(line);
  return result;
}

// A long object name can occupy several text lines without forcing every
// other card to use the smallest face. Each card remains a single choice.
inline Layout multilineLayout(int width, int height, const std::vector<std::vector<int>>& lines,
                              int textHeight, int paddingX = 7, int paddingY = 3, int gap = 5) {
  Layout result;
  if (lines.empty()) return result;
  if (width <= 0 || height < 0 || textHeight <= 0) {
    result.fits = result.labelsFit = false;
    result.boxes.resize(lines.size());
    return result;
  }
  const int64_t px = std::max(0, paddingX), py = std::max(0, paddingY), spacing = std::max(0, gap);
  int64_t x = 0, y = 0, rowHeight = 0;
  result.rows = 1;
  const auto bounded = [](int64_t value) { return int(std::min<int64_t>(value, std::numeric_limits<int>::max())); };
  for (const auto& text : lines) {
    const int longest = text.empty() ? 0 : std::max(0, *std::max_element(text.begin(), text.end()));
    const int64_t natural = longest + 2 * px;
    const int cardWidth = bounded(std::min<int64_t>(width, natural));
    const int64_t naturalHeight = int64_t(std::max<size_t>(1, text.size())) * textHeight + 2 * py;
    const int cardHeight = bounded(naturalHeight);
    if (x && x + cardWidth > width) { x = 0; y += rowHeight + spacing; rowHeight = 0; ++result.rows; }
    const bool truncated = natural > width || naturalHeight > std::numeric_limits<int>::max();
    result.boxes.push_back({bounded(x), bounded(y), cardWidth, cardHeight, truncated});
    result.labelsFit = result.labelsFit && !truncated;
    rowHeight = std::max<int64_t>(rowHeight, cardHeight);
    x += cardWidth + spacing;
  }
  result.requiredHeight = bounded(y + rowHeight);
  result.fits = y + rowHeight <= height;
  return result;
}
struct Fit {
  bool found = false;
  int font = 0, paddingX = 7, paddingY = 3, gap = 5;
  Layout cards;
};

// Pass fonts in descending visual size. Prefer a readable face with tighter
// spacing to a smaller face with generous margins. A successful fit never
// truncates a label or drops a choice; the caller retains its dense fallback
// when no full-label arrangement can fit the available area.
inline Fit fitLargest(int width, int height, const std::vector<FontMetrics>& fonts) {
  constexpr int spacing[][3] = {{7, 3, 5}, {4, 2, 3}, {3, 1, 2}};
  for (const auto& font : fonts) {
    for (const auto& values : spacing) {
      auto cards = layout(width, height, font.widths, font.lineHeight,
                          values[0], values[1], values[2]);
      if (!cards.fits || !cards.labelsFit) continue;
      Fit result;
      result.found = true;
      result.font = font.id;
      result.paddingX = values[0];
      result.paddingY = values[1];
      result.gap = values[2];
      result.cards = std::move(cards);
      return result;
    }
  }
  return {};
}
inline Fit fitLargestMultiline(int width, int height, const std::vector<MultilineFontMetrics>& fonts) {
  constexpr int spacing[][3] = {{7, 3, 5}, {4, 2, 3}, {3, 1, 2}};
  for (const auto& font : fonts) for (const auto& values : spacing) {
    auto cards = multilineLayout(width, height, font.lineWidths, font.lineHeight, values[0], values[1], values[2]);
    if (!cards.fits || !cards.labelsFit) continue;
    Fit result;
    result.found = true; result.font = font.id;
    result.paddingX = values[0]; result.paddingY = values[1]; result.gap = values[2];
    result.cards = std::move(cards);
    return result;
  }
  return {};
}
}  // namespace textadv_ui::chips
