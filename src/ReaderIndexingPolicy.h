#pragma once

// The initial progress read distinguishes a never-opened book from reopening
// chapter zero. Once a real page is visible, later navigation stays unobstructed.
class ReaderIndexingPolicy {
 public:
  void begin(bool hadSavedProgress) { initialPagePending_ = !hadSavedProgress; }
  void pageDisplayed() { initialPagePending_ = false; }
  bool showPopup() const { return initialPagePending_; }
 private:
  bool initialPagePending_ = false;
};
