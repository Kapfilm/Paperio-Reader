#include <gtest/gtest.h>
#include "src/ReaderIndexingPolicy.h"

TEST(ReaderIndexingPolicy, FirstBookOpeningShowsPopupUntilActualPageIsDisplayed) {
  ReaderIndexingPolicy policy;
  policy.begin(false);
  EXPECT_TRUE(policy.showPopup());
  // Preparing metadata/decoding an image is not yet a page on screen.
  EXPECT_TRUE(policy.showPopup());
  policy.pageDisplayed();
  EXPECT_FALSE(policy.showPopup());
  // Subsequent chapter changes in this reader retain the non-blocking state.
  EXPECT_FALSE(policy.showPopup());
}
TEST(ReaderIndexingPolicy, ReopeningAtChapterZeroDoesNotRestoreInitialPopup) {
  ReaderIndexingPolicy policy;
  policy.begin(true);
  EXPECT_FALSE(policy.showPopup());
  policy.pageDisplayed();
  EXPECT_FALSE(policy.showPopup());
}
TEST(ReaderIndexingPolicy, ANewUnreadBookGetsItsOwnInitialLoadingState) {
  ReaderIndexingPolicy policy;
  policy.begin(false); policy.pageDisplayed();
  EXPECT_FALSE(policy.showPopup());
  policy.begin(false);
  EXPECT_TRUE(policy.showPopup());
  policy.begin(true);
  EXPECT_FALSE(policy.showPopup());
}
