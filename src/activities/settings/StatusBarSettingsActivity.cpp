#include "StatusBarSettingsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "CrossPointSettings.h"
#include "ReaderStatusBarSettings.h"
#include "RecentBooksStore.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
const StrId progressBarNames[] = {StrId::STR_BOOK, StrId::STR_CHAPTER, StrId::STR_HIDE};
const StrId progressBarThicknessNames[] = {StrId::STR_PROGRESS_BAR_THIN, StrId::STR_PROGRESS_BAR_MEDIUM,
                                           StrId::STR_PROGRESS_BAR_THICK};
const StrId itemPositionNames[] = {StrId::STR_TOP, StrId::STR_BOTTOM, StrId::STR_HIDE};
const StrId fontSizeNames[] = {StrId::STR_NORMAL, StrId::STR_LARGE};

// One menu row. Location rows combine their visibility and position settings into
// Top / Bottom / Hide. Other rows cycle their ordinary enum values.
//
// The whole menu is this single table. Adding, removing, or reordering a row is a one-line edit here —
// there is no parallel index bookkeeping to keep in sync. Rows with `requiresClock` are skipped when
// the clock feature is off, so the visible list compacts without any index remapping.
struct StatusBarItem {
  StrId label;
  uint8_t BookStatusBarSettings::* field;
  uint8_t valueCount;
  uint8_t defaultValue;     // value to reset to if the stored one is out of range
  const StrId* valueNames;  // nullptr → boolean Show/Hide toggle
  bool requiresClock;
  uint8_t BookStatusBarSettings::* positionField = nullptr;
};

template <size_t N>
constexpr StatusBarItem enumItem(StrId label, uint8_t BookStatusBarSettings::* field, const StrId (&names)[N],
                                 uint8_t defaultValue) {
  return {label, field, static_cast<uint8_t>(N), defaultValue, names, false};
}
bool isCenteredItem(const StatusBarItem& item) {
  return item.field == &BookStatusBarSettings::statusBarTitle ||
         item.field == &BookStatusBarSettings::statusBarBookTitle ||
         item.field == &BookStatusBarSettings::statusBarSectionTitle;
}

constexpr StatusBarItem locationItem(StrId label, uint8_t BookStatusBarSettings::* field,
                                      uint8_t BookStatusBarSettings::* positionField, bool requiresClock = false) {
  const bool centered = field == &BookStatusBarSettings::statusBarTitle ||
                        field == &BookStatusBarSettings::statusBarBookTitle ||
                        field == &BookStatusBarSettings::statusBarSectionTitle;
  return {label, field, static_cast<uint8_t>(centered ? 3 : 5), 0, centered ? itemPositionNames : nullptr,
          requiresClock, positionField};
}

uint8_t currentItemValue(const StatusBarItem& item, const BookStatusBarSettings& values) {
  if (!item.positionField) return values.*item.field;
  const bool title = item.field == &BookStatusBarSettings::statusBarTitle;
  const bool hidden = title ? values.*item.field == CrossPointSettings::HIDE_TITLE : values.*item.field == 0;
  const bool centered = isCenteredItem(item);
  if (hidden) return centered ? 2 : 4;
  const uint8_t position = values.*item.positionField;
  const bool top = position == 1 || position == 3 || position == 4 ||
      (position == 0 && values.statusBarItemsPosition == CrossPointSettings::STATUS_BAR_ITEMS_TOP);
  if (centered) return top ? 0 : 1;
  const bool legacyLeft = item.field == &BookStatusBarSettings::statusBarBattery ||
                          item.field == &BookStatusBarSettings::statusBarClock;
  const bool left = position == 3 || position == 5 || (position < 3 && legacyLeft);
  return (top ? 0 : 2) + (left ? 0 : 1);
}

std::string currentItemLabel(const StatusBarItem& item, const BookStatusBarSettings& values) {
  const uint8_t value = currentItemValue(item, values);
  if (!item.positionField || isCenteredItem(item)) return I18N.get(item.valueNames[value]);
  if (value == 4) return tr(STR_HIDE);
  const char* edge = value < 2 ? tr(STR_TOP) : tr(STR_BOTTOM);
  return value % 2 == 0 ? std::string("<") + edge : std::string(edge) + ">";
}

