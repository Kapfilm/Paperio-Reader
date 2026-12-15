#include "ReaderStatusBarSettings.h"
#include "UITheme.h"

#include <Epub.h>
#include <Fb2.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Txt.h>
#include <Xtc.h>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <memory>
#include <string>

#include "KOReaderDocumentId.h"
#include "MappedInputManager.h"
#include "ReadingStats.h"
#include "RecentBooksStore.h"
#include "components/themes/BaseTheme.h"
#include "components/themes/lyra/Lyra3CoversTheme.h"
#include "components/themes/lyra/LyraCarouselTheme.h"
#include "components/themes/lyra/LyraTheme.h"
#include "components/themes/minimal/MinimalTheme.h"
#include "fontIds.h"
#include "UiFonts.h"
#include "util/BookArchiveUtils.h"
#include "util/BookCacheUtils.h"
#include "util/BookProgressPages.h"
#include "util/StatusBarLayout.h"

namespace {
constexpr int SKIP_PAGE_MS = 700;

uint8_t normalizeProgressBar(const uint8_t progressBar) {
  return progressBar < CrossPointSettings::STATUS_BAR_PROGRESS_BAR_COUNT ? progressBar
                                                                         : CrossPointSettings::HIDE_PROGRESS;
}

uint8_t normalizeProgressBarThickness(const uint8_t thickness) {
  return thickness < CrossPointSettings::STATUS_BAR_PROGRESS_BAR_THICKNESS_COUNT
             ? thickness
             : CrossPointSettings::PROGRESS_BAR_NORMAL;
}

uint8_t normalizeStatusBarItemsPosition(const uint8_t position) {
  return position < CrossPointSettings::STATUS_BAR_ITEMS_POSITION_COUNT ? position
                                                                        : CrossPointSettings::STATUS_BAR_ITEMS_BOTTOM;
}

// Compact "hours/minutes" formatter for progress status lines, e.g. "1h 20m"
// or "45m". Never shows "0m" — a sub-minute estimate rounds up to "1m".
std::string formatEtaShort(uint32_t totalSeconds) {
  const uint32_t h = totalSeconds / 3600;
  const uint32_t m = (totalSeconds % 3600) / 60;
  char buf[16];
  if (h > 0) {
    snprintf(buf, sizeof(buf), "%uh %02um", h, m);
  } else {
    snprintf(buf, sizeof(buf), "%um", m > 0 ? m : 1u);
  }
  return buf;
}

// Pace-based "time to finish" suffix for a book, e.g. "~45m". Empty when the
// book is finished, has no progress data, or has too little history to estimate.
std::string bookEtaSuffix(const RecentBook& book, int progressPercent) {
  if (progressPercent < 0 || progressPercent >= 100) {
    return {};
  }
  const std::string docId = KOReaderDocumentId::calculateFromFilename(book.path);
  const uint32_t etaSeconds =
      READING_STATS.estimateRemainingSeconds(docId, 100.0f - static_cast<float>(progressPercent));
  if (etaSeconds == 0) {
    return {};
  }
  return "~" + formatEtaShort(etaSeconds);
}
}  // namespace

#include <BootHeapProbe.h>

// The singleton's ctor is the only global constructor that executes real code
// (LOG_DBG + make_unique of a theme) — bracket it with static-init heap probes (slots 2/3).
static BootHeapProbe s_probePreTheme(2);
UITheme UITheme::instance;
static BootHeapProbe s_probePostTheme(3);

UITheme::UITheme() {
  auto themeType = static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme);
  setTheme(themeType);
}

void UITheme::reload() {
  auto themeType = static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme);
  setTheme(themeType);
}

