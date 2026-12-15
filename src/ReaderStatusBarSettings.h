#pragma once
#include "BookStatusBarSettings.h"
#include "CrossPointSettings.h"
#include <string>

// Reader-owned storage remains alive while its child menus are displayed.
namespace reader_status_bar {
inline BookStatusBarSettings* activeBook = nullptr;
inline std::string activePath;
inline BookStatusBarSettings effective() {
  return (activeBook ? *activeBook : BookStatusBarSettings{}).resolved(SETTINGS);
}
inline void activate(BookStatusBarSettings& book, const std::string& path) {
  activeBook = &book;
  activePath = path;
}
inline void deactivate(const BookStatusBarSettings& book) {
  if (activeBook == &book) { activeBook = nullptr; activePath.clear(); }
}
}  // namespace reader_status_bar
