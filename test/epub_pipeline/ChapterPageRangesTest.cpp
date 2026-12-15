#include <gtest/gtest.h>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include "Arduino.h"
#include "Epub.h"
#include "Epub/BookMetadataCache.h"
#include "Epub/Section.h"
#include "GfxRenderer.h"
#include "../../src/ReaderChapterPagination.h"

namespace {
class ChapterPageRangesTest : public testing::Test {
 protected:
  std::filesystem::path work;
  std::shared_ptr<Epub> epub;
  GfxRenderer renderer;
  void SetUp() override {
    char path[]="/tmp/paperio-chapter-ranges-XXXXXX";
    ASSERT_NE(mkdtemp(path), nullptr); work=path;
    const auto package=work/"book.epub";
    std::filesystem::create_directories(package);
    epub=std::make_shared<Epub>(package.string(),(work/"cache").string());
    BookMetadataCache metadata(epub->getCachePath());
    ASSERT_TRUE(metadata.beginWrite()); ASSERT_TRUE(metadata.beginContentOpfPass());
    for(int i=0;i<5;++i)metadata.createSpineEntry("file"+std::to_string(i)+".xhtml");
    ASSERT_TRUE(metadata.endContentOpfPass()); ASSERT_TRUE(metadata.beginTocPass());
    metadata.createTocEntry("Part", "", "", 0);
    metadata.createTocEntry("First", "file0.xhtml", "", 1);
    metadata.createTocEntry("Second", "file0.xhtml", "second", 1);
    metadata.createTocEntry("Second alias", "file0.xhtml", "second", 2);
    metadata.createTocEntry("Third", "file3.xhtml", "third", 1);
    metadata.createTocEntry("Broken link", "file3.xhtml", "missing", 1);
    metadata.createTocEntry("Fourth", "file4.xhtml", "", 1);
    ASSERT_TRUE(metadata.endTocPass()); ASSERT_TRUE(metadata.endWrite());
    ASSERT_TRUE(metadata.buildBookBin(package.string(),{},true));
    ASSERT_TRUE(epub->load(false,true));
    const auto sections=std::filesystem::path(epub->getCachePath())/"sections";
    std::filesystem::create_directories(sections);
    for(int i=0;i<5;++i){
      std::string html="<html><body>";
      for(int j=0;j<120;++j){
        const std::string id=i==0 && j==40?" id=\"second\"":i==3 && j==40?" id=\"third\"":"";
        html+="<p"+id+">Ordinary prose supplies enough words for multiple pages and verifies the chapter boundary across internal files.</p>";
      }
      html+="</body></html>";
      std::ofstream(package/("file"+std::to_string(i)+".xhtml"))<<html;
      std::ofstream(sections/("html_"+std::to_string(i)+".bin"))<<html;
    }
    testMillisValue=0; testMillisStep=1;
  }
  void TearDown() override {testMillisStep=0;epub.reset();std::filesystem::remove_all(work);}
  Section::BuildParams params() const {
    Section::BuildParams p;p.fontId=1;p.viewportWidth=460;p.viewportHeight=760;return p;
  }
};
TEST_F(ChapterPageRangesTest, LinkedChaptersCanShareOrSpanFilesAndIgnoreGroupsAndAliases) {
  EXPECT_FALSE(epub->getLogicalTocChapter(0));
  EXPECT_FALSE(epub->getLogicalTocChapter(-1));
  const auto first=epub->getLogicalTocChapter(1);ASSERT_TRUE(first);
  EXPECT_EQ(first->startSpine,0);EXPECT_EQ(first->endSpine,0);EXPECT_EQ(first->endAnchor,"second");
  const auto second=epub->getLogicalTocChapter(2);ASSERT_TRUE(second);
  EXPECT_EQ(second->startSpine,0);EXPECT_EQ(second->startAnchor,"second");
  EXPECT_EQ(second->endSpine,3);EXPECT_EQ(second->endAnchor,"third");
  EXPECT_EQ(epub->getTocIndexForSpineIndex(0),1);
  EXPECT_EQ(epub->getTocIndexForSpineIndex(1),3);
  EXPECT_EQ(epub->getTocIndexForSpineIndex(2),3);
  const auto last=epub->getLogicalTocChapter(6);ASSERT_TRUE(last);
  EXPECT_EQ(last->endSpine,5);EXPECT_TRUE(last->endAnchor.empty());
}
TEST_F(ChapterPageRangesTest, AnchoredAndAnchorlessRangesMatchAfterCacheReload) {
  Section fresh(epub,0,renderer);ASSERT_TRUE(fresh.createSectionFile(params(),{},true));
  const auto start=fresh.getPageForTocIndex(1),second=fresh.getPageForTocIndex(2);
  ASSERT_EQ(start,0);ASSERT_TRUE(second);ASSERT_GT(*second,0);
  for(Section* section:{&fresh}){
    const auto a=section->getPageRangeForTocIndex(1),b=section->getPageRangeForTocIndex(2);
    ASSERT_TRUE(a);ASSERT_TRUE(b);EXPECT_EQ(a->startPage,0);EXPECT_EQ(a->endPage,*second);
    EXPECT_EQ(b->startPage,*second);EXPECT_EQ(b->endPage,section->pageCount);
  }
  Section warm(epub,0,renderer);ASSERT_TRUE(warm.loadSectionFile(params()));
  EXPECT_EQ(warm.getPageForTocIndex(1),0);EXPECT_EQ(warm.getPageForTocIndex(2),second);
  const auto b=warm.getPageRangeForTocIndex(2);ASSERT_TRUE(b);EXPECT_EQ(b->endPage,warm.pageCount);
  Section anchorless(epub,4,renderer);ASSERT_TRUE(anchorless.createSectionFile(params(),{},true));
  const auto d=anchorless.getPageRangeForTocIndex(6);ASSERT_TRUE(d);
  EXPECT_EQ(d->startPage,0);EXPECT_EQ(d->endPage,anchorless.pageCount);
}
TEST_F(ChapterPageRangesTest, ContinuationBeforeNextAnchorIsNotAssignedToNewChapterAndMissingAnchorIsNotPageZero) {
  Section fresh(epub,3,renderer);ASSERT_TRUE(fresh.createSectionFile(params(),{},true));
  const auto third=fresh.getPageForTocIndex(4);ASSERT_TRUE(third);ASSERT_GT(*third,0);
  EXPECT_EQ(fresh.getTocIndexForPage(0),3);EXPECT_EQ(fresh.getTocIndexForPage(*third),4);
  EXPECT_FALSE(fresh.getPageForTocIndex(5));
  const auto prefix=fresh.getPageRangeForTocIndex(3);ASSERT_TRUE(prefix);EXPECT_EQ(prefix->endPage,*third);
  Section warm(epub,3,renderer);ASSERT_TRUE(warm.loadSectionFile(params()));
  EXPECT_EQ(warm.getTocIndexForPage(0),3);EXPECT_EQ(warm.getTocIndexForPage(*third),4);
  EXPECT_FALSE(warm.getPageForTocIndex(5));
}
TEST_F(ChapterPageRangesTest, LiveIndexingResolvesOnlyEmittedAnchorsWithoutChangingTheNavigationWatcher) {
  Section section(epub,0,renderer);section.watchBuildAnchor("second");
  bool before=false,after=false;
  for(int i=0;i<10000;++i){
    const auto result=section.stepSectionBuild(params(),1,{},true);ASSERT_NE(result,Section::BuildStep::Failed);
    if(section.hasActiveBuild() && section.pageCount>0){
      if(!section.getKnownPageForAnchor("second")){
        before=true;EXPECT_FALSE(section.getPageForTocIndex(2));EXPECT_EQ(section.getTocIndexForPage(0),1);
      }else{
        after=true;EXPECT_EQ(section.getPageForTocIndex(2),section.getKnownPageForAnchor("second"));
        EXPECT_EQ(section.getBuiltAnchorPage(),section.getKnownPageForAnchor("second"));
      }
    }
    if(result==Section::BuildStep::Done)break;
  }
  EXPECT_TRUE(before);EXPECT_TRUE(after);EXPECT_FALSE(section.hasActiveBuild());
  EXPECT_TRUE(section.getKnownPageForAnchor("second"));
}
TEST_F(ChapterPageRangesTest, LiveContinuationKeepsThePreviousChapterUntilItsNextAnchorIsEmitted) {
  Section section(epub,3,renderer);
  bool before=false,after=false;
  for(int i=0;i<10000;++i){
    const auto result=section.stepSectionBuild(params(),1,{},true);ASSERT_NE(result,Section::BuildStep::Failed);
    if(section.hasActiveBuild() && section.pageCount>0){
      const auto third=section.getKnownPageForAnchor("third");
      if(!third){before=true;EXPECT_EQ(section.getTocIndexForPage(0),3);}
      else {after=true;EXPECT_EQ(section.getTocIndexForPage(0),3);EXPECT_EQ(section.getTocIndexForPage(*third),4);}
    }
    if(result==Section::BuildStep::Done)break;
  }
  EXPECT_TRUE(before);EXPECT_TRUE(after);
}

TEST_F(ChapterPageRangesTest, ReaderCounterConcatenatesRealChapterPagesAcrossPartialAndWholeSpines) {
  const auto chapter=epub->getLogicalTocChapter(2);ASSERT_TRUE(chapter);
  ASSERT_EQ(chapter->startSpine,0);ASSERT_EQ(chapter->endSpine,3);
  std::vector<std::unique_ptr<Section>> sections;
  for(int spine=0;spine<=3;++spine){
    sections.push_back(std::make_unique<Section>(epub,spine,renderer));
    ASSERT_TRUE(sections.back()->createSectionFile(params(),{},true));
  }
  const auto start=sections[0]->getKnownPageForAnchor("second");
  const auto end=sections[3]->getKnownPageForAnchor("third");
  ASSERT_TRUE(start);ASSERT_TRUE(end);ASSERT_GT(*start,0);ASSERT_GT(*end,0);
  const int tail=sections[0]->pageCount-*start;
  const int expected=tail+sections[1]->pageCount+sections[2]->pageCount+*end;
  reader_chapter::Pagination counter;counter.reset(0,4);
  for(int spine=0;spine<=3;++spine)reader_chapter::recordSection(counter,*chapter,spine,*sections[spine]);
  EXPECT_EQ(counter.display(0,*start).page,1);
  EXPECT_EQ(counter.display(1,0).page,tail+1);
  EXPECT_EQ(counter.display(2,0).page,tail+sections[1]->pageCount+1);
  EXPECT_EQ(counter.display(3,*end-1).page,expected);
  EXPECT_EQ(counter.display(3,*end-1).total,expected);
  // Real cache reloads must produce the same chapter numerator and denominator.
  reader_chapter::Pagination warmCounter;warmCounter.reset(0,4);
  for(int spine=0;spine<=3;++spine){
    Section warm(epub,spine,renderer);ASSERT_TRUE(warm.loadSectionFile(params()));
    reader_chapter::recordSection(warmCounter,*chapter,spine,warm);
  }
  EXPECT_EQ(warmCounter.display(1,0).page,tail+1);
  EXPECT_EQ(warmCounter.display(3,*end-1).total,expected);
}
TEST_F(ChapterPageRangesTest, MissingEndAnchorUsesOnlyARealInternalBoundaryNeverThePhysicalFileEnd) {
  Section section(epub,0,renderer);ASSERT_TRUE(section.createSectionFile(params(),{},true));
  const auto second=section.getKnownPageForAnchor("second");ASSERT_TRUE(second);
  auto first=*epub->getLogicalTocChapter(1);first.endAnchor="missing";
  reader_chapter::Pagination internal;internal.reset(0,1);
  reader_chapter::recordSection(internal,first,0,section);
  EXPECT_EQ(internal.display(0,0).total,*second);
  auto lastInFile=*epub->getLogicalTocChapter(2);lastInFile.endSpine=0;lastInFile.endAnchor="missing";
  reader_chapter::Pagination unknown;unknown.reset(0,1);
  reader_chapter::recordSection(unknown,lastInFile,0,section);
  EXPECT_EQ(unknown.display(0,*second).total,0);
  // The same missing target at the next file cannot turn its full length into
  // an invented chapter boundary, even though that file is already indexed.
  Section next(epub,3,renderer);ASSERT_TRUE(next.createSectionFile(params(),{},true));
  auto spanning=*epub->getLogicalTocChapter(2);spanning.endAnchor="missing";
  reader_chapter::Pagination crossFile;crossFile.reset(0,4);
  reader_chapter::recordSection(crossFile,spanning,3,next);
  ASSERT_NE(crossFile.part(3),nullptr);EXPECT_FALSE(crossFile.part(3)->exact);
  EXPECT_EQ(crossFile.part(3)->end,-1);
}

TEST_F(ChapterPageRangesTest, PaginationSummaryMatchesAnchoredWholeMissingAndCompactEndpoints) {
  const auto package=work/"book.epub";
  const auto sections=std::filesystem::path(epub->getCachePath())/"sections";
  std::string html="<html><body>";
  for(int i=0;i<120;++i)
    html+="<p id=\"id"+std::to_string(i)+"\">Ordinary prose has enough words for several pages, and compact anchors must keep the same page.</p>";
  html+="</body></html>";
  std::ofstream(package/"file1.xhtml")<<html;std::ofstream(sections/"html_1.bin")<<html;
  Section built(epub,1,renderer);ASSERT_TRUE(built.createSectionFile(params(),{},true));
  Section probe(epub,1,renderer);
  auto whole=probe.readPaginationSummary(params());ASSERT_TRUE(whole);
  EXPECT_EQ(whole->pageCount,built.pageCount);EXPECT_EQ(whole->startPage,0);EXPECT_EQ(whole->endPage,built.pageCount);
  const auto compact=probe.readPaginationSummary(params(),"id15","id90");ASSERT_TRUE(compact);
  EXPECT_EQ(compact->startPage,built.getKnownPageForAnchor("id15"));
  EXPECT_EQ(compact->endPage,built.getKnownPageForAnchor("id90"));
  ASSERT_TRUE(compact->startPage);ASSERT_TRUE(compact->endPage);
  const auto missing=probe.readPaginationSummary(params(),"missing","id90");ASSERT_TRUE(missing);
  EXPECT_FALSE(missing->startPage);EXPECT_EQ(missing->endPage,compact->endPage);
  // Probing must not turn this Section into a partially loaded reader section.
  EXPECT_EQ(probe.pageCount,0);
}
TEST_F(ChapterPageRangesTest, PaginationSummaryRejectsIncompleteWrongLayoutAndDamagedLutWithoutRemovingCache) {
  Section built(epub,0,renderer);ASSERT_TRUE(built.createSectionFile(params(),{},true));
  std::filesystem::path cache;
  for(const auto& entry:std::filesystem::directory_iterator(std::filesystem::path(epub->getCachePath())/"sections"))
    if(entry.path().filename().string().starts_with("0_") && entry.path().extension()==".bin")cache=entry.path();
  ASSERT_FALSE(cache.empty());
  std::ifstream input(cache,std::ios::binary);std::string bytes((std::istreambuf_iterator<char>(input)),{});input.close();
  const auto write=[&](const std::string& data){std::ofstream out(cache,std::ios::binary);out.write(data.data(),data.size());};
  const size_t completeOffset=sizeof(uint8_t)+sizeof(int)+sizeof(float)+sizeof(bool)+sizeof(uint8_t)+
      sizeof(uint16_t)*2+sizeof(bool)*3+sizeof(uint8_t);
  const size_t pageCountOffset=completeOffset+sizeof(bool),lutOffset=pageCountOffset+sizeof(uint16_t);
  Section probe(epub,0,renderer);ASSERT_TRUE(probe.readPaginationSummary(params()));
  auto wrong=params();wrong.viewportWidth+=1;EXPECT_FALSE(probe.readPaginationSummary(wrong));
  auto bad=bytes;bad[completeOffset]=0;write(bad);EXPECT_FALSE(probe.readPaginationSummary(params()));
  EXPECT_TRUE(std::filesystem::exists(cache));
  bad=bytes;bad[sizeof(uint8_t)]^=1;write(bad);EXPECT_FALSE(probe.readPaginationSummary(params()));
  uint32_t lut=0;std::memcpy(&lut,bytes.data()+lutOffset,sizeof(lut));
  ASSERT_LT(lut+sizeof(uint32_t),bytes.size());
  bad=bytes;std::fill_n(bad.begin()+lut,sizeof(uint32_t),0);write(bad);
  EXPECT_FALSE(probe.readPaginationSummary(params()));EXPECT_TRUE(std::filesystem::exists(cache));
  write(bytes.substr(0,completeOffset));EXPECT_FALSE(probe.readPaginationSummary(params()));
  write(bytes);
}
TEST_F(ChapterPageRangesTest, PaginationSummaryDoesNotAcceptNoCssFallbackForStyledLayout) {
  Section built(epub,0,renderer);ASSERT_TRUE(built.createSectionFile(params(),{},true));
  auto styled=params();styled.embeddedStyle=true;
  Section probe(epub,0,renderer);EXPECT_FALSE(probe.readPaginationSummary(styled));
  Section ordinary(epub,0,renderer);ASSERT_TRUE(ordinary.loadSectionFile(styled));
  EXPECT_TRUE(ordinary.isEmbeddedStyleFallback());
}
TEST_F(ChapterPageRangesTest, PaginationSummaryBatchesIoAndSkipsUnneededAnchorAndPrintedPageTables) {
  const auto package=work/"book.epub";
  const auto sections=std::filesystem::path(epub->getCachePath())/"sections";
  std::string html="<html xmlns:epub=\"http://www.idpf.org/2007/ops\"><body>";
  for(int i=0;i<2500;++i)
    html+="<p id=\"id"+std::to_string(i)+"\"><span epub:type=\"pagebreak\" title=\""+std::to_string(i+1)+
      "\"></span>Ordinary prose supplies enough words for several pages and long cached chapter validation.</p>";
  html+="</body></html>";
  std::ofstream(package/"file1.xhtml")<<html;std::ofstream(sections/"html_1.bin")<<html;
  Section built(epub,1,renderer);ASSERT_TRUE(built.createSectionFile(params(),{},true));ASSERT_GT(built.pageCount,100);
  test_file_io::resetReads();
  Section ordinary(epub,1,renderer);ASSERT_TRUE(ordinary.loadSectionFile(params()));
  const auto fullCalls=test_file_io::readCalls,fullBytes=test_file_io::readBytes;
  test_file_io::resetReads();
  Section probe(epub,1,renderer);const auto summary=probe.readPaginationSummary(params());ASSERT_TRUE(summary);
  const auto shortCalls=test_file_io::readCalls,shortBytes=test_file_io::readBytes;
  EXPECT_EQ(summary->pageCount,ordinary.pageCount);
  EXPECT_LT(shortCalls*8,fullCalls);EXPECT_LT(shortBytes,fullBytes);
  std::cout<<"Pagination cache I/O: full "<<fullCalls<<" reads/"<<fullBytes<<" bytes; summary "
           <<shortCalls<<" reads/"<<shortBytes<<" bytes; pages="<<summary->pageCount<<"\n";
}

}

