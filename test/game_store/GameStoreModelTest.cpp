#include "activities/games/store/GameStoreModel.h"
#include <gtest/gtest.h>
#include <array>
#include <tuple>
using namespace game_store;
TEST(GameStoreVersion, ComparesNumericComponentsWithoutOverflowOrLexicalOrdering) {
 for(const auto& row:std::vector<std::tuple<std::string,std::string,int>>{
     {"1.10.0","1.9.9",1},{"1.0.0","1.0.1",-1},{"1.0","1.0.0",0},
     {"001.02","1.2",0},{"000","0",0},{"2","1.999999999999999999999999999999",1}}){
   int result=99;ASSERT_TRUE(compareNumericVersions(std::get<0>(row),std::get<1>(row),result));EXPECT_EQ(result,std::get<2>(row));
 }
}
TEST(GameStoreVersion, DoesNotGuessOrderingForTestOrMalformedVersions) {
 for(const auto& version:{"","1..2","1.","x","+1","-1","1.0.0-test","1.2+foo",".1"}){
   int result=99;EXPECT_FALSE(compareNumericVersions(version,"1.0.0",result));
 }
}
namespace {
Game valid() {
  return {"zork1","Zork I","Описание","1","ru",std::string(64,'a'),std::string(PackagePrefix)+"zork1.pgt",1200};
}
std::array<uint8_t,76> header() {
  std::array<uint8_t,76> b{};
  b[0]='P';b[1]='G';b[2]='T';b[3]='1';
  b[4]=0xe8;b[5]=0x03; // 1000 story bytes
  b[8]=100;
  b[12]=3;
  b[12+14]=0;b[12+15]=64;
  b[12+4]=0;b[12+5]=100;
  b[12+6]=0;b[12+7]=120;
  b[12+26]=1;b[12+27]=244; // 500*2
  return b;
}
}
TEST(GameStorePolicy, ValidRussianBundleAndFixedPath) {
  auto g=valid();
  EXPECT_TRUE(validGame(g));
  EXPECT_EQ(packagePath(g),"/games/textadv/zork1.pgt");
  EXPECT_TRUE(validCatalog({g}));
}
TEST(GameStorePolicy, RejectsArbitraryPathsHostsAndExtensions) {
  for (const auto& id : {"../save","zork/one","ZORK","","-a","a-","a.b","a%2fb"}) {
    auto g=valid();g.id=id;
    EXPECT_FALSE(validGame(g)) << id;
    EXPECT_TRUE(packagePath(g).empty());
  }
  for (const auto& url : {"http://raw.githubusercontent.com/Kapfilm/Paperio-Reader/game-store/game-store/packages/zork1.pgt",
                         "https://evil.example/zork1.pgt",
                         "https://raw.githubusercontent.com/Kapfilm/Paperio-Reader/game-store/game-store/packages/zork1.pgt?x=1",
                         "https://raw.githubusercontent.com/Kapfilm/Paperio-Reader/game-store/game-store/packages/zork1.z3"}) {
    auto g=valid();g.url=url;EXPECT_FALSE(validGame(g));
  }
}
TEST(GameStorePolicy, RejectsInvalidSizesHashesLanguageAndDuplicateIds) {
  auto g=valid();
  g.bytes=MaxPackageBytes+1;EXPECT_FALSE(validGame(g));
  g=valid();g.bytes=63;EXPECT_FALSE(validGame(g));
  g=valid();g.sha256[4]='g';EXPECT_FALSE(validGame(g));
  g=valid();g.sha256[4]='A';EXPECT_FALSE(validGame(g));
  g=valid();g.language="";EXPECT_FALSE(validGame(g));
  g=valid();g.title="";EXPECT_FALSE(validGame(g));
  g=valid();EXPECT_FALSE(validCatalog({g,g}));
  EXPECT_FALSE(validCatalog(std::vector<Game>(33,g)));
}
TEST(GameStorePolicy, ValidatesBundleLengthsAndEmbeddedStory) {
  const auto original=header();
  EXPECT_TRUE(validBundleHeader(original.data(),original.size(),1112));
  EXPECT_FALSE(validBundleHeader(original.data(),original.size(),1111));
  EXPECT_FALSE(validBundleHeader(original.data(),75,1112));
  auto b=original;b[0]='X';EXPECT_FALSE(validBundleHeader(b.data(),b.size(),1112));
  b=original;b[12]=6;EXPECT_FALSE(validBundleHeader(b.data(),b.size(),1112));
  b=original;b[8]=1;EXPECT_FALSE(validBundleHeader(b.data(),b.size(),1013));
  b=original;b[12+26]=0;EXPECT_FALSE(validBundleHeader(b.data(),b.size(),1112));
  b=original;b[12+14]=255;EXPECT_FALSE(validBundleHeader(b.data(),b.size(),1112));
  b=original;b[12+6]=255;EXPECT_FALSE(validBundleHeader(b.data(),b.size(),1112));
  b=original;b[7]=255;EXPECT_FALSE(validBundleHeader(b.data(),b.size(),1112));
}

