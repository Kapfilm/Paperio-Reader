#include <gtest/gtest.h>
#include "src/ReaderChapterPagination.h"
using reader_chapter::Pagination;
TEST(ReaderChapterPagination, SeveralChaptersInOneFileUseTheirOwnOffsets) {
  Pagination p;p.reset(4,5);p.record(4,8,15,true);
  auto d=p.display(4,8);EXPECT_EQ(d.page,1);EXPECT_EQ(d.total,7);
  d=p.display(4,14);EXPECT_EQ(d.page,7);EXPECT_EQ(d.total,7);
}
TEST(ReaderChapterPagination, ChapterContinuesAcrossFilesWithoutRestartingCounter) {
  Pagination p;p.reset(2,5);p.record(2,3,10,true);p.record(3,0,12,true);p.record(4,0,4,true);
  auto d=p.display(3,0);EXPECT_EQ(d.page,8);EXPECT_EQ(d.total,23);
  d=p.display(4,3);EXPECT_EQ(d.page,23);EXPECT_EQ(d.total,23);
}
TEST(ReaderChapterPagination, UnknownPartNeverBecomesFalseChapterTotal) {
  Pagination p;p.reset(2,5);p.record(2,3,10,true);p.record(3,0,{},false);
  auto d=p.display(3,2);EXPECT_EQ(d.page,10);EXPECT_EQ(d.total,0);
  EXPECT_EQ(p.pending(3),4);
  p.record(4,0,4,true);EXPECT_EQ(p.display(3,2).total,0);
  p.record(3,0,12,true);EXPECT_EQ(p.display(3,2).total,23);
}
TEST(ReaderChapterPagination, DirectJumpWaitsForEarlierPiecesAndCountsThoseFirst) {
  Pagination p;p.reset(2,5);p.record(4,0,4,true);
  EXPECT_EQ(p.pending(4),2);EXPECT_EQ(p.display(4,0).page,0);
  p.record(2,3,10,true);p.record(3,0,12,true);
  EXPECT_EQ(p.display(4,0).page,20);EXPECT_EQ(p.pending(4),-1);
}
TEST(ReaderChapterPagination, FailedPiecesDoNotRetryForeverOrProduceExactTotal) {
  Pagination p;p.reset(2,5);p.block(2);p.record(4,0,4,true);
  EXPECT_EQ(p.pending(4),3);EXPECT_EQ(p.display(4,0).total,0);
  p.reset(2,5);EXPECT_EQ(p.pending(4),2);
}
TEST(ReaderChapterPagination, ReflowDiscardsAllOldPageCounts) {
  Pagination p;p.reset(4,5);p.record(4,8,15,true);EXPECT_EQ(p.display(4,9).total,7);
  p.reset(4,5);EXPECT_EQ(p.display(4,9).total,0);
  p.record(4,4,8,true);EXPECT_EQ(p.display(4,5).page,2);EXPECT_EQ(p.display(4,5).total,4);
}
TEST(ReaderChapterPagination, EmptyFragmentAddsNoArtificialPage) {
  Pagination p;p.reset(2,4);p.record(2,0,0,true);p.record(3,0,5,true);
  EXPECT_EQ(p.display(3,0).page,1);EXPECT_EQ(p.display(3,0).total,5);
}