TEST_F(ChapterPageRangesTest, ExactCounterIsReadyBeforeTheRestOfTheEndFileIsIndexed) {
  const auto bounds=epub->getLogicalTocChapter(2);ASSERT_TRUE(bounds);
  reader_chapter::Pagination pages;pages.reset(0,4);
  for(int spine=0;spine<3;++spine){
    Section ready(epub,spine,renderer);ASSERT_TRUE(ready.createSectionFile(params(),{},true));
    reader_chapter::recordSection(pages,*bounds,spine,ready);
  }
  Section last(epub,3,renderer);last.watchBuildAnchor(bounds->endAnchor);
  int countBeforeDone=0,pagesAtReady=0,totalAtReady=0;
  for(int i=0;i<10000;++i){
    const auto result=last.stepSectionBuild(params(),1,{},true);
    ASSERT_NE(result,Section::BuildStep::Failed);
    if(result==Section::BuildStep::More && last.getBuiltAnchorPage()){
      reader_chapter::recordSection(pages,*bounds,3,last);
      const auto display=pages.display(2,0);
      if(display.total>0 && !countBeforeDone){
        ASSERT_TRUE(last.hasActiveBuild());
        countBeforeDone=display.total;pagesAtReady=last.pageCount;totalAtReady=display.total;
      }
    }
    if(result==Section::BuildStep::Done)break;
  }
  ASSERT_GT(countBeforeDone,0);ASSERT_FALSE(last.hasActiveBuild());
  EXPECT_LT(pagesAtReady,last.pageCount);
  reader_chapter::Pagination complete;complete.reset(0,4);
  for(int spine=0;spine<4;++spine){
    Section warm(epub,spine,renderer);ASSERT_TRUE(warm.loadSectionFile(params()));
    reader_chapter::recordSection(complete,*bounds,spine,warm);
  }
  EXPECT_EQ(totalAtReady,complete.display(2,0).total);
  std::cout<<"Early chapter total ready after "<<pagesAtReady<<"/"<<last.pageCount
           <<" pages of final file; exact chapter total="<<totalAtReady<<"\n";
}

