#include "activities/games/store/GameStoreModel.h"
#include <gtest/gtest.h>
#include <array>
using namespace game_store;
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
