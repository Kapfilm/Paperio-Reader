#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>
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
}  // namespace textadv_ui::chips