TEST_F(ChapterPageRangesTest, PaginationSummaryMissCanStartAndAbortBuildWithoutClosingAnUninitializedSdkHandle) {
  Section section(epub,0,renderer);
  test_file_io::resetUninitializedCloses();
  EXPECT_FALSE(section.readPaginationSummary(params()));
  EXPECT_EQ(test_file_io::uninitializedCloseCalls,0);
  const auto result=section.stepSectionBuild(params(),1,{},true);
  ASSERT_NE(result,Section::BuildStep::Failed);
  EXPECT_EQ(test_file_io::uninitializedCloseCalls,0);
  section.abortSectionBuild();
  EXPECT_EQ(test_file_io::uninitializedCloseCalls,0);
  const auto rebuilt=section.createSectionFile(params(),{},true);
  EXPECT_TRUE(rebuilt);EXPECT_EQ(test_file_io::uninitializedCloseCalls,0);
}
TEST_F(ChapterPageRangesTest, ClearAndAbortFreshSectionDoNotCloseAnUninitializedSdkHandle) {
  test_file_io::resetUninitializedCloses();
  {Section fresh(epub,0,renderer);EXPECT_TRUE(fresh.clearCache());fresh.abortSectionBuild();}
  EXPECT_EQ(test_file_io::uninitializedCloseCalls,0);
}
TEST_F(ChapterPageRangesTest, HostCloseCheckDistinguishesExplicitDefaultUseFromAutomaticCleanup) {
  test_file_io::resetUninitializedCloses();
  {HalFile empty;HalFile moved(std::move(empty));HalFile assigned;assigned=std::move(moved);}
  EXPECT_EQ(test_file_io::uninitializedCloseCalls,0);
  HalFile empty;empty.close();EXPECT_EQ(test_file_io::uninitializedCloseCalls,1);
  HalFile failedOpen;EXPECT_FALSE(failedOpen.openForRead((work/"does-not-exist").string()));
  failedOpen.close();EXPECT_EQ(test_file_io::uninitializedCloseCalls,1);
  HalFile opened;ASSERT_TRUE(opened.openForRead((work/"book.epub"/"file0.xhtml").string()));
  opened.close();opened.close();EXPECT_EQ(test_file_io::uninitializedCloseCalls,1);
}
