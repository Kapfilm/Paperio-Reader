#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <vector>
#include "Epub.h"
#include "Bitmap.h"
#include "Epub/BookMetadataCache.h"
namespace {
class CoverRecovery : public testing::Test {
 protected:
  std::filesystem::path dir;
  void SetUp() override {
    char name[]="/tmp/paperio-cover-XXXXXX";dir=mkdtemp(name);
  }
  void TearDown() override {std::filesystem::remove_all(dir);}
  using Entry=std::pair<std::string,std::string>;
  std::string package(const std::string& opf,const std::string& wrapper="",bool zipped=false){
    std::vector<Entry> entries={{"META-INF/container.xml","<container><rootfiles><rootfile full-path='OPS/content.opf' media-type='application/oebps-package+xml'/></rootfiles></container>"},
      {"OPS/content.opf",opf},{"OPS/front.xhtml",wrapper},{"OPS/images/cover.png",std::string("\x89PNG\r\n\x1a\n",8)}};
    const auto path=dir/(zipped?"book.epub":"package");
    if(!zipped){for(const auto& e:entries){auto f=path/e.first;std::filesystem::create_directories(f.parent_path());std::ofstream(f,std::ios::binary)<<e.second;}}
    else {
      // Stored ZIP fixture, exercising the production central-directory fallback.
      std::vector<uint8_t> bytes,central;
      auto p16=[](auto& v,uint16_t n){v.push_back(n);v.push_back(n>>8);};
      auto p32=[&](auto& v,uint32_t n){p16(v,n);p16(v,n>>16);};
      for(const auto& e:entries){const auto offset=bytes.size();
        p32(bytes,0x04034b50);p16(bytes,20);for(int i=0;i<4;++i)p16(bytes,0);p32(bytes,0);
        p32(bytes,e.second.size());p32(bytes,e.second.size());p16(bytes,e.first.size());p16(bytes,0);
        bytes.insert(bytes.end(),e.first.begin(),e.first.end());bytes.insert(bytes.end(),e.second.begin(),e.second.end());
        p32(central,0x02014b50);p16(central,20);p16(central,20);for(int i=0;i<4;++i)p16(central,0);p32(central,0);
        p32(central,e.second.size());p32(central,e.second.size());p16(central,e.first.size());for(int i=0;i<4;++i)p16(central,0);
        p32(central,0);p32(central,offset);central.insert(central.end(),e.first.begin(),e.first.end());
      }
      const auto start=bytes.size();bytes.insert(bytes.end(),central.begin(),central.end());
      p32(bytes,0x06054b50);p16(bytes,0);p16(bytes,0);p16(bytes,entries.size());p16(bytes,entries.size());p32(bytes,central.size());p32(bytes,start);p16(bytes,0);
      std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    }
    return path.string();
  }
  std::string wrapperOpf(){return "<package><metadata><meta name='cover' content='front'/></metadata><manifest><item id='front' href='front.xhtml' media-type='application/xhtml+xml'/><item id='image' href='images/cover.png' media-type='image/png'/></manifest><spine/></package>";}
};
TEST_F(CoverRecovery, MetadataCoverWrapperWithSingleQuotedImage) {
  Epub book(package(wrapperOpf(),"<html><body><img src = 'images/cover.png'/></body></html>"),dir.string());
  ASSERT_TRUE(book.loadForCover());EXPECT_EQ(book.getCoverItemHref(),"OPS/images/cover.png");
}
TEST_F(CoverRecovery, Svg2CoverReferenceAndMissingFirstImage) {
  Epub book(package(wrapperOpf(),"<html><body><img src='missing.png'/><svg><image href = 'images/cover.png'/></svg></body></html>"),dir.string());
  ASSERT_TRUE(book.loadForCover());EXPECT_EQ(book.getCoverItemHref(),"OPS/images/cover.png");
}
TEST_F(CoverRecovery, KeepsLegacyMalformedXhtmlRecovery) {
  Epub book(package(wrapperOpf(),"<html><body>&nbsp;<img src=\"images/cover.png\"/></body></html>"),dir.string());
  ASSERT_TRUE(book.loadForCover());EXPECT_EQ(book.getCoverItemHref(),"OPS/images/cover.png");
}
TEST_F(CoverRecovery, BrokenNonemptyManifestReferenceFallsBackToZipImage) {
  const auto opf="<package><metadata><meta name='cover' content='image'/></metadata><manifest><item id='image' href='missing.png' media-type='image/png'/></manifest><spine/></package>";
  Epub book(package(opf,"",true),dir.string());
  ASSERT_TRUE(book.loadForCover());EXPECT_EQ(book.getCoverItemHref(),"OPS/images/cover.png");
}
TEST_F(CoverRecovery, RepairsMissingCoverInExistingBookBinWithoutReplacingIndex) {
  const auto path=package(wrapperOpf(),"<html><body><img src='images/cover.png'/></body></html>");
  Epub book(path,dir.string());std::filesystem::create_directories(book.getCachePath());
  BookMetadataCache cache(book.getCachePath());
  ASSERT_TRUE(cache.beginWrite());ASSERT_TRUE(cache.beginContentOpfPass());
  cache.createSpineEntry("OPS/chapter.xhtml");ASSERT_TRUE(cache.endContentOpfPass());
  ASSERT_TRUE(cache.beginTocPass());cache.createTocEntry("Chapter","OPS/chapter.xhtml","",1);
  ASSERT_TRUE(cache.endTocPass());ASSERT_TRUE(cache.endWrite());
  BookMetadataCache::BookMetadata metadata;metadata.coverItemHref="OPS/missing.png";
  ASSERT_TRUE(cache.buildBookBin(path,metadata,true));
  auto read=[&](){std::ifstream f(book.getCachePath()+"/book.bin",std::ios::binary);return std::string(std::istreambuf_iterator<char>(f),{});};
  const auto before=read();ASSERT_TRUE(book.loadForCover());
  EXPECT_EQ(book.getCoverItemHref(),"OPS/images/cover.png");EXPECT_EQ(read(),before);
}
TEST_F(CoverRecovery, UserSuppliedEpubGeneratesCoverThumbs) {
  const char* path=std::getenv("PAPERIO_COVER_EPUB");
  if(!path || !*path) GTEST_SKIP()<<"Set PAPERIO_COVER_EPUB for the user's original EPUB";
  Epub book(path,dir.string());
  ASSERT_TRUE(book.loadForCover());
  EXPECT_FALSE(book.getCoverItemHref().empty());
  ASSERT_TRUE(book.ensureCoverImageCached());
  EXPECT_TRUE(book.coverImageCachedValidOnly());
  EXPECT_EQ(book.generateThumbBmp(120,180),ThumbResult::Ok);
  EXPECT_EQ(book.generateThumbBmp(200,300),ThumbResult::Ok);
  EXPECT_EQ(book.generateThumbBmp(340,540),ThumbResult::Ok);
  for(const auto& size:std::vector<std::pair<int,int>>{{120,180},{200,300},{340,540}}) {
    FsFile file=Storage.open(book.getThumbBmpPath(size.first,size.second).c_str());
    ASSERT_TRUE(file);Bitmap bmp(file);
    ASSERT_EQ(bmp.parseHeaders(),BmpReaderError::Ok);EXPECT_TRUE(bmp.isComplete());
    EXPECT_LE(bmp.getWidth(),size.first);EXPECT_LE(bmp.getHeight(),size.second);
  }
}

}
