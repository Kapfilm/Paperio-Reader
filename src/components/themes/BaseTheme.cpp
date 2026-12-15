#include "ReaderStatusBarSettings.h"
#include "BaseTheme.h"

#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "I18n.h"
#include "RecentBooksStore.h"
#include "components/UITheme.h"
#include "components/icons/dropbox24.h"
#include "fontIds.h"
#include "util/ButtonHintLayout.h"
#include "util/TabBarLayout.h"

// Internal constants
namespace {
constexpr int homeMenuMargin = 20;
constexpr int homeMarginTop = 30;
constexpr int subtitleY = 738;

// Helper: draw battery icon at given position
void drawBatteryIcon(const GfxRenderer& renderer, int x, int y, int battWidth, int rectHeight, uint16_t percentage) {
  // Draw battery outline (shared code)
  BaseTheme::drawBatteryOutline(renderer, x, y, battWidth, rectHeight);

  const bool charging = gpio.isUsbConnected();

  // The +1 is to round up, so that we always fill at least one pixel
  const int maxFillWidth = battWidth - 5;
  const int fillHeight = rectHeight - 4;
  if (maxFillWidth <= 0 || fillHeight <= 0) {
    return;
  }
  int filledWidth = percentage * maxFillWidth / 100 + 1;
  if (filledWidth > maxFillWidth) {
    filledWidth = maxFillWidth;
  }

  // When charging, ensure minimum fill so lightning bolt is fully visible
  constexpr int minFillForBolt = 8;
  if (charging && filledWidth < minFillForBolt) {
    filledWidth = std::min(minFillForBolt, maxFillWidth);
  }

  renderer.fillRect(x + 2, y + 2, filledWidth, fillHeight);

  // Draw lightning bolt when charging (white/inverted on black fill for visibility)
  if (charging) {
    BaseTheme::drawBatteryLightningBolt(renderer, x + 4, y + 2);
  }
}

int progressBarPixelHeight(const uint8_t progressBar, const uint8_t thickness, const ThemeMetrics& metrics) {
  const int reservedHeight = UITheme::getProgressBarHeight(progressBar, thickness);
  return std::max(0, reservedHeight - metrics.progressBarMarginTop);
}

int statusBarProgressPercent(const uint8_t progressBar, const float bookProgress, const int currentPage,
                             const int pageCount) {
  if (progressBar == CrossPointSettings::STATUS_BAR_PROGRESS_BAR::BOOK_PROGRESS) {
    return std::clamp(static_cast<int>(std::lround(bookProgress)), 0, 100);
  }
  const int chapterProgress =
      (pageCount > 0) ? static_cast<int>((static_cast<float>(currentPage) / pageCount) * 100) : 0;
  return std::clamp(chapterProgress, 0, 100);
}
}  // namespace

void BaseTheme::drawBatteryOutline(const GfxRenderer& renderer, int x, int y, int battWidth, int rectHeight) {
  // Top line
  renderer.drawLine(x + 1, y, x + battWidth - 3, y);
  // Bottom line
  renderer.drawLine(x + 1, y + rectHeight - 1, x + battWidth - 3, y + rectHeight - 1);
  // Left line
  renderer.drawLine(x, y + 1, x, y + rectHeight - 2);
  // Battery end
  renderer.drawLine(x + battWidth - 2, y + 1, x + battWidth - 2, y + rectHeight - 2);
  renderer.drawPixel(x + battWidth - 1, y + 3);
  renderer.drawPixel(x + battWidth - 1, y + rectHeight - 4);
  renderer.drawLine(x + battWidth - 0, y + 4, x + battWidth - 0, y + rectHeight - 5);
}

void BaseTheme::drawBatteryLightningBolt(const GfxRenderer& renderer, int boltX, int boltY) {
  // Draw lightning bolt (white/inverted on black fill for visibility)
  renderer.drawLine(boltX + 4, boltY + 0, boltX + 5, boltY + 0, false);
  renderer.drawLine(boltX + 3, boltY + 1, boltX + 4, boltY + 1, false);
  renderer.drawLine(boltX + 2, boltY + 2, boltX + 5, boltY + 2, false);
  renderer.drawLine(boltX + 3, boltY + 3, boltX + 4, boltY + 3, false);
  renderer.drawLine(boltX + 2, boltY + 4, boltX + 3, boltY + 4, false);
  renderer.drawLine(boltX + 1, boltY + 5, boltX + 4, boltY + 5, false);
  renderer.drawLine(boltX + 2, boltY + 6, boltX + 3, boltY + 6, false);
  renderer.drawLine(boltX + 1, boltY + 7, boltX + 2, boltY + 7, false);
}

void BaseTheme::drawBatteryLeft(const GfxRenderer& renderer, Rect rect, const bool showPercentage) const {
  // Left aligned: icon on left, percentage on right (reader mode)
  const uint16_t percentage = powerManager.getBatteryPercentage();
  const int y = rect.y + 6;

  if (showPercentage) {
    const auto percentageText = std::to_string(percentage) + "%";
    renderer.drawText(SMALL_FONT_ID, rect.x + BaseTheme::batteryPercentSpacing + BaseMetrics::values.batteryWidth,
                      rect.y, percentageText.c_str());
  }

  drawBatteryIcon(renderer, rect.x, y, BaseMetrics::values.batteryWidth, rect.height, percentage);
}

void BaseTheme::drawBatteryRight(const GfxRenderer& renderer, Rect rect, const bool showPercentage) const {
  // Right aligned: percentage on left, icon on right (UI headers)
  // rect.x is already positioned for the icon (drawHeader calculated it)
  const uint16_t percentage = powerManager.getBatteryPercentage();
  const int y = rect.y + 6;

  if (showPercentage) {
    const auto percentageText = std::to_string(percentage) + "%";
    const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, percentageText.c_str());
    // Clear the area where we're going to draw the text to prevent ghosting
    const auto textHeight = renderer.getTextHeight(SMALL_FONT_ID);
    renderer.fillRect(rect.x - textWidth - BaseTheme::batteryPercentSpacing, rect.y, textWidth, textHeight, false);
    // Draw text to the left of the icon
    renderer.drawText(SMALL_FONT_ID, rect.x - textWidth - BaseTheme::batteryPercentSpacing, rect.y,
                      percentageText.c_str());
  }

  // Icon is already at correct position from rect.x
  drawBatteryIcon(renderer, rect.x, y, BaseMetrics::values.batteryWidth, rect.height, percentage);
}

void BaseTheme::drawProgressBar(const GfxRenderer& renderer, Rect rect, const size_t current,
                                const size_t total) const {
  if (total == 0) {
    return;
  }

  // Use 64-bit arithmetic to avoid overflow for large files
  const int percent = static_cast<int>((static_cast<uint64_t>(current) * 100) / total);

  LOG_DBG("UI", "Drawing progress bar: current=%u, total=%u, percent=%d", current, total, percent);
  // Draw outline
  renderer.drawRect(rect.x, rect.y, rect.width, rect.height);

  // Draw filled portion
  const int fillWidth = (rect.width - 4) * percent / 100;
  if (fillWidth > 0) {
    renderer.fillRect(rect.x + 2, rect.y + 2, fillWidth, rect.height - 4);
  }

  // Draw percentage text centered below bar
  const std::string percentText = std::to_string(percent) + "%";
  renderer.drawCenteredText(UI_10_FONT_ID, rect.y + rect.height + 15, percentText.c_str());
}

