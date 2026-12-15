#pragma once
#include <cstdint>

// 255 inherits the system default. Explicit values belong only to this book.
#define BOOK_STATUS_BAR_FIELDS(X) \
  X(statusBarFontSize, 1) \
  X(statusBarItemsPosition, 1) \
  X(statusBarChapterPageCount, 1) \
  X(statusBarPrintedPage, 1) \
  X(statusBarBookProgressPercentage, 1) \
  X(statusBarTitle, 2) \
  X(statusBarBattery, 1) \
  X(statusBarClock, 1) \
  X(statusBarBookTitle, 1) \
  X(statusBarSectionTitle, 1) \
  X(statusBarUpperProgressBar, 2) \
  X(statusBarUpperProgressBarThickness, 2) \
  X(statusBarLowerProgressBar, 2) \
  X(statusBarLowerProgressBarThickness, 2) \
  X(statusBarTitlePosition, 6) \
  X(statusBarSectionTitlePosition, 6) \
  X(statusBarBookTitlePosition, 6) \
  X(statusBarChapterPageCountPosition, 6) \
  X(statusBarPrintedPagePosition, 6) \
  X(statusBarBookProgressPercentagePosition, 6) \
  X(statusBarBatteryPosition, 6) \
  X(statusBarClockPosition, 6)

struct BookStatusBarSettings {
#define DECLARE_FIELD(name, maxValue) uint8_t name = 255;
  BOOK_STATUS_BAR_FIELDS(DECLARE_FIELD)
#undef DECLARE_FIELD
  template <typename Defaults> BookStatusBarSettings resolved(const Defaults& defaults) const {
    auto result = *this;
#define RESOLVE_FIELD(name, maxValue) if (result.name > maxValue) result.name = defaults.name;
    BOOK_STATUS_BAR_FIELDS(RESOLVE_FIELD)
#undef RESOLVE_FIELD
    return result;
  }
  template <typename Settings> void applyTo(Settings& settings) const {
#define APPLY_FIELD(name, maxValue) settings.name = name;
    BOOK_STATUS_BAR_FIELDS(APPLY_FIELD)
#undef APPLY_FIELD
  }
  bool operator==(const BookStatusBarSettings&) const = default;
};
