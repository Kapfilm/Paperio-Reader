#include "activities/games/textadv/CommandChipLayout.h"
#include "activities/games/textadv/TextAdventureChoiceOrder.h"
#include "activities/games/textadv/ZorkCommandActions.h"
#include <GfxRenderer.h>
#include "UiFonts.h"
#include "fontIds.h"
#include <cassert>
#include <climits>
#include <iostream>
#include <string>
#include <vector>

using textadv_ui::chips::layout;
static void bounds(const textadv_ui::chips::Layout& result, int width, int height, size_t count) {
  assert(result.fits && result.labelsFit && result.boxes.size() == count);
  for (size_t i = 0; i < result.boxes.size(); ++i) {
    const auto& box = result.boxes[i];
    assert(box.x >= 0 && box.y >= 0 && box.width >= 0 && box.height > 0);
    assert(box.x + box.width <= width && box.y + box.height <= height && !box.truncated);
    if (i) {
      const auto& before = result.boxes[i - 1];
      assert(box.y > before.y || (box.y == before.y && box.x >= before.x + before.width));
    }
  }
}
int main() {
  assert(layout(0, 0, {}, 0).fits);
  auto exact = layout(100, 20, {40, 40}, 12, 5, 4, 0);
  bounds(exact, 100, 20, 2);
  assert(exact.rows == 1 && exact.boxes[1].x == 50);
  auto wrapped = layout(100, 46, {34, 34, 34}, 12, 5, 4, 6);
  bounds(wrapped, 100, 46, 3);
  assert(wrapped.rows == 2 && wrapped.boxes.back().y == 26);
  // Two exact-width chips plus a gap need separate lines; no overflow item is hidden.
  auto overflow = layout(100, 20, {90, 90}, 12, 5, 4, 6);
  assert(!overflow.fits && overflow.boxes.size() == 2 && overflow.requiredHeight == 46);
  auto longWord = layout(100, 20, {120}, 12, 5, 4, 6);
  assert(longWord.fits && !longWord.labelsFit && longWord.boxes[0].truncated && longWord.boxes[0].width == 100);
  auto invalid = layout(0, 20, {10, 20}, 12);
  assert(!invalid.fits && invalid.boxes.size() == 2);
  auto huge = layout(100, 20, {INT_MAX, INT_MAX}, INT_MAX, INT_MAX, INT_MAX, INT_MAX);
  assert(!huge.fits && !huge.labelsFit && huge.requiredHeight == INT_MAX && huge.boxes.size() == 2);
  auto dense = layout(448, 400, std::vector<int>(80, 500), 16, 1, 1, 2, 110);
  assert(dense.fits && !dense.labelsFit && dense.rows == 20 && dense.boxes.size() == 80);
  for (size_t i = 0; i < dense.boxes.size(); ++i) {
    const auto& box = dense.boxes[i];
    assert(box.x + box.width <= 448 && box.y + box.height <= 400 && box.truncated);
    assert(box.y == int(i / 4) * 20 && box.x == int(i % 4) * 112);
  }

  // A generous layout would incorrectly shrink these words. Tighter padding
  // fits the larger face with the exact same labels and reading order.
  const std::vector<textadv_ui::chips::FontMetrics> largerWords = {
      {12, 30, {130, 130, 130, 130, 130, 130}},
      {10, 24, {100, 100, 100, 100, 100, 100}}};
  assert(!layout(448, 66, largerWords[0].widths, 30, 7, 3, 5).fits);
  const auto packedLarge = textadv_ui::chips::fitLargest(448, 66, largerWords);
  assert(packedLarge.found && packedLarge.font == 12);
  bounds(packedLarge.cards, 448, 66, 6);
  assert(packedLarge.paddingY == 1 && packedLarge.gap == 2);
  const auto shorterArea = textadv_ui::chips::fitLargest(448, 54, largerWords);
  assert(shorterArea.found && shorterArea.font == 10);
  bounds(shorterArea.cards, 448, 54, 6);
  // Space recovered from an unused draft line promotes the face again.
  const auto recoveredArea = textadv_ui::chips::fitLargest(448, 90, largerWords);
  assert(recoveredArea.found && recoveredArea.font == 12);
  assert(!textadv_ui::chips::fitLargest(448, 10, largerWords).found);
  assert(!textadv_ui::chips::fitLargest(448, 100, {{12, 30, {500}}}).found);

  const auto variable = textadv_ui::chips::multilineLayout(100, 70, {{40}, {30, 35}, {40}}, 12, 3, 2, 4);
  bounds(variable, 100, 70, 3);
  assert(variable.boxes[1].height == 28 && variable.boxes[2].y == 32);
  const auto wideWord = textadv_ui::chips::wrapLabel("unbreakable word", 3,
      [](const std::string& value){ return int(value.size()); });
  assert((wideWord == std::vector<std::string>{"unbreakable", "word"}));
  assert(!textadv_ui::chips::multilineLayout(10, 100, {{20}}, 12).labelsFit);
  const auto multilineOverflow=textadv_ui::chips::multilineLayout(INT_MAX,INT_MAX,{{1,1}},INT_MAX);
  assert(!multilineOverflow.labelsFit);

  const std::vector<std::string> actions = {"Отправить команду", "Клавиатура", "Стереть слово", "Очистить команду",
      "Осмотреться", "Инвентарь", "Взять", "Оставить", "Положить", "Осмотреть", "Открыть", "Закрыть", "Прочитать",
      "Включить", "Выключить", "Дать", "Ждать", "Да", "Нет"};
  const std::vector<std::string> directions = {"Отправить команду", "Клавиатура", "Стереть слово", "Очистить команду",
      "Север", "Юг", "Запад", "Восток", "Северо-восток", "Северо-запад", "Юго-восток", "Юго-запад",
      "Вверх", "Вниз", "Внутрь", "Наружу"};
  std::vector<std::string> words = {"Отправить команду", "Клавиатура", "Стереть слово", "Очистить команду",
      "почтовый ящик", "белый дом", "лес", "окно", "кухня", "бутылка", "вода", "мешок", "перец", "стол",
      "гостиная", "фонарь", "меч", "ковёр", "люк", "витрина", "трофеи", "дверь", "надпись", "тролль",
      "топор", "лестница", "подвал", "темнота", "проход", "плотина", "затворы", "колпачок", "болт",
      "путеводитель", "отвёртка", "ключ", "тюбик", "клей", "кнопка", "мастерская", "в", "на", "из", "с", "к", "всё"};
  // Exercise the 70-word source limit using realistic short translated labels.
  const std::vector<std::string> shortLabels = {"свет", "река", "камень", "путь", "яма", "дух", "мост", "лодка",
      "цепь", "вор", "гру", "звон", "свеча", "книга", "соль", "огонь", "земля", "голос", "вход", "выход",
      "пещера", "скала", "ручей", "ветер", "листок", "яйцо", "гнездо", "птица", "цвет", "взять"};
  words.insert(words.end(), shortLabels.begin(), shortLabels.end());
  // 398px is the smallest chip area: Lyra header, enlarged command font,
  // three draft lines, two selected-label lines and all footer hints reserved.
  std::vector<std::string> actionPages[3];
  for(int page=0;page<3;++page){
    actionPages[page]={"Отправить","Клавиатура","Стереть слово","Очистить","Ещё действия 1/3"};
    const std::vector<textadv_ui::zorkcommands::Action> allActions(std::begin(textadv_ui::zorkcommands::Actions), std::end(textadv_ui::zorkcommands::Actions));
    const auto ordered = textadv_ui::choiceorder::actionsForPage(allActions, page,
        [](const auto& action) { return std::string_view(action.word); }, [](const auto& action) { return action.page; });
    for(const auto& item : ordered) actionPages[page].push_back(item.label);
  }
  const std::vector<std::string>* scenarios[] = {&actions,&directions,&words,&actionPages[0],&actionPages[1],&actionPages[2]};
  GfxRenderer renderer;
  int cases = 0;
  for (uint8_t size : {UiTextSize::Normal, UiTextSize::Medium, UiTextSize::Enlarged}) {
    for (bool bold : {false, true}) {
      registerUiFonts(renderer);
      applyUiTextSize(renderer, size, bold);
      int totalTabWidth = 0;
      for (const auto* caption : {"Действия", "Слова", "Направления", "Карта"}) {
        int width = 0, height = 0;
        renderer.fonts.at(UI_HINT_FONT_ID).getTextDimensions(caption, &width, &height);
        totalTabWidth += width + 16;
      }
      assert(totalTabWidth + 18 <= 448);
      int footerWidth = 0, footerHeight = 0;
      renderer.fonts.at(UI_HINT_FONT_ID).getTextDimensions(
          "Удерж.: Выбор — отправить, Назад — стереть", &footerWidth, &footerHeight);
      assert(footerWidth <= 448);
      if (!bold) {
        std::cout << "size=" << int(size);
        for (int fontId : {UI_10_FONT_ID, STATUS_LARGE_FONT_ID, UI_HINT_FONT_ID}) {
          const auto* data = renderer.fonts.at(fontId).getData();
          std::cout << " font=" << fontId << " line=" << int(data->advanceY)
                    << " ascender=" << data->ascender << " descender=" << data->descender;
        }
        std::cout << '\n';
      }
      for (const auto* labels : scenarios) {
        std::vector<textadv_ui::chips::FontMetrics> fontOptions;
        for (int fontId : {UI_12_FONT_ID, UI_10_FONT_ID, STATUS_LARGE_FONT_ID, UI_HINT_FONT_ID}) {
          const auto& font = renderer.fonts.at(fontId);
          textadv_ui::chips::FontMetrics option;
          option.id = fontId;
          option.lineHeight = font.getData()->advanceY;
          for (const auto& label : *labels) {
            int width = 0, height = 0;
            font.getTextDimensions(label.c_str(), &width, &height);
            option.widths.push_back(width);
          }
          fontOptions.push_back(std::move(option));
        }
        for (int areaHeight : {398, 460, 510}) {
          const auto chosen = textadv_ui::chips::fitLargest(448, areaHeight, fontOptions);
          if (!chosen.found) continue;  // Dense overflow is covered below.
          bounds(chosen.cards, 448, areaHeight, labels->size());
          // A chosen small face is valid only when every larger candidate
          // fails even with the tightest supported spacing.
          for (const auto& option : fontOptions) {
            if (option.id == chosen.font) break;
            const auto tight = layout(448, areaHeight, option.widths, option.lineHeight, 3, 1, 2);
            assert(!tight.fits || !tight.labelsFit);
          }
        }
        bool fitted = false;
        for (int fontId : {UI_10_FONT_ID, STATUS_LARGE_FONT_ID, UI_HINT_FONT_ID}) {
          const auto& font = renderer.fonts.at(fontId);
          std::vector<int> widths;
          for (const auto& label : *labels) {
            int w = 0, h = 0;
            font.getTextDimensions(label.c_str(), &w, &h);
            widths.push_back(w);
          }
          const auto result = layout(448, 398, widths, font.getData()->advanceY, 7, 3, 5);
          if (result.fits && result.labelsFit) {
            bounds(result, 448, 398, labels->size());
            fitted = true;
            break;
          }
        }
        if (!fitted) {
          const auto& font = renderer.fonts.at(UI_HINT_FONT_ID);
          const int rowHeight = font.getData()->advanceY + 2;
          const int maxRows = (398 + 2) / (rowHeight + 2);
          const int columns = (int(labels->size()) + maxRows - 1) / maxRows;
          const int cap = (448 - (columns - 1) * 2) / columns;
          std::vector<int> widths;
          for (const auto& label : *labels) {
            int w = 0, h = 0;
            font.getTextDimensions(label.c_str(), &w, &h);
            widths.push_back(w);
          }
          const auto compact = layout(448, 398, widths, font.getData()->advanceY, 1, 1, 2, cap);
          assert(compact.fits && compact.boxes.size() == labels->size());
          for (const auto& box : compact.boxes)
            assert(box.x + box.width <= 448 && box.y + box.height <= 398);
          fitted = true;
        }
        assert(fitted);
        ++cases;
      }
      const std::vector<std::string> photoWords = {"Отправить", "Клавиатура", "Стереть слово", "Очистить",
          "вода", "белые скалы", "красный буй", "волшебная лодка", "река", "ручной воздушный насос",
          "большой изумруд", "прекрасный скарабей с драгоценными камнями", "лопата", "латунный фонарь",
          "бежевая этикетка", "Связки: в, с помощью…"};
      std::vector<textadv_ui::chips::MultilineFontMetrics> multilineFonts;
      for (int fontId : {UI_12_FONT_ID, UI_10_FONT_ID, STATUS_LARGE_FONT_ID, UI_HINT_FONT_ID}) {
        const auto& font = renderer.fonts.at(fontId);
        const auto measure = [&](const std::string& text){ int w=0,h=0; font.getTextDimensions(text.c_str(),&w,&h);return w; };
        textadv_ui::chips::MultilineFontMetrics option;
        option.id=fontId;option.lineHeight=font.getData()->advanceY;
        for (const auto& label : photoWords) {
          const auto lines=textadv_ui::chips::wrapLabel(label,434,measure);
          std::string joined;std::vector<int> widths;
          for(const auto& line:lines){if(!joined.empty())joined+=' ';joined+=line;widths.push_back(measure(line));}
          assert(joined==label);option.lineWidths.push_back(std::move(widths));
        }
        multilineFonts.push_back(std::move(option));
      }
      const auto photoFit=textadv_ui::chips::fitLargestMultiline(448,460,multilineFonts);
      assert(photoFit.found && photoFit.font==UI_12_FONT_ID);
      bounds(photoFit.cards,448,460,photoWords.size());
      assert(multilineFonts.front().lineWidths[11].size()>1);
      std::cout<<"Photo words: size="<<int(size)<<" bold="<<bold<<" font=UI_12 rows="<<photoFit.cards.rows<<" height="<<photoFit.cards.requiredHeight<<"/460\n";

      // Fixed action-size font: large inventories must get more pages,
      // never a smaller face, missing objects, or overlapping the footer.
      const auto& pageFont = renderer.fonts.at(UI_10_FONT_ID);
      const auto pageMeasure = [&](const std::string& text) {
        int w=0,h=0; pageFont.getTextDimensions(text.c_str(),&w,&h); return w;
      };
      std::vector<std::string> inventory(photoWords.begin(),photoWords.begin()+4);
      for (int i=0;i<70;++i) inventory.push_back(photoWords[4+i%12]);
      for (int available : {300,398,460}) {
        const auto pageLayout = [&](const std::vector<std::string>& labels) {
          std::vector<std::vector<int>> rows;
          for(const auto& label:labels) {
            std::vector<int> widths;
            for(const auto& line:textadv_ui::chips::wrapLabel(label,434,pageMeasure)) widths.push_back(pageMeasure(line));
            rows.push_back(std::move(widths));
          }
          return textadv_ui::chips::multilineLayout(448,available,rows,pageFont.getData()->advanceY);
        };
        const auto pages=textadv_ui::chips::paginate(inventory,4,std::string("Ещё слова 999/999"),
            [&](const std::vector<std::string>& labels){return pageLayout(labels).fits;});
        assert(pages.size()>1);
        std::vector<std::string> recovered(inventory.begin(),inventory.begin()+4);
        for(size_t i=0;i<pages.size();++i) {
          auto labels=pages[i];
          assert(labels.size()>4 && std::equal(labels.begin(),labels.begin()+4,inventory.begin()));
          recovered.insert(recovered.end(),labels.begin()+4,labels.end());
          labels.insert(labels.begin()+4,"Ещё слова "+std::to_string(i+1)+"/"+std::to_string(pages.size()));
          bounds(pageLayout(labels),448,available,labels.size());
        }
        assert(recovered==inventory);
      }

      // Worst legal composer population: 70 context words, six prepositions,
      // four utilities. Even when every label is long, every card stays visible.
      const auto& compactFont = renderer.fonts.at(UI_HINT_FONT_ID);
      int longWidth = 0, longHeight = 0;
      compactFont.getTextDimensions("противопаводковая плотина", &longWidth, &longHeight);
      const int maxRows = (398 + 2) / (compactFont.getData()->advanceY + 4);
      const int columns = (80 + maxRows - 1) / maxRows;
      const int cap = (448 - (columns - 1) * 2) / columns;
      const auto worst = layout(448, 398, std::vector<int>(80, longWidth),
                                compactFont.getData()->advanceY, 3, 1, 2, cap);
      assert(worst.fits && worst.boxes.size() == 80);
      for (const auto& box : worst.boxes) {
        assert(box.x >= 0 && box.y >= 0 && box.x + box.width <= 448 && box.y + box.height <= 398);
        assert(box.truncated);
      }
    }
  }
  std::cout << "PASS: chip geometry, overflow retention, oversized labels, and " << cases
            << " actual-font layouts across all interface sizes/styles\n";
}