void UITheme::setTheme(CrossPointSettings::UI_THEME type) {
  switch (type) {
    case CrossPointSettings::UI_THEME::CLASSIC:
      LOG_DBG("UI", "Using Classic theme");
      currentTheme = std::make_unique<BaseTheme>();
      currentMetrics = &BaseMetrics::values;
      break;
    case CrossPointSettings::UI_THEME::LYRA:
      LOG_DBG("UI", "Using Lyra theme");
      currentTheme = std::make_unique<LyraTheme>();
      currentMetrics = &LyraMetrics::values;
      break;
    case CrossPointSettings::UI_THEME::LYRA_3_COVERS:
      LOG_DBG("UI", "Using Lyra 3 Covers theme");
      currentTheme = std::make_unique<Lyra3CoversTheme>();
      currentMetrics = &Lyra3CoversMetrics::values;
      break;
    case CrossPointSettings::UI_THEME::LYRA_CAROUSEL:
      LOG_DBG("UI", "Using Lyra Carousel theme");
      currentTheme = std::make_unique<LyraCarouselTheme>();
      currentMetrics = &LyraCarouselMetrics::values;
      break;
    case CrossPointSettings::UI_THEME::MINIMAL:
      LOG_DBG("UI", "Using Minimal theme");
      currentTheme = std::make_unique<MinimalTheme>();
      currentMetrics = &MinimalMetrics::values;
      break;
    default:
      LOG_ERR("UI", "Unknown theme %d, falling back to Classic", static_cast<int>(type));
      currentTheme = std::make_unique<BaseTheme>();
      currentMetrics = &BaseMetrics::values;
      break;
  }
  if (SETTINGS.uiTextSize != 0) {
    enlargedMetrics = *currentMetrics;
    enlargedMetrics.listRowHeight = std::max(enlargedMetrics.listRowHeight, 40);
    enlargedMetrics.listWithSubtitleRowHeight = std::max(enlargedMetrics.listWithSubtitleRowHeight, 100);
    enlargedMetrics.statusBarVerticalMargin = std::max(enlargedMetrics.statusBarVerticalMargin, 25);
    currentMetrics = &enlargedMetrics;
  }
}

int UITheme::getNumberOfItemsPerPage(const GfxRenderer& renderer, bool hasHeader, bool hasTabBar, bool hasButtonHints,
                                     bool hasSubtitle) {
  const ThemeMetrics& metrics = UITheme::getInstance().getMetrics();
  const Rect contentRect = getContentRect(renderer, hasButtonHints, /*hasSideHints=*/false);
  int reservedHeight = metrics.topPadding;
  if (hasHeader) {
    reservedHeight += metrics.headerHeight + metrics.verticalSpacing;
  }
  if (hasTabBar) {
    reservedHeight += metrics.tabBarHeight;
  }
  if (hasButtonHints) {
    reservedHeight += metrics.verticalSpacing;
  }
  const int availableHeight = contentRect.height - reservedHeight;
  int rowHeight = hasSubtitle ? metrics.listWithSubtitleRowHeight : metrics.listRowHeight;
  return availableHeight / rowHeight;
}

Rect UITheme::getContentRect(const GfxRenderer& renderer, bool hasBottomHints, bool hasSideHints) {
  const ThemeMetrics& metrics = UITheme::getInstance().getMetrics();
  const int bh = hasBottomHints ? metrics.buttonHintsHeight : 0;
  const int sw = hasSideHints ? metrics.sideButtonHintsWidth : 0;

  int top = 0, right = 0, bottom = 0, left = 0;
  switch (renderer.getOrientation()) {
    case GfxRenderer::Portrait:
      bottom = bh;
      if (gpio.hasEdgeSideButtons() && hasSideHints) {
        left = sw;
        right = sw;
      } else {
        right = sw;
      }
      break;
    case GfxRenderer::PortraitInverted:
      top = bh;
      if (gpio.hasEdgeSideButtons() && hasSideHints) {
        left = sw;
        right = sw;
      } else {
        left = sw;
      }
      break;
    case GfxRenderer::LandscapeClockwise:
      left = bh;
      if (gpio.hasEdgeSideButtons() && hasSideHints) {
        top = sw;
        bottom = sw;
      } else {
        bottom = sw;
      }
      break;
    case GfxRenderer::LandscapeCounterClockwise:
      right = bh;
      if (gpio.hasEdgeSideButtons() && hasSideHints) {
        top = sw;
        bottom = sw;
      } else {
        top = sw;
      }
      break;
  }

  const int w = renderer.getScreenWidth();
  const int h = renderer.getScreenHeight();
  return Rect{left, top, w - left - right, h - top - bottom};
}

std::string UITheme::makeSeparatorTitle(const std::string& title) { return std::string("__") + title; }

std::string UITheme::makeSeparatorTitle(StrId labelId) { return std::string("__") + I18N.get(labelId); }

bool UITheme::isSeparatorTitle(const std::string& title) { return title.rfind("__", 0) == 0; }

std::string UITheme::stripSeparatorTitle(const std::string& title) {
  return isSeparatorTitle(title) ? title.substr(2) : title;
}

std::function<bool(int)> UITheme::makeSelectablePredicate(int total, std::function<std::string(int)> titleGetter) {
  return
      [total, titleGetter](int index) { return index >= 0 && index < total && !isSeparatorTitle(titleGetter(index)); };
}

