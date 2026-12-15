#pragma once
#include "BookTextOverrides.h"
#include "BookStatusBarSettings.h"

#include <cstdint>
#include <string>
#include <vector>

struct RecentBook {
  std::string path;
  std::string title;
  std::string author;
  std::string series;
  std::string coverBmpPath;
  // -1 = use global setting, otherwise explicit per-book override.
  int8_t embeddedStyleOverride = -1;
  // -1 = use global setting, otherwise CrossPointSettings::IMAGE_RENDERING value.
  int8_t imageRenderingOverride = -1;
  // -1 = use global setting, otherwise CrossPointSettings::FONT_FAMILY value.
  int8_t fontFamilyOverride = -1;
  // Empty = use global setting, otherwise explicit SD-card family name override.
  std::string sdFontFamilyOverride;
  // -1 = use global setting, otherwise CrossPointSettings::FONT_SIZE value.
  int8_t fontSizeOverride = -1;
  uint8_t fontPointSizeOverride = 0;  // 0 inherits named/global size; otherwise exact point size.
  // -1 = use global default, otherwise explicit per-book override (0 = off, 1 = on).
  int8_t bionicReadingOverride = -1;
  // -1 = use global setting, otherwise CrossPointSettings::PARAGRAPH_ALIGNMENT value.
  int8_t paragraphAlignmentOverride = -1;
  // -1 = use global default, otherwise explicit per-book override (0 = off, 1 = on).
  int8_t textAntiAliasingOverride = -1;
  // -1 = use global default, otherwise explicit per-book override (0 = off, 1 = on).
  int8_t hyphenationOverride = -1;
  // -1 = use global default, otherwise explicit per-book override (0 = off, 1 = on).
  int8_t fontSizeNormalizationOverride = -1;
  // -1 = use global default, otherwise explicit per-book override (0 = off, 1 = on).
  int8_t guideDotsOverride = -1;
  // -1 = use global default, otherwise explicit per-book override (0 = off, 1 = on).
  int8_t inlineFootnotePreviewsOverride = -1;
  // -1 = use global setting, otherwise explicit 70-200 percent line height.
  int16_t lineHeightPercentOverride = -1;
  BookTextOverrides textOverrides;
  BookStatusBarSettings statusBarSettings;
  // Stable source format recorded when the reader opens the book. Generic
  // .zip names do not reveal whether they contain EPUB or FB2, and probing the
  // SD archive during every Home redraw can fail while cover work owns the
  // card. Empty keeps backward compatibility with older recent.json files.
  std::string sourceFormat;

  bool operator==(const RecentBook& other) const { return path == other.path; }
};

class RecentBooksStore;
namespace JsonSettingsIO {
bool loadRecentBooks(RecentBooksStore& store, const char* json);
}  // namespace JsonSettingsIO

class RecentBooksStore {
  // Static instance
  static RecentBooksStore instance;

  std::vector<RecentBook> recentBooks;

  friend bool JsonSettingsIO::loadRecentBooks(RecentBooksStore&, const char*);

 public:
  // Mini displays a 2x2 paged grid. Keep four complete pages in memory and
  // on disk; this shared limit prevents loading from silently truncating the
  // history to a different size than addBook().
  static constexpr int MAX_RECENT_BOOKS = 16;

  ~RecentBooksStore() = default;

  // Get singleton instance
  static RecentBooksStore& getInstance() { return instance; }

  // Add a book to the recent list (moves to front if already exists)
  void addBook(const std::string& path, const std::string& title, const std::string& author, const std::string& series,
               const std::string& coverBmpPath, const std::string& sourceFormat = {});

  void updateBook(const std::string& path, const std::string& title, const std::string& author,
                  const std::string& series, const std::string& coverBmpPath);

  // Remove a book from the recent list by path
  void removeBook(const std::string& path);
  void renameBook(const std::string& oldPath, const std::string& newPath);

  // Get the list of recent books (most recent first)
  const std::vector<RecentBook>& getBooks() const { return recentBooks; }

  // Get the count of recent books
  int getCount() const { return static_cast<int>(recentBooks.size()); }

  // Returns true if the book's file is missing from storage
  static bool isMissing(const RecentBook& book);

  // Remove entries whose backing file is no longer on the SD card.
  // Returns true if any entry was removed. Does not persist — caller decides.
  bool pruneMissing();

  bool saveToFile() const;

  bool loadFromFile();
  RecentBook getDataFromBook(std::string path) const;
  RecentBook getBookByPath(const std::string& path) const;
  bool setReaderOverrides(const std::string& path, int8_t embeddedStyleOverride, int8_t imageRenderingOverride);
  bool setReaderOverrides(const std::string& path, int8_t embeddedStyleOverride, int8_t imageRenderingOverride,
                          int8_t fontFamilyOverride, int8_t fontSizeOverride);
  bool setReaderOverrides(const std::string& path, int8_t embeddedStyleOverride, int8_t imageRenderingOverride,
                          int8_t fontFamilyOverride, const std::string& sdFontFamilyOverride, int8_t fontSizeOverride);
  bool setReaderOverrides(const std::string& path, int8_t embeddedStyleOverride, int8_t imageRenderingOverride,
                          bool bionicReadingOverride);
  bool setReaderOverrides(const std::string& path, int8_t embeddedStyleOverride, int8_t imageRenderingOverride,
                          int8_t fontFamilyOverride, int8_t fontSizeOverride, bool bionicReadingOverride);
  bool setReaderOverrides(const std::string& path, int8_t embeddedStyleOverride, int8_t imageRenderingOverride,
                          int8_t fontFamilyOverride, const std::string& sdFontFamilyOverride, int8_t fontSizeOverride,
                          bool bionicReadingOverride);
  bool setReaderOverrides(const std::string& path, int8_t embeddedStyleOverride, int8_t imageRenderingOverride,
                          int8_t fontFamilyOverride, const std::string& sdFontFamilyOverride, int8_t fontSizeOverride,
                          bool bionicReadingOverride, int8_t paragraphAlignmentOverride);
  bool setStatusBarSettings(const std::string& path, const BookStatusBarSettings& settings);

  // Master overload — covers every per-book override. The narrower overloads above
  // all funnel through here, preserving any fields they don't take as arguments.
  bool setReaderOverrides(const std::string& path, int8_t embeddedStyleOverride, int8_t imageRenderingOverride,
                          int8_t fontFamilyOverride, const std::string& sdFontFamilyOverride, int8_t fontSizeOverride,
                          int8_t bionicReadingOverride, int8_t paragraphAlignmentOverride,
                          int8_t textAntiAliasingOverride, int8_t hyphenationOverride,
                          int8_t fontSizeNormalizationOverride, int8_t guideDotsOverride,
                          int8_t inlineFootnotePreviewsOverride, int16_t lineHeightPercentOverride, uint8_t fontPointSizeOverride = 0,
                          const BookTextOverrides* textOverrides = nullptr);
};

// Helper macro to access recent books store
#define RECENT_BOOKS RecentBooksStore::getInstance()