void BaseTheme::drawCapsuleButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                                       const char* btn4, int fontId, int reservedHeight, bool equalWidths) const {
  const auto orientation = renderer.getOrientation();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);

  const bool classic = gpio.deviceIsX4Classic();
  const int bottom = button_hint_layout::bottomInset(classic);
  constexpr int emptyHeight = 10;
  const int buttonHeight = reservedHeight - bottom;
  const int bottomY = renderer.getScreenHeight() - bottom;
  const char* labels[] = {btn1, btn2, btn3, btn4};
  std::array<std::string, 4> shortened{};
  const int screenWidth = renderer.getScreenWidth();
  const int captionWidth = button_hint_layout::standardCaptionWidth(screenWidth);
  constexpr auto style = EpdFontFamily::REGULAR;
  std::array<int, 4> textWidths{};
  for (int i = 0; i < 4; ++i) {
    if (!labels[i] || !*labels[i]) continue;
    textWidths[i] = renderer.getTextWidth(fontId, labels[i], style);
    if (textWidths[i] > captionWidth) {
      shortened[i] = renderer.truncatedText(fontId, labels[i], captionWidth, style);
      labels[i] = shortened[i].c_str();
      textWidths[i] = renderer.getTextWidth(fontId, labels[i], style);
    }
  }
  const auto widths = button_hint_layout::capsuleWidths(screenWidth, buttonHeight, textWidths, equalWidths);
  const int widestCaption = *std::max_element(textWidths.begin(), textWidths.end());
  const int textPadding = equalWidths
                              ? std::clamp((widths[0] - widestCaption) / 2, 1, button_hint_layout::maxTextPadding)
                              : button_hint_layout::captionPadding(screenWidth, textWidths);
  const int rowWidth = std::accumulate(widths.begin(), widths.end(), 3 * button_hint_layout::gap);
  int x = (screenWidth - rowWidth) / 2;
  for (int i = 0; i < 4; ++i) {
    const char* label = labels[i];
    const bool hasLabel = label && *label;
    const int width = widths[i];
    if (hasLabel) {
      const int height = buttonHeight;
      const int y = bottomY - height;
      const int radius = classic ? button_hint_layout::sideHintCornerRadius : height / 2;
      renderer.fillRoundedRect(x, y, width, height, radius, Color::White);
      renderer.drawRoundedRect(x, y, width, height, 1, radius, true);
      renderer.drawFittedCaption(fontId, x + textPadding, y, width - 2 * textPadding, height, label);
    } else {
      const int screenBottom = classic ? bottomY : renderer.getScreenHeight();
      const int y = screenBottom - emptyHeight;
      constexpr int radius = emptyHeight / 2;
      renderer.fillRoundedRect(x, y, width, emptyHeight, radius, true, true, false, false, Color::White);
      renderer.drawRoundedRect(x, y, width, emptyHeight, 1, radius, true, true, false, false, true);
      renderer.drawLine(x, y + radius, x, screenBottom - 1);
      renderer.drawLine(x + width - 1, y + radius, x + width - 1, screenBottom - 1);
    }
    x += width + button_hint_layout::gap;
  }

  renderer.setOrientation(orientation);
}

void BaseTheme::drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                                const char* btn4, bool equalWidths) const {
  drawCapsuleButtonHints(renderer, btn1, btn2, btn3, btn4, UI_10_FONT_ID, BaseMetrics::values.buttonHintsHeight, equalWidths);
}

void BaseTheme::drawSideButtonHints(const GfxRenderer& renderer, const char* topBtn, const char* bottomBtn) const {
  const int screenWidth = renderer.getScreenWidth();
  constexpr int buttonWidth = BaseMetrics::values.sideButtonHintsWidth;  // Width on screen (height when rotated)
  constexpr int buttonHeight = 80;                                       // Height on screen (width when rotated)
  constexpr int buttonMargin = 4;

  if (gpio.hasEdgeSideButtons()) {
    // Up is on the left edge and Down is on the right edge.
    const int edgeButtonY = button_hint_layout::edgeButtonTop(gpio.deviceIsX4Classic());

    if (topBtn != nullptr && topBtn[0] != '\0') {
      const int leftX = buttonMargin;
      renderer.drawRect(leftX, edgeButtonY, buttonWidth, buttonHeight);
      const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, topBtn);
      const int textHeight = renderer.getTextHeight(SMALL_FONT_ID);
      const int textX = leftX + (buttonWidth - textHeight) / 2;
      const int textY = edgeButtonY + (buttonHeight + textWidth) / 2;
      renderer.drawTextRotated90CW(SMALL_FONT_ID, textX, textY, topBtn);
    }

    if (bottomBtn != nullptr && bottomBtn[0] != '\0') {
      const int rightX = screenWidth - buttonMargin - buttonWidth;
      renderer.drawRect(rightX, edgeButtonY, buttonWidth, buttonHeight);
      const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, bottomBtn);
      const int textHeight = renderer.getTextHeight(SMALL_FONT_ID);
      const int textX = rightX + (buttonWidth - textHeight) / 2;
      const int textY = edgeButtonY + (buttonHeight + textWidth) / 2;
      renderer.drawTextRotated90CW(SMALL_FONT_ID, textX, textY, bottomBtn);
    }
  } else {
    // X4 layout: Both buttons stacked on right side
    constexpr int topButtonY = 345;
    const char* labels[] = {topBtn, bottomBtn};
    const int x = screenWidth - buttonMargin - buttonWidth;

    if (topBtn != nullptr && topBtn[0] != '\0') {
      renderer.drawLine(x, topButtonY, x + buttonWidth - 1, topButtonY);
      renderer.drawLine(x, topButtonY, x, topButtonY + buttonHeight - 1);
      renderer.drawLine(x + buttonWidth - 1, topButtonY, x + buttonWidth - 1, topButtonY + buttonHeight - 1);
    }

    if ((topBtn != nullptr && topBtn[0] != '\0') || (bottomBtn != nullptr && bottomBtn[0] != '\0')) {
      renderer.drawLine(x, topButtonY + buttonHeight, x + buttonWidth - 1, topButtonY + buttonHeight);
    }

    if (bottomBtn != nullptr && bottomBtn[0] != '\0') {
      renderer.drawLine(x, topButtonY + buttonHeight, x, topButtonY + 2 * buttonHeight - 1);
      renderer.drawLine(x + buttonWidth - 1, topButtonY + buttonHeight, x + buttonWidth - 1,
                        topButtonY + 2 * buttonHeight - 1);
      renderer.drawLine(x, topButtonY + 2 * buttonHeight - 1, x + buttonWidth - 1, topButtonY + 2 * buttonHeight - 1);
    }

    for (int i = 0; i < 2; i++) {
      if (labels[i] != nullptr && labels[i][0] != '\0') {
        const int y = topButtonY + i * buttonHeight;
        const int textWidth = renderer.getTextWidth(SMALL_FONT_ID, labels[i]);
        const int textHeight = renderer.getTextHeight(SMALL_FONT_ID);
        const int textX = x + (buttonWidth - textHeight) / 2;
        const int textY = y + (buttonHeight + textWidth) / 2;
        renderer.drawTextRotated90CW(SMALL_FONT_ID, textX, textY, labels[i]);
      }
    }
  }
}

bool BaseTheme::toggleStateFromValue(const std::string& value, bool& enabled) {
  if (value == tr(STR_STATE_ON)) {
    enabled = true;
    return true;
  }
  if (value == tr(STR_STATE_OFF)) {
    enabled = false;
    return true;
  }
  return false;
}

void BaseTheme::drawToggleSwitch(const GfxRenderer& renderer, const int x, const int y, const bool enabled,
                                 const bool inverted) const {
  constexpr int border = 2;
  constexpr int inset = 4;
  constexpr int knobWidth = 15;
  const bool foreground = !inverted;
  const bool background = inverted;

  renderer.fillRect(x, y, toggleSwitchWidth, toggleSwitchHeight, background);
  if (enabled) {
    renderer.fillRect(x, y, toggleSwitchWidth, toggleSwitchHeight, foreground);
    renderer.fillRect(x + toggleSwitchWidth - inset - knobWidth, y + inset, knobWidth, toggleSwitchHeight - inset * 2,
                      background);
  } else {
    renderer.drawRect(x, y, toggleSwitchWidth, toggleSwitchHeight, border, foreground);
    renderer.fillRect(x + inset, y + inset, knobWidth, toggleSwitchHeight - inset * 2, foreground);
  }
}