std::string UITheme::getCoverThumbPath(std::string coverBmpPath, int coverHeight) {
  size_t pos = coverBmpPath.find("[HEIGHT]", 0);
  if (pos != std::string::npos) {
    coverBmpPath.replace(pos, 8, std::to_string(coverHeight));
  }
  return coverBmpPath;
}

std::string UITheme::getCoverThumbPath(std::string coverBmpPath, int width, int height) {
  size_t pos = coverBmpPath.find("[HEIGHT]", 0);
  if (pos != std::string::npos) {
    coverBmpPath.replace(pos, 8, std::to_string(width) + "x" + std::to_string(height));
  }
  return coverBmpPath;
}

int UITheme::getBookProgressPercent(const RecentBook& book) {
  if (book.path.empty()) {
    return -1;
  }

  std::string cachePath;
  int percentByteOffset = 0;  // byte index of the percent field in progress.bin

  if (FsHelpers::hasEpubExtension(book.path) || isFb2OrZipBookPath(book.path)) {
    cachePath = getBookCachePath(book.path);
    percentByteOffset = 6;  // epub: [spineIdx(2), page(2), chapterPageCount(2), percent(1)]
  } else if (FsHelpers::hasXtcExtension(book.path)) {
    cachePath = Xtc(book.path, "/.crosspoint").getCachePath();
    percentByteOffset = 4;  // xtc: [page(4), percent(1)]
  } else if (FsHelpers::hasTxtExtension(book.path) || FsHelpers::hasMarkdownExtension(book.path)) {
    cachePath = Txt(book.path, "/.crosspoint").getCachePath();
    percentByteOffset = 6;  // txt: [page(2), offset(4), percent(1)]
  } else {
    return -1;
  }

  FsFile progressFile;
  if (!Storage.openFileForRead("UIT", cachePath + "/progress.bin", progressFile)) {
    return -1;
  }

  uint8_t data[7];
  const int dataSize = progressFile.read(data, 7);
  progressFile.close();

  if (dataSize < percentByteOffset + 1) {
    return -1;  // old format (or pre-render placeholder) without the percent byte
  }

  int percent = static_cast<int>(data[percentByteOffset]);
  if (percent > 100) percent = 100;
  return percent;
}

bool UITheme::getBookProgressPages(const RecentBook& book, int& currentPage, int& totalPages) {
  currentPage = 0;
  totalPages = 0;
  if (book.path.empty()) return false;

  std::string cachePath;
  using BookProgressPages::Format;
  Format format;
  if (FsHelpers::hasEpubExtension(book.path) || isFb2OrZipBookPath(book.path)) {
    cachePath = getBookCachePath(book.path);
    format = Format::Epub;
  } else if (FsHelpers::hasXtcExtension(book.path)) {
    cachePath = Xtc(book.path, "/.crosspoint").getCachePath();
    format = Format::Xtc;
  } else if (FsHelpers::hasTxtExtension(book.path) || FsHelpers::hasMarkdownExtension(book.path)) {
    cachePath = Txt(book.path, "/.crosspoint").getCachePath();
    format = Format::Text;
  } else {
    return false;
  }

  FsFile file;
  if (!Storage.openFileForRead("UIT", cachePath + "/progress.bin", file)) return false;
  uint8_t data[11] = {0};
  const int size = file.read(data, sizeof(data));
  file.close();

  return BookProgressPages::decode(format, data, size, currentPage, totalPages);
}

void UITheme::drawCoverProgressIndicator(const GfxRenderer& renderer, Rect coverRect, int progressPercent) {
  if (progressPercent <= 0) {
    return;  // unread or no data — no indicator
  }

  if (progressPercent >= 100) {
    // Finished: a folded top-right corner. White backing wedge first so the
    // fold reads over dark art, then the solid black fold on top.
    constexpr int size = 18;
    const int right = coverRect.x + coverRect.width - 2;  // stay inside the 1px cover border
    const int top = coverRect.y + 1;
    for (int i = 0; i <= size; ++i) {
      const int haloW = size - i + 2;
      renderer.fillRect(right - haloW + 1, top + i, haloW, 1, false);
    }
    for (int i = 0; i <= size; ++i) {
      const int w = size - i;
      if (w > 0) {
        renderer.fillRect(right - w + 1, top + i, w, 1, true);
      }
    }
    return;
  }

  // In progress: a bar along the bottom edge, black outline + black fill on a
  // white halo so the empty portion stays visible over dark art.
  constexpr int barH = 5;
  const int barX = coverRect.x + 3;
  const int barW = coverRect.width - 6;
  const int barY = coverRect.y + coverRect.height - barH - 3;
  if (barW < 6) {
    return;
  }
  renderer.fillRect(barX - 1, barY - 1, barW + 2, barH + 2, false);
  renderer.drawRect(barX, barY, barW, barH, true);
  const int fillW = (barW - 2) * progressPercent / 100;
  if (fillW > 0) {
    renderer.fillRect(barX + 1, barY + 1, fillW, barH - 2, true);
  }
}