const StatusBarItem statusBarItems[] = {
    enumItem(StrId::STR_STATUS_FONT_SIZE, &BookStatusBarSettings::statusBarFontSize, fontSizeNames, 0),
    locationItem(StrId::STR_CHAPTER_PAGE_COUNT, &BookStatusBarSettings::statusBarChapterPageCount,
                 &BookStatusBarSettings::statusBarChapterPageCountPosition),
    locationItem(StrId::STR_BOOK_PROGRESS_PERCENTAGE, &BookStatusBarSettings::statusBarBookProgressPercentage,
                 &BookStatusBarSettings::statusBarBookProgressPercentagePosition),
    locationItem(StrId::STR_EXAMPLE_BOOK, &BookStatusBarSettings::statusBarBookTitle,
                 &BookStatusBarSettings::statusBarBookTitlePosition),
    locationItem(StrId::STR_SECTION_HEADING, &BookStatusBarSettings::statusBarSectionTitle,
                 &BookStatusBarSettings::statusBarSectionTitlePosition),
    locationItem(StrId::STR_CHAPTER, &BookStatusBarSettings::statusBarTitle,
                 &BookStatusBarSettings::statusBarTitlePosition),
    locationItem(StrId::STR_BATTERY, &BookStatusBarSettings::statusBarBattery,
                 &BookStatusBarSettings::statusBarBatteryPosition),
    locationItem(StrId::STR_CLOCK, &BookStatusBarSettings::statusBarClock,
                 &BookStatusBarSettings::statusBarClockPosition, true),
    enumItem(StrId::STR_UPPER_PROGRESS_BAR, &BookStatusBarSettings::statusBarUpperProgressBar, progressBarNames,
             CrossPointSettings::STATUS_BAR_PROGRESS_BAR::HIDE_PROGRESS),
    enumItem(StrId::STR_UPPER_PROGRESS_BAR_THICKNESS, &BookStatusBarSettings::statusBarUpperProgressBarThickness,
             progressBarThicknessNames, CrossPointSettings::STATUS_BAR_PROGRESS_BAR_THICKNESS::PROGRESS_BAR_NORMAL),
    enumItem(StrId::STR_LOWER_PROGRESS_BAR, &BookStatusBarSettings::statusBarLowerProgressBar, progressBarNames,
             CrossPointSettings::STATUS_BAR_PROGRESS_BAR::HIDE_PROGRESS),
    enumItem(StrId::STR_LOWER_PROGRESS_BAR_THICKNESS, &BookStatusBarSettings::statusBarLowerProgressBarThickness,
             progressBarThicknessNames, CrossPointSettings::STATUS_BAR_PROGRESS_BAR_THICKNESS::PROGRESS_BAR_NORMAL),
};

// Map a visible row index (clock rows omitted when the clock is off) to its entry in statusBarItems.
const StatusBarItem& visibleItem(int visibleIndex) {
  int seen = 0;
  for (const auto& item : statusBarItems) {
    if (item.requiresClock && !SETTINGS.useClock) {
      continue;
    }
    if (seen == visibleIndex) {
      return item;
    }
    ++seen;
  }
  return statusBarItems[0];  // out-of-range guard; callers clamp the index first
}

int visibleItemCount() {
  return static_cast<int>(
      std::count_if(std::begin(statusBarItems), std::end(statusBarItems),
                    [](const StatusBarItem& item) { return !item.requiresClock || SETTINGS.useClock; }));
}

// Retained for the progress-bar preview drawing below, which references specific enum cardinalities.
constexpr int PROGRESS_BAR_ITEMS = 3;

constexpr int previewHorizontalInset = 10;
constexpr int previewHeight = 136;
constexpr int previewInnerMargin = 4;

void drawPreviewProgressBar(const GfxRenderer& renderer, const Rect& rect, const uint8_t progressBar,
                            const uint8_t thickness, const bool topEdge) {
  if (progressBar == CrossPointSettings::STATUS_BAR_PROGRESS_BAR::HIDE_PROGRESS) {
    return;
  }

  const int percent = progressBar == CrossPointSettings::STATUS_BAR_PROGRESS_BAR::BOOK_PROGRESS ? 75 : 25;
  const int barHeight = UITheme::getProgressBarHeight(progressBar, thickness);
  const int y = topEdge ? rect.y + previewInnerMargin : rect.y + rect.height - previewInnerMargin - barHeight;
  const int barWidth = (rect.width - previewInnerMargin * 2) * percent / 100;
  renderer.fillRect(rect.x + previewInnerMargin, y, barWidth, barHeight);
}