void BaseTheme::drawList(const GfxRenderer& renderer, Rect rect, int itemCount, int selectedIndex,
                         const std::function<std::string(int index)>& rowTitle,
                         const std::function<std::string(int index)>& rowSubtitle,
                         const std::function<UIIcon(int index)>& rowIcon,
                         const std::function<std::string(int index)>& rowValue, bool highlightValue,
                         int rowHeightOverride) const {
  int rowHeight = (rowSubtitle != nullptr) ? UITheme::getInstance().getMetrics().listWithSubtitleRowHeight
                                           : UITheme::getInstance().getMetrics().listRowHeight;
  if (rowHeightOverride > 0 && rowSubtitle == nullptr) rowHeight = rowHeightOverride;
  int pageItems = rect.height / rowHeight;

  if (pageItems <= 0 || itemCount <= 0) return;

  const int totalPages = (itemCount + pageItems - 1) / pageItems;
  if (totalPages > 1) {
    constexpr int indicatorWidth = 20;
    constexpr int arrowSize = 6;
    constexpr int margin = 15;  // Offset from right edge

    const int centerX = rect.x + rect.width - indicatorWidth / 2 - margin;
    const int indicatorTop = rect.y;  // Offset to avoid overlapping side button hints
    const int indicatorBottom = rect.y + rect.height - arrowSize;

    // Draw up arrow at top (^) - narrow point at top, wide base at bottom
    for (int i = 0; i < arrowSize; ++i) {
      const int lineWidth = 1 + i * 2;
      const int startX = centerX - i;
      renderer.drawLine(startX, indicatorTop + i, startX + lineWidth - 1, indicatorTop + i);
    }

    // Draw down arrow at bottom (v) - wide base at top, narrow point at bottom
    for (int i = 0; i < arrowSize; ++i) {
      const int lineWidth = 1 + (arrowSize - 1 - i) * 2;
      const int startX = centerX - (arrowSize - 1 - i);
      renderer.drawLine(startX, indicatorBottom - arrowSize + 1 + i, startX + lineWidth - 1,
                        indicatorBottom - arrowSize + 1 + i);
    }
  }

  bool selectedIsSeparator = false;
  if (selectedIndex >= 0 && selectedIndex < itemCount) {
    selectedIsSeparator = UITheme::isSeparatorTitle(rowTitle(selectedIndex));
  }

  // Draw selection
  int contentWidth = rect.width - 5;
  if (selectedIndex >= 0 && !selectedIsSeparator) {
    renderer.fillRect(rect.x, rect.y + selectedIndex % pageItems * rowHeight - 2, rect.width, rowHeight);
  }
  // Draw all items
  const auto pageStartIndex = selectedIndex / pageItems * pageItems;
  for (int i = pageStartIndex; i < itemCount && i < pageStartIndex + pageItems; i++) {
    const int itemY = rect.y + (i % pageItems) * rowHeight;
    int textWidth = contentWidth - BaseMetrics::values.contentSidePadding * 2 - (rowValue != nullptr ? 60 : 0);

    // Draw name
    auto itemName = rowTitle(i);
    const bool isSeparator = UITheme::isSeparatorTitle(itemName);
    if (isSeparator) {
      itemName = UITheme::stripSeparatorTitle(itemName);
      drawListSeparator(renderer,
                        Rect{rect.x + BaseMetrics::values.contentSidePadding, itemY,
                             contentWidth - BaseMetrics::values.contentSidePadding * 2, rowHeight},
                        rect.x + BaseMetrics::values.contentSidePadding, textWidth, itemName);
      continue;
    }

    auto font = (rowSubtitle != nullptr) ? UI_12_FONT_ID : UI_10_FONT_ID;
    auto item = renderer.truncatedText(font, itemName.c_str(), textWidth);
    renderer.drawText(font, rect.x + BaseMetrics::values.contentSidePadding, itemY, item.c_str(), i != selectedIndex);

    if (rowSubtitle != nullptr) {
      // Draw subtitle; if the text is newline-separated (author\nseries), join with • for single-line display
      std::string subtitleText = rowSubtitle(i);
      const auto nl = subtitleText.find('\n');
      if (nl != std::string::npos) {
        subtitleText.replace(nl, 1, " \u2022 ");
      }
      auto subtitle = renderer.truncatedText(UI_10_FONT_ID, subtitleText.c_str(), textWidth);
      renderer.drawText(UI_10_FONT_ID, rect.x + BaseMetrics::values.contentSidePadding,
                        itemY + ((SETTINGS.uiTextSize != 0) ? renderer.getLineHeight(UI_12_FONT_ID) + 4 : 30),
                        subtitle.c_str(), i != selectedIndex);
    }

    if (rowValue != nullptr) {
      // Draw exact ON/OFF values as switches; other values remain text.
      std::string valueText = rowValue(i);
      bool enabled = false;
      if (toggleStateFromValue(valueText, enabled)) {
        const int switchX = rect.x + contentWidth - BaseMetrics::values.contentSidePadding - toggleSwitchWidth;
        const int switchY = itemY + (rowHeight - toggleSwitchHeight) / 2;
        drawToggleSwitch(renderer, switchX, switchY, enabled, i == selectedIndex);
      } else {
        const auto valueTextWidth = renderer.getTextWidth(UI_10_FONT_ID, valueText.c_str());
        renderer.drawText(UI_10_FONT_ID,
                          rect.x + contentWidth - BaseMetrics::values.contentSidePadding - valueTextWidth, itemY,
                          valueText.c_str(), i != selectedIndex);
      }
    }
  }
}

void BaseTheme::drawListSeparator(const GfxRenderer& renderer, Rect rowRect, int textX, int textWidth,
                                  const std::string& title) const {
  const std::string item = renderer.truncatedText(SMALL_FONT_ID, title.c_str(), textWidth);
  const int lineY = rowRect.y + rowRect.height - 2;
  renderer.drawLine(rowRect.x, lineY, rowRect.x + rowRect.width - 1, lineY, true);
  renderer.drawText(SMALL_FONT_ID, textX, rowRect.y + 7, item.c_str(), true, EpdFontFamily::BOLD);
}