TEST(GameStorePolicy, LuaPackagesHaveSeparateNamespaceAndFixedExtension) {
  auto g=valid();g.id="yoga";g.runtime="lua";g.url=std::string(PackagePrefix)+"yoga.pga";
  EXPECT_TRUE(validGame(g));EXPECT_EQ(packagePath(g),"/games/apps/yoga.pga");
  g.url=std::string(PackagePrefix)+"yoga.pgt";EXPECT_FALSE(validGame(g));
  g.url=std::string(PackagePrefix)+"yoga.pga";g.runtime="native";EXPECT_FALSE(validGame(g));
  g.runtime="lua";g.bytes=256*1024+1;EXPECT_FALSE(validGame(g));
}
TEST(GameStorePolicy, LuaApiAndLengthsAreBounded) {
  std::array<uint8_t,16> b{'P','G','A','1',1,0,0,0,100,0,0,0,50,0,0,0};
  EXPECT_TRUE(validLuaBundleHeader(b.data(),b.size(),166));
  EXPECT_FALSE(validLuaBundleHeader(b.data(),15,166));
  EXPECT_FALSE(validLuaBundleHeader(b.data(),b.size(),165));
  b[4]=2;EXPECT_FALSE(validLuaBundleHeader(b.data(),b.size(),166));b[4]=1;
  b[8]=0;EXPECT_FALSE(validLuaBundleHeader(b.data(),b.size(),66));
  b[8]=1;b[10]=3;EXPECT_FALSE(validLuaBundleHeader(b.data(),b.size(),196675));
  b[10]=0;b[12]=0;EXPECT_FALSE(validLuaBundleHeader(b.data(),b.size(),17));
}

TEST(GameStorePolicy, LuaCacheKeyIsBoundToExactPackageHash) {
 auto g=valid();g.id="yoga";g.runtime="lua";g.url=std::string(PackagePrefix)+"yoga.pga?sha256="+g.sha256;
 EXPECT_TRUE(validGame(g));g.url.back()='b';EXPECT_FALSE(validGame(g));
 g.url=std::string(PackagePrefix)+"yoga.pga?anything=1";EXPECT_FALSE(validGame(g));
}

TEST(GameStorePolicy, ImmutableLuaVersionPathsAreExactAndCannotEscapePackageDirectory) {
 auto g=valid();g.id="yoga";g.runtime="lua";g.version="1.0.1";g.url=std::string(PackagePrefix)+"yoga-1.0.1.pga";
 EXPECT_TRUE(validGame(g));g.version="1.0.2";EXPECT_FALSE(validGame(g));
 g.version="../1";g.url=std::string(PackagePrefix)+"yoga-../1.pga";EXPECT_FALSE(validGame(g));
}

TEST(GameStorePolicy, ImmutableStoryVersionPathsAreBoundToExactIdVersionAndExtension) {
 auto g=valid();g.version="1.0.0";g.url=std::string(PackagePrefix)+g.id+"-1.0.0.pgt";
 EXPECT_TRUE(validGame(g));g.version="1.0.1";EXPECT_FALSE(validGame(g));
 g.version="1.0.0";g.url=std::string(PackagePrefix)+g.id+"-1.0.0.pga";EXPECT_FALSE(validGame(g));
 g.version="../1";g.url=std::string(PackagePrefix)+g.id+"-../1.pgt";EXPECT_FALSE(validGame(g));
}