void drawPreviewStatusItems(const GfxRenderer& renderer, const Rect& rect, const ThemeMetrics&, const BookStatusBarSettings& values) {
  const int font = UITheme::getStatusBarFontId();
  const int lineHeight = renderer.getLineHeight(font);
  for (const bool top : {true, false}) {
    const int barHeight = top ? UITheme::getProgressBarHeight(values.statusBarUpperProgressBar,
                                                            values.statusBarUpperProgressBarThickness)
                             : UITheme::getProgressBarHeight(values.statusBarLowerProgressBar,
                                                            values.statusBarLowerProgressBarThickness);
    const int y = top ? rect.y + previewInnerMargin + barHeight + 1
                      : rect.y + rect.height - previewInnerMargin - barHeight -
                            UITheme::getStatusBarItemsHeightForEdge(false) + 1;
    struct Sample { bool visible; uint8_t position; bool defaultLeft; const char* text; };
    const Sample samples[] = {
        {values.statusBarBattery != 0, values.statusBarBatteryPosition, true, "75%"},
        {SETTINGS.useClock && values.statusBarClock, values.statusBarClockPosition, true, "12:34"},
        {values.statusBarChapterPageCount != 0, values.statusBarChapterPageCountPosition, false, "8/32"},
        {values.statusBarBookProgressPercentage != 0, values.statusBarBookProgressPercentagePosition, false, "75%"},
    };
    int left = rect.x + previewInnerMargin + 6;
    int right = rect.x + rect.width - previewInnerMargin - 6;
    for (const auto& item : samples) {
      if (!item.visible || UITheme::statusBarItemAtTop(item.position) != top) continue;
      const int width = renderer.getTextWidth(font, item.text);
      if (left + width > right) continue;
      if (UITheme::statusBarItemAtLeft(item.position, item.defaultLeft)) {
        renderer.drawText(font, left, y, item.text);
        left += width + 8;
      } else {
        right -= width;
        renderer.drawText(font, right, y, item.text);
        right -= 8;
      }
    }
    const bool book = values.statusBarBookTitle && UITheme::statusBarItemAtTop(values.statusBarBookTitlePosition) == top;
    const bool chapter = values.statusBarTitle != CrossPointSettings::HIDE_TITLE &&
                         UITheme::statusBarItemAtTop(values.statusBarTitlePosition) == top;
    auto label = [&](const char* text, int textY, int x1, int x2) {
      if (x2 <= x1) return;
      const auto fitted = renderer.truncatedText(font, text, x2 - x1);
      const int width = renderer.getTextWidth(font, fitted.c_str());
      if (width <= x2 - x1) renderer.drawText(font, std::clamp(rect.x + (rect.width - width) / 2, x1, x2 - width),
                                            textY, fitted.c_str());
    };
    const bool heading = values.statusBarSectionTitle &&
                         UITheme::statusBarItemAtTop(values.statusBarSectionTitlePosition) == top;
    if (book) label(tr(STR_EXAMPLE_BOOK), y, left, right);
    if (heading) label(tr(STR_SECTION_HEADING), y + (book ? lineHeight : 0),
                       book ? rect.x + 10 : left, book ? rect.x + rect.width - 10 : right);
    if (chapter) label(tr(STR_EXAMPLE_CHAPTER), y + ((book ? 1 : 0) + (heading ? 1 : 0)) * lineHeight,
                       (book || heading) ? rect.x + 10 : left, (book || heading) ? rect.x + rect.width - 10 : right);
  }
}

}  // namespace

void StatusBarSettingsActivity::onEnter() {
  Activity::onEnter();
  perBook = overlayPanel && reader_status_bar::activeBook;
  values = perBook ? reader_status_bar::effective() : BookStatusBarSettings{}.resolved(SETTINGS);

  if (selectedIndex >= visibleItemCount()) {
    selectedIndex = 0;
  }

  // Clamp status bar settings in case of corrupt/migrated data: every field must hold a valid value
  // index (0..valueCount-1). A stray value would index past its valueNames array when rendered.
  for (const auto& item : statusBarItems) {
    const uint8_t storedValueCount = item.positionField && item.field != &BookStatusBarSettings::statusBarTitle
                                         ? 2 : item.valueCount;
    if (values.*item.field >= storedValueCount) {
      values.*item.field = item.defaultValue;
    }
  }

  requestUpdate();
}

void StatusBarSettingsActivity::onExit() { Activity::onExit(); }

void StatusBarSettingsActivity::loop() {
  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    finish();
    return;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    handleSelection();
    requestUpdate();
    return;
  }

  // Handle navigation
  const int menuCount = visibleItemCount();
  buttonNavigator.onNextList(selectedIndex, menuCount, [this] { requestUpdate(); });
  buttonNavigator.onPreviousList(selectedIndex, menuCount, [this] { requestUpdate(); });
}