void BaseTheme::drawHeader(const GfxRenderer& renderer, Rect rect, const char* title, const char* subtitle) const {
  // Hide last battery draw
  constexpr int maxBatteryWidth = 86;
  renderer.fillRect(rect.x + rect.width - maxBatteryWidth, rect.y + 9, maxBatteryWidth,
                    BaseMetrics::values.batteryHeight + 10, false);

  const bool showBatteryPercentage =
      SETTINGS.hideBatteryPercentage != CrossPointSettings::HIDE_BATTERY_PERCENTAGE::HIDE_ALWAYS;
  // Position icon at right edge, drawBatteryRight will place text to the left
  const int batteryX = rect.x + rect.width - 18 - BaseMetrics::values.batteryWidth;
  drawBatteryRight(renderer,
                   Rect{batteryX, rect.y + 9, BaseMetrics::values.batteryWidth, BaseMetrics::values.batteryHeight},
                   showBatteryPercentage);

  // Draw clock in header
  if (SETTINGS.useClock) {
    char clockStr[16];
    HalClock::formatTime(clockStr, sizeof(clockStr), !SETTINGS.clockFormat12h);
    renderer.drawText(SMALL_FONT_ID, rect.x + BaseMetrics::values.contentSidePadding + 6, rect.y + 9, clockStr);
  }

  if (title) {
    int padding = rect.width - batteryX + BaseMetrics::values.batteryWidth;
    auto truncatedTitle = renderer.truncatedText(UI_12_FONT_ID, title,
                                                 rect.width - padding * 2 - BaseMetrics::values.contentSidePadding * 2,
                                                 EpdFontFamily::BOLD);
    renderer.drawCenteredText(UI_12_FONT_ID, rect.y + 9, truncatedTitle.c_str(), true, EpdFontFamily::BOLD);
  }

  if (subtitle) {
    auto truncatedSubtitle = renderer.truncatedText(
        SMALL_FONT_ID, subtitle, rect.width - BaseMetrics::values.contentSidePadding * 2, EpdFontFamily::REGULAR);
    int truncatedSubtitleWidth = renderer.getTextWidth(SMALL_FONT_ID, truncatedSubtitle.c_str());
    renderer.drawText(SMALL_FONT_ID,
                      rect.x + rect.width - BaseMetrics::values.contentSidePadding - truncatedSubtitleWidth, subtitleY,
                      truncatedSubtitle.c_str(), true);
  }
}

void BaseTheme::drawSubHeader(const GfxRenderer& renderer, Rect rect, const char* label, const char* rightLabel) const {
  constexpr int underlineHeight = 2;  // Height of selection underline
  constexpr int underlineGap = 4;     // Gap between text and underline
  constexpr int maxListValueWidth = 200;

  int currentX = rect.x + BaseMetrics::values.contentSidePadding;
  int rightSpace = BaseMetrics::values.contentSidePadding;
  if (rightLabel) {
    auto truncatedRightLabel =
        renderer.truncatedText(SMALL_FONT_ID, rightLabel, maxListValueWidth, EpdFontFamily::REGULAR);
    int rightLabelWidth = renderer.getTextWidth(SMALL_FONT_ID, truncatedRightLabel.c_str());
    renderer.drawText(SMALL_FONT_ID, rect.x + rect.width - BaseMetrics::values.contentSidePadding - rightLabelWidth,
                      rect.y + 7, truncatedRightLabel.c_str());
    rightSpace += rightLabelWidth + 10;
  }

  auto truncatedLabel = renderer.truncatedText(
      UI_12_FONT_ID, label, rect.width - BaseMetrics::values.contentSidePadding - rightSpace, EpdFontFamily::REGULAR);
  renderer.drawText(UI_12_FONT_ID, currentX, rect.y, truncatedLabel.c_str(), true, EpdFontFamily::REGULAR);
}

void BaseTheme::drawTabBar(const GfxRenderer& renderer, const Rect rect, const std::vector<TabInfo>& tabs,
                           bool selected, bool fullWidth) const {
  constexpr int underlineHeight = 2;  // Height of selection underline
  constexpr int underlineGap = 4;     // Gap between text and underline

  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);

  int currentX = rect.x + BaseMetrics::values.contentSidePadding;

  std::vector<int> widths;
  if (fullWidth) {
    widths.reserve(tabs.size());
    for (const auto& tab : tabs) {
      widths.push_back(
          renderer.getTextWidth(UI_12_FONT_ID, tab.label, tab.selected ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR) +
          6);
    }
  }

  for (size_t index = 0; index < tabs.size(); ++index) {
    const auto& tab = tabs[index];
    int horizontalPadding = 3;
    const auto style = tab.selected ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const char* label = tab.label;
    std::string clippedLabel;
    int textWidth = renderer.getTextWidth(UI_12_FONT_ID, label, style);
    if (fullWidth) {
      const auto cell = TabBarLayout::cell(widths, static_cast<int>(index), rect.x, rect.width,
                                           BaseMetrics::values.contentSidePadding);
      if (cell.width <= 0) continue;
      horizontalPadding = std::min(horizontalPadding, cell.width / 2);
      const int textSpace = std::max(0, cell.width - 2 * horizontalPadding);
      if (textWidth > textSpace) {
        clippedLabel = renderer.truncatedText(UI_12_FONT_ID, label, textSpace, style);
        textWidth = renderer.getTextWidth(UI_12_FONT_ID, clippedLabel.c_str(), style);
        if (textWidth > textSpace) {
          clippedLabel.clear();
          textWidth = 0;
        }
        label = clippedLabel.c_str();
      }
      currentX = cell.x + (cell.width - textWidth) / 2;
    }

    // Draw underline for selected tab
    if (tab.selected) {
      if (selected) {
        renderer.fillRect(currentX - horizontalPadding, rect.y, textWidth + 2 * horizontalPadding,
                          lineHeight + underlineGap);
      } else {
        renderer.fillRect(currentX, rect.y + lineHeight + underlineGap, textWidth, underlineHeight);
      }
    }

    // Draw tab label
    renderer.drawText(UI_12_FONT_ID, currentX, rect.y, label, !(tab.selected && selected),
                      tab.selected ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);

    currentX += textWidth + BaseMetrics::values.tabSpacing;
  }
}

