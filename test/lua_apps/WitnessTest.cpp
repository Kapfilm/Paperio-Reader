#include <gtest/gtest.h>
#include "activities/games/apps/LuaGameRuntime.h"
#include <GfxRenderer.h>
#include "UiFonts.h"
#include "fontIds.h"
#include <Utf8.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <filesystem>

namespace {
using Vm = paperio_apps::LuaGameRuntime;
using Draw = paperio_apps::DrawCommand;

int fontId(int code) {
  if (code == 1) return UI_12_FONT_ID;
  if (code == 3 || code == 4) return UI_HINT_FONT_ID;
  if (code == 5) return STATUS_LARGE_FONT_ID;
  return UI_10_FONT_ID;
}

struct App {
  Vm vm;
  GfxRenderer renderer;
  std::map<std::string, std::string> disk;
  std::string error;
  bool fail = false;

  App() {
    registerUiFonts(renderer);
    applyUiTextSize(renderer, UiTextSize::Normal, false);
    vm.setTextWidth([&](const std::string& text, int f) {
      int width = 0, height = 0;
      renderer.fonts.at(fontId(f)).getTextDimensions(text.c_str(), &width, &height);
      return f == 4 ? int(std::lround(width * .5)) : width;
    });
    vm.setLineHeight([&](int f) {
      int n = renderer.fonts.at(fontId(f)).getData()->advanceY;
      return f == 4 ? int(std::lround(n * .5)) : n;
    });
    vm.setTextHeight([&](int f) {
      int n = renderer.fonts.at(fontId(f)).getData()->ascender;
      return f == 4 ? int(std::lround(n * .5)) : n;
    });
    vm.setStorage([&](const std::string& key) { return disk[key]; },
                  [&](const std::string& key, const std::string& value) {
                    if (fail) return false;
                    disk[key] = value;
                    return true;
                  });
  }

  void boot() {
    std::ifstream f(WITNESS_SOURCE_PATH, std::ios::binary);
    const std::string source{std::istreambuf_iterator<char>(f), {}};
    ASSERT_TRUE(vm.load(source, error)) << error;
  }
  void load(const std::string& saved = "", bool resume = false) {
    boot();
    ASSERT_TRUE(vm.init(saved, resume, error)) << error;
  }

  void event(const std::string& key) { ASSERT_TRUE(vm.event(key, error)) << key << ": " << error; }
  void render() { ASSERT_TRUE(vm.render(480, 800, error)) << error; }
  std::string saved() {
    std::string bytes;
    EXPECT_TRUE(vm.serialize(bytes, error)) << error;
    return bytes;
  }
};

void checkFrame(const App& app) {
  ASSERT_LE(app.vm.frame().size(), 1024u);
  bool hasText = false;
  for (const auto& c : app.vm.frame()) {
    SCOPED_TRACE(c.text);
    using K = Draw::Kind;
    int w = 0, h = 0;
    if (c.kind == K::Text) {
      hasText = true;
      const auto& font = app.renderer.fonts.at(fontId(c.font));
      font.getTextDimensions(c.text.c_str(), &w, &h);
      const float scale = c.font == 4 ? .5f : 1.f;
      EXPECT_GE(c.x, 0);
      EXPECT_GE(c.y, 0);
      EXPECT_LE(c.x + int(std::ceil(w * scale)), 480);
      EXPECT_LE(c.y + int(std::ceil(font.getData()->advanceY * scale)), 744);
      auto cur = reinterpret_cast<const unsigned char*>(c.text.c_str());
      while (*cur) {
        auto code = utf8NextCodepoint(&cur);
        EXPECT_NE(font.getGlyph(code), nullptr) << code;
      }
    } else if (c.kind == K::Line) {
      EXPECT_GE(std::min(c.x, c.x2), 0);
      EXPECT_GE(std::min(c.y, c.y2), 0);
      EXPECT_LT(std::max(c.x, c.x2), 480);
      EXPECT_LT(std::max(c.y, c.y2), 744);
    } else if (c.kind == K::Circle) {
      EXPECT_GE(c.x-c.r, 0);
      EXPECT_GE(c.y-c.r, 0);
      EXPECT_LT(c.x+c.r, 480);
      EXPECT_LT(c.y+c.r, 744);
    } else if (c.kind == K::Rect || c.kind == K::Bitmap) {
      EXPECT_GE(c.x, 0);
      EXPECT_GE(c.y, 0);
      EXPECT_LE(c.x + c.w, 480);
      EXPECT_LE(c.y + c.h, 744);
    } else if (c.kind == K::Hints) {
      const auto& font = app.renderer.fonts.at(COMPACT_BUTTON_FONT_ID);
      for (const auto& t : c.hints) {
        font.getTextDimensions(t.c_str(), &w, &h);
        EXPECT_LE(w, 108) << t;
      }
    } else if (c.kind == K::Header) {
      app.renderer.fonts.at(UI_12_FONT_ID).getTextDimensions(c.text.c_str(), &w, &h);
      EXPECT_LE(w, 448);
    }
  }
  EXPECT_TRUE(hasText);
}
std::ifstream records() {
  return std::ifstream(std::filesystem::path(WITNESS_SOURCE_PATH).parent_path() / "data.txt");
}

std::string keyFor(int id) {
  return "W2:" + std::to_string(id) + ":";
}

void menu(App& app, int item) {
  app.event("back");
  for (int k = 1; k < item; ++k) app.event("down");
  app.event("confirm");
}

void move(App& app, int n, int from, int to) {
  for (int k = (to/n-from/n+n)%n; k; --k) app.event("down");
  for (int k = (to%n-from%n+n)%n; k; --k) app.event("right");
}

void place(App& app, int person) {
  app.event("confirm");
  for (int j = 0; j < person; ++j) app.event("down");
  app.event("confirm");
}

void frame(App& app) {
  app.render();
  checkFrame(app);
}

}  // namespace