std::string UITheme::formatBookProgressStatus(const RecentBook& book, int progressPercent) {
  if (progressPercent < 0) {
    return {};
  }
  std::string line = std::to_string(progressPercent) + "%";
  const std::string eta = bookEtaSuffix(book, progressPercent);
  if (!eta.empty()) {
    line += " · " + eta;
  }
  return line;
}

void UITheme::drawCoverProgressBadge(const GfxRenderer& renderer, Rect coverRect, const RecentBook& book,
                                     int progressPercent) {
  if (progressPercent < 0) {
    return;
  }
  // Stacked pill: percent on the first line, pace-based ETA on the second (when
  // available). Two short lines read narrower than one long "62% · ~45m" string.
  const std::string line1 = std::to_string(progressPercent) + "%";
  const std::string line2 = bookEtaSuffix(book, progressPercent);

  constexpr int inset = 6;  // clear the cover's rounded corner + selection ring
  constexpr int padX = 6;
  constexpr int padY = 3;
  constexpr int lineGap = 1;
  const int textH = renderer.getLineHeight(SMALL_FONT_ID);
  const int w1 = renderer.getTextWidth(SMALL_FONT_ID, line1.c_str());
  const int w2 = line2.empty() ? 0 : renderer.getTextWidth(SMALL_FONT_ID, line2.c_str());
  const int lineCount = line2.empty() ? 1 : 2;
  const int badgeW = std::max(w1, w2) + 2 * padX;
  const int badgeH = textH * lineCount + lineGap * (lineCount - 1) + 2 * padY;
  const int badgeX = coverRect.x + coverRect.width - badgeW - inset;
  const int badgeY = coverRect.y + inset;

  // White fill + black frame + black text: self-contained contrast on any cover
  // corner (the white background guarantees the black text stays legible, the
  // frame separates the pill from light artwork).
  renderer.fillRoundedRect(badgeX, badgeY, badgeW, badgeH, 4, Color::White);
  renderer.drawRoundedRect(badgeX, badgeY, badgeW, badgeH, 1, 4, true);
  renderer.drawText(SMALL_FONT_ID, badgeX + (badgeW - w1) / 2, badgeY + padY, line1.c_str(), true);
  if (!line2.empty()) {
    renderer.drawText(SMALL_FONT_ID, badgeX + (badgeW - w2) / 2, badgeY + padY + textH + lineGap, line2.c_str(), true);
  }
}

UIIcon UITheme::getFileIcon(const std::string& filename) {
  if (filename.back() == '/') {
    return Folder;
  }
  if (FsHelpers::hasEpubExtension(filename) || isFb2OrZipBookPath(filename) || FsHelpers::hasXtcExtension(filename)) {
    return Book;
  }
  if (FsHelpers::hasTxtExtension(filename) || FsHelpers::hasMarkdownExtension(filename)) {
    return Text;
  }
  if (FsHelpers::hasBmpExtension(filename) || FsHelpers::hasJpgExtension(filename) ||
      FsHelpers::hasPngExtension(filename)) {
    return Image;
  }
  return File;
}

int UITheme::getProgressBarHeight(const uint8_t progressBar, const uint8_t thickness) {
  const ThemeMetrics& metrics = UITheme::getInstance().getMetrics();
  const uint8_t normalizedProgressBar = normalizeProgressBar(progressBar);
  if (normalizedProgressBar == CrossPointSettings::STATUS_BAR_PROGRESS_BAR::HIDE_PROGRESS) {
    return 0;
  }
  const uint8_t normalizedThickness = normalizeProgressBarThickness(thickness);
  return ((normalizedThickness + 1) * 2) + metrics.progressBarMarginTop;
}

int UITheme::getStatusBarFontId() {
  return reader_status_bar::effective().statusBarFontSize == 1 ? STATUS_LARGE_FONT_ID : SMALL_FONT_ID;
}

bool UITheme::statusBarItemAtTop(const uint8_t overridePosition) {
  return status_bar::itemAtTop(overridePosition, normalizeStatusBarItemsPosition(reader_status_bar::effective().statusBarItemsPosition));
}