// Draw the "Recent Book" cover card on the home screen
// TODO: Refactor method to make it cleaner, split into smaller methods
void BaseTheme::drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                                    const int selectorIndex, bool& coverRendered, bool& coverBufferStored,
                                    bool& bufferRestored, std::function<bool()> storeCoverBuffer) const {
  const bool hasContinueReading = !recentBooks.empty();
  const bool bookSelected = hasContinueReading && selectorIndex == 0;

  // --- Top "book" card for the current title (selectorIndex == 0) ---
  // When there's no cover image, use fixed size (half screen)
  // When there's cover image, adapt width to image aspect ratio, keep height fixed at 400px
  const int baseHeight = rect.height;  // Fixed height (400px)

  int bookWidth, bookX;
  bool hasCoverImage = false;

  if (hasContinueReading && !recentBooks[0].coverBmpPath.empty()) {
    // Try to get actual image dimensions from BMP header
    const std::string coverBmpPath =
        UITheme::getCoverThumbPath(recentBooks[0].coverBmpPath, BaseMetrics::values.homeCoverHeight);

    FsFile file;
    if (Storage.openFileForRead("HOME", coverBmpPath, file)) {
      Bitmap bitmap(file);
      if (bitmap.parseHeaders() == BmpReaderError::Ok) {
        hasCoverImage = true;
        const int imgWidth = bitmap.getWidth();
        const int imgHeight = bitmap.getHeight();

        // Calculate width based on aspect ratio, maintaining baseHeight
        if (imgWidth > 0 && imgHeight > 0) {
          const float aspectRatio = static_cast<float>(imgWidth) / static_cast<float>(imgHeight);
          bookWidth = static_cast<int>(baseHeight * aspectRatio);

          // Ensure width doesn't exceed reasonable limits (max 90% of screen width)
          const int maxWidth = static_cast<int>(rect.width * 0.9f);
          if (bookWidth > maxWidth) {
            bookWidth = maxWidth;
          }
        } else {
          bookWidth = rect.width / 2;  // Fallback
        }
      }
      file.close();
    }
  }

  if (!hasCoverImage) {
    // No cover: use half screen size
    bookWidth = rect.width / 2;
  }

  bookX = rect.x + (rect.width - bookWidth) / 2;
  const int bookY = rect.y;
  const int bookHeight = baseHeight;

  // Bookmark dimensions (used in multiple places)
  const int bookmarkWidth = bookWidth / 8;
  const int bookmarkHeight = bookHeight / 5;
  const int bookmarkX = bookX + bookWidth - bookmarkWidth - 10;
  const int bookmarkY = bookY + 5;

  // Draw book card regardless, fill with message based on `hasContinueReading`
  {
    // Draw cover image as background if available (inside the box)
    // Only load from SD on first render, then use stored buffer

    if (hasContinueReading && !recentBooks[0].coverBmpPath.empty() && !coverRendered) {
      const std::string coverBmpPath =
          UITheme::getCoverThumbPath(recentBooks[0].coverBmpPath, BaseMetrics::values.homeCoverHeight);

      // First time: load cover from SD and render
      FsFile file;
      if (Storage.openFileForRead("HOME", coverBmpPath, file)) {
        Bitmap bitmap(file);
        if (bitmap.parseHeaders() == BmpReaderError::Ok) {
          LOG_DBG("THEME", "Rendering bmp");

          renderer.fillRect(bookX, bookY, bookWidth, bookHeight, false);
          renderer.drawBitmap(bitmap, bookX, bookY, bookWidth, bookHeight, 0, 0, true);

          // Draw border around the card
          renderer.drawRect(bookX, bookY, bookWidth, bookHeight);

          // No bookmark ribbon when cover is shown - it would just cover the art

          // Store the buffer with cover image for fast navigation
          coverBufferStored = storeCoverBuffer();
          coverRendered = coverBufferStored;  // Only consider it rendered if we successfully stored the buffer

          // First render: if selected, draw selection indicators now
          if (bookSelected) {
            LOG_DBG("THEME", "Drawing selection");
            renderer.drawRect(bookX + 1, bookY + 1, bookWidth - 2, bookHeight - 2);
            renderer.drawRect(bookX + 2, bookY + 2, bookWidth - 4, bookHeight - 4);
          }
        }
        file.close();
      }
    }

    if (!bufferRestored && !coverRendered) {
      // No cover image: draw border or fill, plus bookmark as visual flair
      if (bookSelected) {
        renderer.fillRect(bookX, bookY, bookWidth, bookHeight);
      } else {
        renderer.drawRect(bookX, bookY, bookWidth, bookHeight);
      }

      // Draw bookmark ribbon when no cover image (visual decoration)
      if (hasContinueReading) {
        const int notchDepth = bookmarkHeight / 3;
        const int centerX = bookmarkX + bookmarkWidth / 2;

        const int xPoints[5] = {
            bookmarkX,                  // top-left
            bookmarkX + bookmarkWidth,  // top-right
            bookmarkX + bookmarkWidth,  // bottom-right
            centerX,                    // center notch point
            bookmarkX                   // bottom-left
        };
        const int yPoints[5] = {
            bookmarkY,                                // top-left
            bookmarkY,                                // top-right
            bookmarkY + bookmarkHeight,               // bottom-right
            bookmarkY + bookmarkHeight - notchDepth,  // center notch point
            bookmarkY + bookmarkHeight                // bottom-left
        };

        // Draw bookmark ribbon (inverted if selected)
        renderer.fillPolygon(xPoints, yPoints, 5, !bookSelected);
      }
    }

    // If buffer was restored, draw selection indicators if needed
    if (bufferRestored && bookSelected && coverRendered) {
      // Draw selection border (no bookmark inversion needed since cover has no bookmark)
      renderer.drawRect(bookX + 1, bookY + 1, bookWidth - 2, bookHeight - 2);
      renderer.drawRect(bookX + 2, bookY + 2, bookWidth - 4, bookHeight - 4);
    } else if (!coverRendered && !bufferRestored) {
      // Selection border already handled above in the no-cover case
    }
  }

  if (hasContinueReading) {
    const std::string& lastBookTitle = recentBooks[0].title;
    const std::string& lastBookAuthor = recentBooks[0].author;
    const std::string& lastBookSeries = recentBooks[0].series;

    // Invert text colors based on selection state:
    // - With cover: selected = white text on black box, unselected = black text on white box
    // - Without cover: selected = white text on black card, unselected = black text on white card

    auto lines = renderer.wrappedText(UI_12_FONT_ID, lastBookTitle.c_str(), bookWidth - 40, 3);

    // Book title text
    int totalTextHeight = renderer.getLineHeight(UI_12_FONT_ID) * static_cast<int>(lines.size());
    if (!lastBookAuthor.empty()) {
      totalTextHeight += renderer.getLineHeight(UI_10_FONT_ID) * 3 / 2;
    }
    if (!lastBookSeries.empty()) {
      totalTextHeight += renderer.getLineHeight(UI_10_FONT_ID);
    }

    // Vertically center the title block within the card
    int titleYStart = bookY + (bookHeight - totalTextHeight) / 2;

    const auto truncatedAuthor = lastBookAuthor.empty()
                                     ? std::string{}
                                     : renderer.truncatedText(UI_10_FONT_ID, lastBookAuthor.c_str(), bookWidth - 40);
    const auto truncatedSeries = lastBookSeries.empty()
                                     ? std::string{}
                                     : renderer.truncatedText(UI_10_FONT_ID, lastBookSeries.c_str(), bookWidth - 40);

    // If cover image was rendered, draw box behind title, author, and series
    if (coverRendered) {
      constexpr int boxPadding = 8;
      // Calculate the max text width for the box
      int maxTextWidth = 0;
      for (const auto& line : lines) {
        const int lineWidth = renderer.getTextWidth(UI_12_FONT_ID, line.c_str());
        if (lineWidth > maxTextWidth) {
          maxTextWidth = lineWidth;
        }
      }
      if (!truncatedAuthor.empty()) {
        const int authorWidth = renderer.getTextWidth(UI_10_FONT_ID, truncatedAuthor.c_str());
        if (authorWidth > maxTextWidth) {
          maxTextWidth = authorWidth;
        }
      }
      if (!truncatedSeries.empty()) {
        const int seriesWidth = renderer.getTextWidth(UI_10_FONT_ID, truncatedSeries.c_str());
        if (seriesWidth > maxTextWidth) {
          maxTextWidth = seriesWidth;
        }
      }

      const int boxWidth = maxTextWidth + boxPadding * 2;
      const int boxHeight = totalTextHeight + boxPadding * 2;
      const int boxX = rect.x + (rect.width - boxWidth) / 2;
      const int boxY = titleYStart - boxPadding;

      // Draw box (inverted when selected: black box instead of white)
      renderer.fillRect(boxX, boxY, boxWidth, boxHeight, bookSelected);
      // Draw border around the box (inverted when selected: white border instead of black)
      renderer.drawRect(boxX, boxY, boxWidth, boxHeight, !bookSelected);
    }

    for (const auto& line : lines) {
      renderer.drawCenteredText(UI_12_FONT_ID, titleYStart, line.c_str(), !bookSelected);
      titleYStart += renderer.getLineHeight(UI_12_FONT_ID);
    }

    if (!truncatedAuthor.empty()) {
      titleYStart += renderer.getLineHeight(UI_10_FONT_ID) / 2;
      renderer.drawCenteredText(UI_10_FONT_ID, titleYStart, truncatedAuthor.c_str(), !bookSelected);
      titleYStart += renderer.getLineHeight(UI_10_FONT_ID);
    }

    if (!truncatedSeries.empty()) {
      renderer.drawCenteredText(UI_10_FONT_ID, titleYStart, truncatedSeries.c_str(), !bookSelected);
    }

    // "Continue Reading" label at the bottom
    const int continueY = bookY + bookHeight - renderer.getLineHeight(UI_10_FONT_ID) * 3 / 2;
    if (coverRendered) {
      // Draw box behind "Continue Reading" text (inverted when selected: black box instead of white)
      const char* continueText = tr(STR_CONTINUE_READING);
      const int continueTextWidth = renderer.getTextWidth(UI_10_FONT_ID, continueText);
      constexpr int continuePadding = 6;
      const int continueBoxWidth = continueTextWidth + continuePadding * 2;
      const int continueBoxHeight = renderer.getLineHeight(UI_10_FONT_ID) + continuePadding;
      const int continueBoxX = rect.x + (rect.width - continueBoxWidth) / 2;
      const int continueBoxY = continueY - continuePadding / 2;
      renderer.fillRect(continueBoxX, continueBoxY, continueBoxWidth, continueBoxHeight, bookSelected);
      renderer.drawRect(continueBoxX, continueBoxY, continueBoxWidth, continueBoxHeight, !bookSelected);
      renderer.drawCenteredText(UI_10_FONT_ID, continueY, continueText, !bookSelected);
    } else {
      renderer.drawCenteredText(UI_10_FONT_ID, continueY, tr(STR_CONTINUE_READING), !bookSelected);
    }
  } else {
    // No book to continue reading
    const int y =
        bookY + (bookHeight - renderer.getLineHeight(UI_12_FONT_ID) - renderer.getLineHeight(UI_10_FONT_ID)) / 2;
    renderer.drawCenteredText(UI_12_FONT_ID, y, "No open book");
    renderer.drawCenteredText(UI_10_FONT_ID, y + renderer.getLineHeight(UI_12_FONT_ID), "Start reading below");
  }
}