TEST(Witness, AllBoardsFitEveryInterfaceSize) {
  App app;
  app.load();
  for (uint8_t size : {UiTextSize::Normal, UiTextSize::Medium, UiTextSize::Enlarged}) {
    for (bool bold : {false, true}) {
      applyUiTextSize(app.renderer, size, bold);
      auto cases = records();
      for (int id = 1; id <= 600; ++id) {
        SCOPED_TRACE(std::to_string(size) + "/" + std::to_string(bold) + "/" + std::to_string(id));
        std::string record;
        ASSERT_TRUE(std::getline(cases, record));
        const int n = 5 + (id-1)/200;
        const int clues = (int(record.size()) - 1 - 2*n*n - 2*n) / 3;
        ASSERT_GT(clues, 0);
        const auto save = keyFor(id);
        ASSERT_TRUE(app.vm.init(save, false, app.error)) << app.error;
        ASSERT_EQ(app.saved().find(save), 0u);
        frame(app);
        EXPECT_EQ(app.vm.requestedHolds(), 1);
        app.event("long_confirm");
        for (int k = 0; k < clues; ++k) {
          SCOPED_TRACE(k);
          app.event("confirm");
          frame(app);
          ASSERT_FALSE(HasFailure());
          app.event("down");
        }
        app.event("back");
        menu(app, 6);
        frame(app);
        ASSERT_FALSE(HasFailure());
      }
    }
  }
}

TEST(Witness, SolveEveryCaseWithRealButtons) {
  App app;
  app.load();
  auto cases = records();
  for (int id = 1; id <= 600; ++id) {
    SCOPED_TRACE(id);
    std::string record;
    ASSERT_TRUE(std::getline(cases, record));
    const int n = 5 + (id - 1) / 200;
    const auto key = keyFor(id);
    ASSERT_TRUE(app.vm.init(key, false, app.error)) << app.error;
    auto position = [&](int person) {
      const int offset = 1 + n*n + 2*person;
      return (record.at(offset)-'1')*n + record.at(offset+1)-'1';
    };
    const auto victimRoom = record.at(1+position(n-1));
    int pos = 0, culprit = -1;
    for (int i = 0; i < n; ++i) {
      const int cell = position(i);
      ASSERT_LT(record.at(1+n*n+2*n+cell), '3');
      if (i != n-1 && record.at(1+cell) == victimRoom) {
        ASSERT_EQ(culprit, -1);
        culprit = i;
      }
      move(app, n, pos, cell);
      place(app, i);
      pos = cell;
    }
    ASSERT_NE(culprit, -1);
    ASSERT_EQ(app.saved().at(key.size()+id-1), '0');
    frame(app);
    const auto completedBoard = app.saved();
    menu(app, 5);
    for (int i=0; i<(culprit+1)%(n-1); ++i) app.event("down");
    app.event("confirm");
    ASSERT_EQ(app.saved(), completedBoard);
    frame(app);
    menu(app, 5);
    for (int i=0; i<culprit; ++i) app.event("down");
    frame(app);
    app.event("confirm");
    auto saved = app.saved();
    ASSERT_EQ(saved.at(key.size()+id-1), '1');
    ASSERT_TRUE(app.vm.init(saved, true, app.error)) << app.error;
    ASSERT_EQ(app.saved(), saved);
    frame(app);
    app.event("confirm");
    ASSERT_EQ(app.saved().find(keyFor(id%600+1)), 0u);
    ASSERT_FALSE(HasFailure());
  }
}

