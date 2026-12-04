#pragma once

namespace ReaderIdleRefreshPolicy {
// Classic's grayscale page redraw includes a visible clearing waveform. Keep
// idle status changes for the next user-driven render instead of flashing text.
constexpr bool deferStatusUpdate(bool classic, int displayedPage, int currentPage) {
  return classic && displayedPage >= 0 && displayedPage == currentPage;
}

constexpr bool redrawOnBatteryChange(bool x4, bool classic) {
  return !x4 && !classic;
}
}  // namespace ReaderIdleRefreshPolicy