void BaseTheme::drawButtonMenu(GfxRenderer& renderer, Rect rect, int buttonCount, int selectedIndex,
                               const std::function<std::string(int index)>& buttonLabel,
                               const std::function<UIIcon(int index)>& rowIcon) const {
  if (buttonCount <= 0 || rect.height <= 0) return;
  int rowHeight = BaseMetrics::values.menuRowHeight;
  int rowSpacing = BaseMetrics::values.menuSpacing;
  if (buttonCount > 0 && rect.height > 0) {
    const int defaultHeight = buttonCount * rowHeight + std::max(0, buttonCount - 1) * rowSpacing;
    if (defaultHeight > rect.height) {
      rowSpacing = std::max(0, (rect.height - buttonCount * rowHeight) / std::max(1, buttonCount - 1));
      if (buttonCount * rowHeight + std::max(0, buttonCount - 1) * rowSpacing > rect.height) {
        rowHeight = std::max(30, (rect.height - std::max(0, buttonCount - 1) * rowSpacing) / buttonCount);
      }
      if (buttonCount * rowHeight + std::max(0, buttonCount - 1) * rowSpacing > rect.height) {
        rowHeight = std::max(1, rect.height / buttonCount);
        rowSpacing = 0;
      }
    }
  }

  // Keep menu entries readable on short/landscape screens: move a window
  // around the selected item rather than shrinking text and icons into each other.
  const int minimumRowHeight = std::max(32, renderer.getLineHeight(UI_10_FONT_ID) + 8);
  int visibleCount = buttonCount;
  int firstVisible = 0;
  if (rowHeight < minimumRowHeight) {
    rowHeight = std::min(rect.height, minimumRowHeight);
    rowSpacing = 0;
    visibleCount = std::max(1, std::min(buttonCount, rect.height / rowHeight));
    firstVisible = std::max(0, std::min(selectedIndex - visibleCount / 2, buttonCount - visibleCount));
  }

  for (int slot = 0; slot < visibleCount; ++slot) {
    const int i = firstVisible + slot;
    const int tileY = rect.y + slot * (rowHeight + rowSpacing);

    const bool selected = selectedIndex == i;

    if (selected) {
      renderer.fillRect(rect.x + BaseMetrics::values.contentSidePadding, tileY,
                        rect.width - BaseMetrics::values.contentSidePadding * 2, rowHeight);
    } else {
      renderer.drawRect(rect.x + BaseMetrics::values.contentSidePadding, tileY,
                        rect.width - BaseMetrics::values.contentSidePadding * 2, rowHeight);
    }

    std::string labelStr = buttonLabel(i);
    const char* label = labelStr.c_str();
    const int textWidth = renderer.getTextWidth(UI_10_FONT_ID, label);
    const bool drawDropboxIcon = rowIcon && rowIcon(i) == UIIcon::Dropbox;
    constexpr int iconSize = 24;
    constexpr int iconGap = 8;
    const int groupWidth = textWidth + (drawDropboxIcon ? iconSize + iconGap : 0);
    const int groupX = rect.x + (rect.width - groupWidth) / 2;
    const int textX = groupX + (drawDropboxIcon ? iconSize + iconGap : 0);
    if (drawDropboxIcon) {
      const int iconY = tileY + (rowHeight - iconSize) / 2;
      if (selected)
        renderer.drawIconInverted(Dropbox24Icon, groupX, iconY, iconSize, iconSize);
      else
        renderer.drawIcon(Dropbox24Icon, groupX, iconY, iconSize, iconSize);
    }
    const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
    const int textY = tileY + (rowHeight - lineHeight) / 2;  // vertically centered assuming y is top of text
    // Invert text when the tile is selected, to contrast with the filled background
    renderer.drawText(UI_10_FONT_ID, textX, textY, label, selectedIndex != i);
  }
}

Rect BaseTheme::drawPopup(const GfxRenderer& renderer, const char* message, const bool overlayDisplayedFrame) const {
  // Re-seed the write buffer from the frame on screen so the box overlays current content, not the
  // stale two-refreshes-ago frame left by the last buffer swap. Compose-then-popup callers skip this.
  if (overlayDisplayedFrame) renderer.syncWriteBufferFromDisplayed();
  constexpr int margin = 15;
  constexpr int y = 60;
  const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, message, EpdFontFamily::BOLD);
  const int textHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int w = textWidth + margin * 2;
  const int h = textHeight + margin * 2;
  const int x = (renderer.getScreenWidth() - w) / 2;

  renderer.fillRect(x - 2, y - 2, w + 4, h + 4, true);  // frame thickness 2
  renderer.fillRect(x, y, w, h, false);

  const int textX = x + (w - textWidth) / 2;
  const int textY = y + margin - 2;
  renderer.drawText(UI_12_FONT_ID, textX, textY, message, true, EpdFontFamily::BOLD);
  renderer.displayBuffer();
  return Rect{x, y, w, h};
}

void BaseTheme::fillPopupProgress(const GfxRenderer& renderer, const Rect& layout, const int progress) const {
  // Every display swaps buffers. Preserve the visible popup before a partial update.
  renderer.syncWriteBufferFromDisplayed();
  constexpr int barHeight = 4;
  const int barWidth = layout.width - 30;  // twice the margin in drawPopup to match text width
  const int barX = layout.x + (layout.width - barWidth) / 2;
  const int barY = layout.y + layout.height - 10;

  int fillWidth = barWidth * progress / 100;

  renderer.fillRect(barX, barY, fillWidth, barHeight, true);

  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}