TEST(Witness, UndoCluesResumeAndSwitch) {
  App app;
  app.load();
  app.event("back");
  const auto start = app.saved();
  place(app, 5); // Exclusion marks are legal even on furniture.
  const auto marked = app.saved();
  EXPECT_NE(marked, start);
  app.event("undo");
  EXPECT_EQ(app.saved(), start);
  place(app, 5);
  app.event("long_confirm");
  app.event("confirm");
  app.event("back");
  const auto struck = app.saved();
  EXPECT_NE(struck, marked);
  App restored;
  restored.load(struck, true);
  ASSERT_EQ(restored.saved(), struck);
  auto change = [&](const char* direction) {
    menu(restored, 4);
    for (auto key : {"confirm", direction, "confirm"}) restored.event(key);
  };
  restored.fail = true;
  change("down");
  EXPECT_EQ(restored.saved(), struck);
  restored.fail = false;
  change("down");
  EXPECT_EQ(restored.saved().find(keyFor(2)), 0u);
  restored.event("confirm");
  change("up");
  EXPECT_EQ(restored.saved(), struck);
  restored.event("long_back");
  EXPECT_TRUE(restored.vm.exitRequested());
}

TEST(Witness, PreserveLegacySaveBeforeMigration) {
  const auto progress = "1" + std::string(599, '0');
  const auto legacy = "W1:2:" + progress + ":x" + std::string(24, '0') + ":1:2:1:" + std::string(25, '0');
  App app;
  app.boot();
  app.fail = true;
  ASSERT_FALSE(app.vm.init(legacy, true, app.error));
  EXPECT_TRUE(app.disk["legacy-w1"].empty());
  app.fail = false;
  ASSERT_TRUE(app.vm.init(legacy, true, app.error)) << app.error;
  EXPECT_EQ(app.disk["legacy-w1"], legacy);
  auto updated = app.saved();
  EXPECT_EQ(updated.find("W2:"), 0u);
  ASSERT_TRUE(app.vm.init(updated, true, app.error));
  EXPECT_EQ(app.disk["legacy-w1"], legacy);
}

TEST(Witness, FurnitureAndIncompleteBoards) {
  App app;
  app.load();
  auto cases = records();
  for (int id = 1; id <= 600; ++id) {
    SCOPED_TRACE(id);
    std::string record;
    ASSERT_TRUE(std::getline(cases, record));
    const int n = 5 + (id-1)/200;
    const auto furniture = record.substr(1+n*n+2*n, n*n);
    const auto blocked = furniture.find_first_of("345");
    if (blocked == std::string::npos) continue;
    ASSERT_TRUE(app.vm.init(keyFor(id), false, app.error)) << app.error;
    move(app, n, 0, blocked);
    auto before = app.saved();
    place(app, 0);
    ASSERT_EQ(app.saved(), before);
    frame(app);
    menu(app, 5);
    ASSERT_EQ(app.saved(), before);
    frame(app);
    ASSERT_FALSE(HasFailure());
  }
}

TEST(Witness, MenusAndReferencePagesFit) {
  for (auto size : {UiTextSize::Normal, UiTextSize::Medium, UiTextSize::Enlarged}) {
    for (bool bold : {false, true}) {
      App app;
      applyUiTextSize(app.renderer, size, bold);
      app.load();
      frame(app);
      for (int id : {1, 200, 201, 400, 401, 600}) {
        SCOPED_TRACE(std::to_string(size) + "/" + std::to_string(bold) + "/" + std::to_string(id));
        for (int item = 1; item <= 10; ++item) {
          SCOPED_TRACE(item);
          ASSERT_TRUE(app.vm.init(keyFor(id), false, app.error)) << app.error;
          app.event("back");
          for (int i = 1; i < item; ++i) app.event("down");
          frame(app);
          if (item == 10) continue;
          app.event("confirm");
          frame(app);
          if (item == 1 || item == 4 || item == 7) {
            app.event("confirm");
            frame(app);
          }
          ASSERT_FALSE(HasFailure());
        }
      }
    }
  }
}

TEST(Witness, CorrectAccusationNeedsCorrectPlacement) {
  App app;
  app.load();
  auto cases = records();
  for (int id = 1; id <= 600; ++id) {
    SCOPED_TRACE(id);
    std::string record;
    ASSERT_TRUE(std::getline(cases, record));
    const int n = 5 + (id - 1) / 200;
    ASSERT_TRUE(app.vm.init(keyFor(id), false, app.error)) << app.error;
    std::vector<int> cells;
    for (int i = 0; i < n; ++i) {
      const int offset = 1 + n*n + 2*i;
      cells.push_back((record.at(offset)-'1')*n + record.at(offset+1)-'1');
    }
    int culprit = -1;
    int pos = 0;
    for (int i=0; i<n-1; ++i) {
      if (record.at(1+cells[i]) == record.at(1+cells.back())) culprit=i;
    }
    ASSERT_GE(culprit, 0);
    // Two innocent people trade seats: the victim and culprit are still alone.
    std::swap(cells[(culprit+1)%(n-1)], cells[(culprit+2)%(n-1)]);
    for (int i=0; i<n; ++i) {
      move(app, n, pos, cells[i]);
      place(app, i);
      pos = cells[i];
    }
    auto before = app.saved();
    menu(app, 5);
    for (int i = 0; i < culprit; ++i) app.event("down");
    app.event("confirm");
    ASSERT_EQ(app.saved(), before);
    frame(app);
    ASSERT_FALSE(HasFailure());
  }
}