void StatusBarSettingsActivity::handleSelection() {
  const StatusBarItem& item = visibleItem(selectedIndex);
  const uint8_t value = (currentItemValue(item, values) + 1) % item.valueCount;
  if (item.positionField) {
    const bool title = item.field == &BookStatusBarSettings::statusBarTitle;
    const bool centered = isCenteredItem(item);
    if (value == (centered ? 2 : 4)) {
      values.*item.field = title ? static_cast<uint8_t>(CrossPointSettings::HIDE_TITLE) : 0;
    } else {
      values.*item.positionField = centered ? value + 1 : value + 3;
      values.*item.field = title ? static_cast<uint8_t>(CrossPointSettings::CHAPTER_TITLE) : 1;
    }
  } else {
    values.*item.field = value;
  }
  if (perBook && reader_status_bar::activeBook) {
    *reader_status_bar::activeBook = values;
    RECENT_BOOKS.setStatusBarSettings(reader_status_bar::activePath, values);
  } else {
    values.applyTo(SETTINGS);
    SETTINGS.saveToFile();
  }
}

void StatusBarSettingsActivity::render(RenderLock&&) {
  const int panelTop = overlayPanel ? renderer.getScreenHeight() / 4 : 0;
  if (overlayPanel) {
    renderer.syncWriteBufferFromDisplayed();
    renderer.fillRect(0, panelTop, renderer.getScreenWidth(), renderer.getScreenHeight() - panelTop, false);
  } else {
    renderer.clearScreen();
  }

  auto metrics = UITheme::getInstance().getMetrics();
  const Rect contentRect = UITheme::getContentRect(renderer, true, false);
  const int pageWidth = (int)renderer.getScreenWidth();
  const int pageHeight = (int)renderer.getScreenHeight();

  const int panelHeaderHeight = renderer.getLineHeight(UI_12_FONT_ID) + 30;
  if (overlayPanel) {
    renderer.fillRoundedRect(0, panelTop, pageWidth, pageHeight - panelTop, 12,
                             true, true, false, false, Color::White);
    renderer.fillRoundedRect(0, panelTop, pageWidth, panelHeaderHeight, 12,
                             true, true, false, false, Color::LightGray);
    renderer.drawRoundedRect(0, panelTop, pageWidth, pageHeight - panelTop, 2, 12,
                             true, true, false, false, true);
    const auto heading = renderer.truncatedText(UI_12_FONT_ID, tr(STR_CUSTOMISE_STATUS_BAR),
                                                pageWidth - 40, EpdFontFamily::BOLD);
    renderer.drawCenteredText(UI_12_FONT_ID, panelTop + 15, heading.c_str(), true, EpdFontFamily::BOLD);
    renderer.drawLine(0, panelTop + panelHeaderHeight, pageWidth - 1, panelTop + panelHeaderHeight, 1, true);
  } else {
    GUI.drawHeader(renderer, Rect{contentRect.x, metrics.topPadding, contentRect.width, metrics.headerHeight},
                   tr(STR_CUSTOMISE_STATUS_BAR));
  }

  const int contentTop = overlayPanel ? panelTop + panelHeaderHeight + metrics.verticalSpacing
                                      : metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int previewLabelHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const bool showPreview = !overlayPanel || pageHeight >= 700;
  const int previewAreaHeight = showPreview ? previewLabelHeight + previewHeight + metrics.verticalSpacing * 2 : 0;
  const int contentHeight =
      pageHeight - contentTop - metrics.buttonHintsHeight - previewAreaHeight - metrics.verticalSpacing * 2;
  GUI.drawList(
      renderer, Rect{0, contentTop, pageWidth, contentHeight}, visibleItemCount(), static_cast<int>(selectedIndex),
      [](int index) {
        const auto& item = visibleItem(index);
        std::string label = I18N.get(item.label);
        return label;
      }, nullptr, nullptr,
      [this](int index) { return currentItemLabel(visibleItem(index), values); },
      true);

  // Draw button hints
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_TOGGLE), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  if (showPreview) {
  const int previewLabelY = contentTop + contentHeight + metrics.verticalSpacing;
  renderer.drawText(UI_10_FONT_ID, metrics.contentSidePadding, previewLabelY, tr(STR_PREVIEW));
  const Rect previewRect{previewHorizontalInset, previewLabelY + previewLabelHeight + metrics.verticalSpacing / 2,
                         pageWidth - previewHorizontalInset * 2, previewHeight};
  renderer.drawRect(previewRect.x, previewRect.y, previewRect.width, previewRect.height);
  drawPreviewProgressBar(renderer, previewRect, values.statusBarUpperProgressBar,
                         values.statusBarUpperProgressBarThickness, true);
  drawPreviewProgressBar(renderer, previewRect, values.statusBarLowerProgressBar,
                         values.statusBarLowerProgressBarThickness, false);
  drawPreviewStatusItems(renderer, previewRect, metrics, values);

  }

  if (overlayPanel) renderer.displayWindow(0, panelTop, pageWidth, pageHeight - panelTop);
  else renderer.displayBuffer();
}