void BaseTheme::drawStatusBar(GfxRenderer& renderer, const float bookProgress, const int currentPage,
                              const int pageCount, std::string title, const int paddingBottom, const bool isStarred,
                              const std::string& printedPageLabel, const bool fillMargin,
                              const bool pageCountApproximate, const std::string& bookTitle,
                              const std::string& sectionTitle) const {
  // While a section is still being laid out the total page count is a byte-based estimate, shown
  // with a leading "~" so the reader knows it will firm up as the chapter finishes building.
  const char* pageCountPrefix = pageCountApproximate ? "~" : "";
  auto metrics = UITheme::getInstance().getMetrics();
  int orientedMarginTop, orientedMarginRight, orientedMarginBottom, orientedMarginLeft;
  renderer.getOrientedViewableTRBL(&orientedMarginTop, &orientedMarginRight, &orientedMarginBottom,
                                   &orientedMarginLeft);

  const auto screenHeight = renderer.getScreenHeight();
  const auto screenWidth = renderer.getScreenWidth();
  const int bottomInset = UITheme::getStatusBarBottomInset();
  const int lowerEdge = screenHeight - orientedMarginBottom - paddingBottom - bottomInset;
  // fillMargin: extend bar edge-to-edge under the bezel, adapted from upstream PR #2138
  const int barMarginLeft = fillMargin ? 0 : orientedMarginLeft;
  const int barMarginRight = fillMargin ? 0 : orientedMarginRight;
  const int progressBarMaxWidth = screenWidth - barMarginLeft - barMarginRight;

  auto drawPageBookmark = [&]() {
    if (!isStarred) return;

    // A compact ribbon anchored to the top-right corner of the readable area.
    // Keep the dimensions fixed so it stays clearly recognisable at every font
    // size without consuming an entire line of text.
    constexpr int bookmarkWidth = 28;
    constexpr int bookmarkHeight = 48;
    constexpr int notchDepth = 12;
    // X3 anchors the ribbon to the panel corner. The polygon scan skips its
    // minimum Y, so extend the top by one pixel to fill row zero.
    // X4 keeps the existing bezel compensation.
    const int bookmarkX = screenWidth - (renderer.isX3() ? 0 : orientedMarginRight) - bookmarkWidth;
    const int bookmarkY = renderer.isX3() ? -1 : orientedMarginTop + paddingBottom;
    const int centerX = bookmarkX + bookmarkWidth / 2;
    const int xPoints[5] = {bookmarkX, bookmarkX + bookmarkWidth, bookmarkX + bookmarkWidth, centerX, bookmarkX};
    const int yPoints[5] = {bookmarkY, bookmarkY, bookmarkY + bookmarkHeight, bookmarkY + bookmarkHeight - notchDepth,
                            bookmarkY + bookmarkHeight};
    renderer.fillPolygon(xPoints, yPoints, 5, true);
  };

  auto drawEdgeProgressBar = [&](const uint8_t progressBar, const uint8_t thickness, const bool topEdge) {
    const int barHeight = progressBarPixelHeight(progressBar, thickness, metrics);
    if (barHeight <= 0) {
      return;
    }
    const int progress = statusBarProgressPercent(progressBar, bookProgress, currentPage, pageCount);
    const int barWidth = progressBarMaxWidth * progress / 100;
    const int extraBottom = (!topEdge && fillMargin && bottomInset == 0) ? orientedMarginBottom - 1 : 0;
    const int y = topEdge ? orientedMarginTop + paddingBottom : lowerEdge - barHeight;
    renderer.fillRect(barMarginLeft, y, barWidth, barHeight + extraBottom, true);
  };

  // Draw progress bars first; status items are then placed inside the reserved band for their selected edge.
  drawEdgeProgressBar(reader_status_bar::effective().statusBarUpperProgressBar, reader_status_bar::effective().statusBarUpperProgressBarThickness, true);
  drawEdgeProgressBar(reader_status_bar::effective().statusBarLowerProgressBar, reader_status_bar::effective().statusBarLowerProgressBarThickness, false);

  // Legacy printed-page hints are deliberately ignored: these rows report
  // device pagination and independently selected chapter/book titles only.
  (void)printedPageLabel;
  const int fontId = UITheme::getStatusBarFontId();
  const int lineHeight = renderer.getLineHeight(fontId);
  const int rowLeft = orientedMarginLeft + metrics.statusBarHorizontalMargin + 6;
  const int rowRight = screenWidth - orientedMarginRight - metrics.statusBarHorizontalMargin - 6;
  constexpr int itemGap = 8;
  const auto onEdge = [](const uint8_t position, const bool top) {
    return UITheme::statusBarItemAtTop(position) == top;
  };
  const bool showBatteryPercentage =
      SETTINGS.hideBatteryPercentage == CrossPointSettings::HIDE_BATTERY_PERCENTAGE::HIDE_NEVER;
  const bool forcedTitle = !title.empty() && reader_status_bar::effective().statusBarTitle == CrossPointSettings::HIDE_TITLE;

  for (const bool top : {true, false}) {
    const bool showBattery = reader_status_bar::effective().statusBarBattery && onEdge(reader_status_bar::effective().statusBarBatteryPosition, top);
    const bool showClock = SETTINGS.useClock && reader_status_bar::effective().statusBarClock &&
                           onEdge(reader_status_bar::effective().statusBarClockPosition, top);
    const bool showCounter = reader_status_bar::effective().statusBarChapterPageCount &&
                             onEdge(reader_status_bar::effective().statusBarChapterPageCountPosition, top);
    const bool showPercent = reader_status_bar::effective().statusBarBookProgressPercentage &&
                             onEdge(reader_status_bar::effective().statusBarBookProgressPercentagePosition, top);
    // A nonempty chapter title also covers the automatic-page-turn countdown.
    const bool showTitle = !title.empty() && onEdge(reader_status_bar::effective().statusBarTitlePosition, top);
    const bool showBookTitle = reader_status_bar::effective().statusBarBookTitle && !bookTitle.empty() &&
                               onEdge(reader_status_bar::effective().statusBarBookTitlePosition, top);
    const bool showSectionTitle = reader_status_bar::effective().statusBarSectionTitle && !sectionTitle.empty() &&
                                  onEdge(reader_status_bar::effective().statusBarSectionTitlePosition, top);
    if (!showSectionTitle && !showBattery && !showClock && !showCounter && !showPercent && !showTitle && !showBookTitle) continue;

    const int adjacentProgressHeight =
        top ? UITheme::getProgressBarHeight(reader_status_bar::effective().statusBarUpperProgressBar,
                                            reader_status_bar::effective().statusBarUpperProgressBarThickness)
            : UITheme::getProgressBarHeight(reader_status_bar::effective().statusBarLowerProgressBar,
                                            reader_status_bar::effective().statusBarLowerProgressBarThickness);
    const int reservedItemsHeight =
        top ? UITheme::getStatusBarTopHeight(forcedTitle) - adjacentProgressHeight - UITheme::getStatusBarTopInset()
            : UITheme::getStatusBarBottomHeight(forcedTitle) - adjacentProgressHeight -
                  UITheme::getStatusBarBottomInset();
    const int textY = top ? orientedMarginTop + paddingBottom + adjacentProgressHeight + 1 + UITheme::getStatusBarTopInset()
                         : lowerEdge - adjacentProgressHeight - reservedItemsHeight + 1;

    struct SideItem {
      std::string text;
      bool battery;
      bool left;
      int width;
    };
    SideItem items[4];
    int itemCount = 0;
    if (showBattery) {
      const std::string percentageText = showBatteryPercentage
                                             ? std::to_string(powerManager.getBatteryPercentage()) + "%"
                                             : std::string();
      const int textWidth = percentageText.empty() ? 0 : BaseTheme::batteryPercentSpacing +
                                                         renderer.getTextWidth(fontId, percentageText.c_str());
      items[itemCount++] = {percentageText, true,
                            UITheme::statusBarItemAtLeft(reader_status_bar::effective().statusBarBatteryPosition, true),
                            metrics.batteryWidth + textWidth};
    }
    if (showClock) {
      char clockStr[16];
      HalClock::formatTime(clockStr, sizeof(clockStr), !SETTINGS.clockFormat12h);
      items[itemCount++] = {clockStr, false, UITheme::statusBarItemAtLeft(reader_status_bar::effective().statusBarClockPosition, true),
                            renderer.getTextWidth(fontId, clockStr)};
    }
    if (showCounter) {
      char counter[32];
      if(pageCount>0)snprintf(counter, sizeof(counter), "%d/%s%d", currentPage, pageCountPrefix, pageCount);
      else if(currentPage>0)snprintf(counter, sizeof(counter), "%d/…", currentPage);
      else snprintf(counter, sizeof(counter), "…");
      items[itemCount++] = {counter, false,
                            UITheme::statusBarItemAtLeft(reader_status_bar::effective().statusBarChapterPageCountPosition, false),
                            renderer.getTextWidth(fontId, counter)};
    }
    if (showPercent) {
      char percent[16];
      snprintf(percent, sizeof(percent), "%.0f%%", bookProgress);
      items[itemCount++] = {percent, false,
                            UITheme::statusBarItemAtLeft(reader_status_bar::effective().statusBarBookProgressPercentagePosition, false),
                            renderer.getTextWidth(fontId, percent)};
    }
    int leftWidth = 0, rightWidth = 0;
    for (int i = 0; i < itemCount; ++i) {
      int& width = items[i].left ? leftWidth : rightWidth;
      width += (width ? itemGap : 0) + items[i].width;
    }
    // All side selections remain deterministic. On very narrow layouts, omit
    // overflow rather than painting one group's text over the other group.
    int leftCursor = rowLeft;
    int rightCursor = std::max(rowLeft, rowRight - rightWidth);
    const int rightStart = rightCursor;
    for (int i = 0; i < itemCount; ++i) {
      const auto& item = items[i];
      int& cursor = item.left ? leftCursor : rightCursor;
      const int limit = item.left && rightWidth ? rightStart - itemGap : rowRight;
      if (cursor + item.width > limit) continue;
      if (item.battery) {
        const int iconTop = textY + std::max(0, (lineHeight - metrics.batteryHeight) / 2);
        GUI.drawBatteryLeft(renderer,
                            Rect{cursor, iconTop - 6, metrics.batteryWidth, metrics.batteryHeight}, false);
        if (!item.text.empty()) {
          renderer.drawText(fontId, cursor + metrics.batteryWidth + BaseTheme::batteryPercentSpacing,
                            textY, item.text.c_str());
        }
      } else {
        renderer.drawText(fontId, cursor, textY, item.text.c_str());
      }
      cursor += item.width + itemGap;
    }
    const int centreLeft = leftWidth ? std::min(rowRight, leftCursor) : rowLeft;
    const int centreRight = rightWidth ? std::max(rowLeft, rightStart - itemGap) : rowRight;
    auto drawCentredTitle = [&](const std::string& value, const int y, const int left, const int right) {
      const int space = right - left;
      if (space <= 0) return;
      const auto fitted = renderer.truncatedText(fontId, value.c_str(), space);
      const int width = renderer.getTextWidth(fontId, fitted.c_str());
      if (width > space) return;
      const int x = std::clamp((screenWidth - width) / 2, left, right - width);
      renderer.drawText(fontId, x, y, fitted.c_str());
    };
    int titleRow = 0;
    const auto drawTitleRow = [&](const std::string& value) {
      drawCentredTitle(value, textY + titleRow * lineHeight,
                       titleRow ? rowLeft : centreLeft, titleRow ? rowRight : centreRight);
      ++titleRow;
    };
    if (showBookTitle) drawTitleRow(bookTitle);
    if (showSectionTitle) drawTitleRow(sectionTitle);
    if (showTitle) {
      drawTitleRow(title);
    }
  }

  drawPageBookmark();
}