bool UITheme::statusBarItemAtLeft(const uint8_t position, const bool defaultLeft) {
  return status_bar::itemAtLeft(position, defaultLeft);
}

bool UITheme::hasStatusBarItemsAtEdge(const bool top, const bool forceStatusItems) {
  const std::array<status_bar::Item, 7> items{{
      {reader_status_bar::effective().statusBarChapterPageCount != 0, reader_status_bar::effective().statusBarChapterPageCountPosition},
      {reader_status_bar::effective().statusBarSectionTitle != 0, reader_status_bar::effective().statusBarSectionTitlePosition},
      {reader_status_bar::effective().statusBarBookTitle != 0, reader_status_bar::effective().statusBarBookTitlePosition},
      {reader_status_bar::effective().statusBarBookProgressPercentage != 0, reader_status_bar::effective().statusBarBookProgressPercentagePosition},
      {forceStatusItems || reader_status_bar::effective().statusBarTitle != CrossPointSettings::HIDE_TITLE, reader_status_bar::effective().statusBarTitlePosition},
      {reader_status_bar::effective().statusBarBattery != 0, reader_status_bar::effective().statusBarBatteryPosition},
      {SETTINGS.useClock && reader_status_bar::effective().statusBarClock, reader_status_bar::effective().statusBarClockPosition},
  }};
  return status_bar::hasItemsAtEdge(items, top, normalizeStatusBarItemsPosition(reader_status_bar::effective().statusBarItemsPosition));
}

int UITheme::getStatusBarItemsHeight() {
  const auto& metrics = UITheme::getInstance().getMetrics();
  // Reserve ink height and a small clearance, rather than two large padding bands.
  return std::max(metrics.statusBarVerticalMargin + 5, reader_status_bar::effective().statusBarFontSize == 1 ? 27 : 26);
}

int UITheme::getStatusBarItemsHeightForEdge(const bool top, const bool forceStatusItems) {
  const bool bookHere = reader_status_bar::effective().statusBarBookTitle && statusBarItemAtTop(reader_status_bar::effective().statusBarBookTitlePosition) == top;
  const bool chapterHere = (forceStatusItems || reader_status_bar::effective().statusBarTitle != CrossPointSettings::HIDE_TITLE) &&
                          statusBarItemAtTop(reader_status_bar::effective().statusBarTitlePosition) == top;
  const int lineHeight = reader_status_bar::effective().statusBarFontSize == 1 ? 23 :
      UITheme::getInstance().getMetrics().statusBarVerticalMargin >= 25 ? 25 : 23;
  const bool headingHere = reader_status_bar::effective().statusBarSectionTitle && statusBarItemAtTop(reader_status_bar::effective().statusBarSectionTitlePosition) == top;
  const int titleRows = int(bookHere) + int(chapterHere) + int(headingHere);
  return getStatusBarItemsHeight() + std::max(0, titleRows - 1) * lineHeight;
}

int UITheme::getStatusBarTopInset() { return 3; }

int UITheme::getStatusBarTopHeight(const bool forceStatusItems) {
  const int itemsHeight = hasStatusBarItemsAtEdge(true, forceStatusItems) ? getStatusBarItemsHeightForEdge(true, forceStatusItems) : 0;
  const int band = getProgressBarHeight(reader_status_bar::effective().statusBarUpperProgressBar,
                                      reader_status_bar::effective().statusBarUpperProgressBarThickness) + itemsHeight;
  return band > 0 ? band + getStatusBarTopInset() : 0;
}

int UITheme::getStatusBarBottomHeight(const bool forceStatusItems) {
  const int itemsHeight = hasStatusBarItemsAtEdge(false, forceStatusItems) ? getStatusBarItemsHeightForEdge(false, forceStatusItems) : 0;
  const int band = getProgressBarHeight(reader_status_bar::effective().statusBarLowerProgressBar,
                                      reader_status_bar::effective().statusBarLowerProgressBarThickness) + itemsHeight;
  return band > 0 ? band + getStatusBarBottomInset() : 0;
}

int UITheme::getStatusBarBottomInset() {
  // Additional clearance above the Classic's lower bezel, on top of the renderer's margin.
  return gpio.deviceIsX4Classic() ? 4 : 0;
}

int UITheme::getStatusBarHeight(const bool forceStatusItems) {
  return getStatusBarTopHeight(forceStatusItems) + getStatusBarBottomHeight(forceStatusItems);
}