void BaseTheme::drawHelpText(const GfxRenderer& renderer, Rect rect, const char* label) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  auto truncatedLabel =
      renderer.truncatedText(SMALL_FONT_ID, label, rect.width - metrics.contentSidePadding * 2, EpdFontFamily::REGULAR);
  renderer.drawCenteredText(SMALL_FONT_ID, rect.y, truncatedLabel.c_str());
}

void BaseTheme::drawTextField(const GfxRenderer& renderer, Rect rect, const int textWidth, bool cursorMode,
                              int contentStartX, int contentWidth) const {
  (void)textWidth;
  (void)contentStartX;
  (void)contentWidth;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int bracketHeight = lineHeight;
  const int fieldLeft = rect.x + 15;
  const int fieldRight = rect.x + rect.width - 15;
  const int topY = rect.y - 7;
  const int bottomY = rect.y + rect.height + lineHeight + 7;
  const int tickLen = bracketHeight / 2;
  const int thickness = cursorMode ? 3 : 1;

  renderer.fillRect(fieldLeft, topY, thickness, bottomY - topY + 1, true);
  renderer.drawLine(fieldLeft, topY, fieldLeft + tickLen, topY, thickness, true);
  renderer.drawLine(fieldLeft, bottomY, fieldLeft + tickLen, bottomY, thickness, true);

  renderer.fillRect(fieldRight - thickness + 1, topY, thickness, bottomY - topY + 1, true);
  renderer.drawLine(fieldRight, topY, fieldRight - tickLen, topY, thickness, true);
  renderer.drawLine(fieldRight, bottomY, fieldRight - tickLen, bottomY, thickness, true);
}

void BaseTheme::drawKeyboardKey(const GfxRenderer& renderer, Rect rect, const char* label, const bool isSelected,
                                const char* secondaryLabel, const KeyboardKeyType keyType,
                                const bool inactiveSelection) const {
  if (isSelected) {
    if (inactiveSelection) {
      renderer.drawRect(rect.x, rect.y, rect.width, rect.height, 2, true);
    } else if (keyType == KeyboardKeyType::Disabled) {
      renderer.fillRectDither(rect.x, rect.y, rect.width, rect.height, Color::LightGray);
    } else {
      renderer.fillRect(rect.x, rect.y, rect.width, rect.height, true);
    }
  } else if (keyType == KeyboardKeyType::Shift || keyType == KeyboardKeyType::Mode || keyType == KeyboardKeyType::Del ||
             keyType == KeyboardKeyType::Space || keyType == KeyboardKeyType::Ok ||
             keyType == KeyboardKeyType::Disabled) {
    renderer.drawRect(rect.x, rect.y, rect.width, rect.height);
  }

  const bool invert = isSelected && !inactiveSelection && keyType != KeyboardKeyType::Disabled;

  if (keyType == KeyboardKeyType::Space) {
    const int lineHalfWidth = rect.width * 3 / 10;
    const int centerX = rect.x + rect.width / 2;
    const int lineY = rect.y + rect.height / 2 + 3;
    renderer.drawLine(centerX - lineHalfWidth, lineY, centerX + lineHalfWidth, lineY, 3, !invert);
    return;
  }

  if (keyType == KeyboardKeyType::Del) {
    const int centerX = rect.x + rect.width / 2;
    const int centerY = rect.y + rect.height / 2;
    const int arrowLen = rect.width / 4;
    const int arrowHead = arrowLen / 2;
    renderer.drawLine(centerX - arrowLen / 2, centerY, centerX + arrowLen / 2, centerY, 3, !invert);
    renderer.drawLine(centerX - arrowLen / 2, centerY, centerX - arrowLen / 2 + arrowHead, centerY - arrowHead, 3,
                      !invert);
    renderer.drawLine(centerX - arrowLen / 2, centerY, centerX - arrowLen / 2 + arrowHead, centerY + arrowHead, 3,
                      !invert);
    return;
  }

  const bool hasSecondary = secondaryLabel != nullptr && secondaryLabel[0] != '\0';
  const int primaryOffset = 0;
  const int itemWidth = renderer.getTextWidth(UI_12_FONT_ID, label);
  const int textX = rect.x + (rect.width - itemWidth) / 2;
  const int textY = rect.y + (rect.height - renderer.getLineHeight(UI_12_FONT_ID)) / 2 + primaryOffset;

  if (hasSecondary) {
    const int secWidth = renderer.getTextWidth(SMALL_FONT_ID, secondaryLabel);
    renderer.drawText(SMALL_FONT_ID, rect.x + rect.width - secWidth - 1, rect.y, secondaryLabel, !invert);
  }

  renderer.drawText(UI_12_FONT_ID, textX, textY, label, !invert);
}
