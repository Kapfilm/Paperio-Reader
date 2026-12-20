#include <filesystem>
#include <fstream>
#include <Preferences.h>
#include "activities/games/store/GameStoreBackend.h"
#include <HalStorage.h>
#include <network/HttpDownloader.h>
#include <wolfssl/wolfcrypt/sha256.h>
#include <gtest/gtest.h>
#include <array>
#include <ArduinoJson.h>
#include <string>
using namespace game_store;
namespace {
std::vector<uint8_t> bundle(){
 std::vector<uint8_t> b(1112);
 b[0]='P';b[1]='G';b[2]='T';b[3]='1';b[4]=0xe8;b[5]=3;b[8]=100;
 b[12]=3;b[26]=0;b[27]=64;b[16]=0;b[17]=100;b[18]=0;b[19]=120;b[38]=1;b[39]=244;
 return b;
}
std::string sha(const std::vector<uint8_t>& b){wc_Sha256 ctx;wc_InitSha256(&ctx);wc_Sha256Update(&ctx,b.data(),b.size());std::array<uint8_t,32> hash;wc_Sha256Final(&ctx,hash.data());std::string out;for(auto n:hash){out+="0123456789abcdef"[n>>4];out+="0123456789abcdef"[n&15];}return out;}
std::vector<uint8_t> catalog(const Game& g){
 JsonDocument doc;doc["schema"]=1;auto item=doc["games"].to<JsonArray>().add<JsonObject>();
 item["id"]=g.id;item["title"]=g.title;item["description"]=g.description;item["version"]=g.version;item["language"]=g.language;item["bytes"]=g.bytes;item["sha256"]=g.sha256;item["url"]=g.url;item["runtime"]=g.runtime;
 std::string out;serializeJson(doc,out);return {out.begin(),out.end()};
}
class StoreDownload : public ::testing::Test {
 protected:
 std::vector<uint8_t> data=bundle();
 Game game{"zork1-ru","Зорк I","Описание","0.1.1-test","ru",sha(data),std::string(PackagePrefix)+"zork1-ru.pgt",data.size()};
 std::string error;
 const std::string path="/games/textadv/zork1-ru.pgt";
 void SetUp() override{store_test::resetStorage();store_test::responses.clear();store_test::responses[game.url]={data,17};}
 void existing(){store_test::files[path]={1,2,3};}
 void preserved(){EXPECT_EQ(store_test::files[path],(std::vector<uint8_t>{1,2,3}));EXPECT_FALSE(store_test::files.count(path+".part"));}
};
TEST_F(StoreDownload, InstallsAndVerifiesAcrossTinyNetworkChunks){
 ASSERT_TRUE(install(game,error,{}))<<error;EXPECT_EQ(store_test::files[path],data);EXPECT_TRUE(verifyInstalled(game,error))<<error;
}
TEST_F(StoreDownload, ManualCheckpointIsPreservedOrDeletedWithTheOtherStorySaves){
 ASSERT_TRUE(install(game,error,{}))<<error;
 const std::string base="/games/textadv/saves/zork1-ru.save";
 for(const char* suffix:{"",".bak",".tmp",".checkpoint",".checkpoint.bak",".checkpoint.tmp"})store_test::files[base+suffix]={9};
 store_test::files["/games/textadv/saves/other.save.checkpoint"]={8};
 ASSERT_TRUE(uninstall(game,error,false))<<error;
 EXPECT_TRUE(store_test::files.count(base+".checkpoint"));
 ASSERT_TRUE(install(game,error,{}))<<error;
 ASSERT_TRUE(uninstall(game,error,true))<<error;
 for(const char* suffix:{"",".bak",".tmp",".checkpoint",".checkpoint.bak",".checkpoint.tmp"})EXPECT_FALSE(store_test::files.count(base+suffix));
 EXPECT_TRUE(store_test::files.count("/games/textadv/saves/other.save.checkpoint"));
}
TEST_F(StoreDownload, NamedStorySlotsArePreservedOrDeletedOnlyWhenRequested){
 ASSERT_TRUE(install(game,error,{}))<<error;
 const std::string base="/games/textadv/saves/zork1-ru.save";
 for(unsigned id=1;id<=20;++id){
  const auto slot=base+".slot"+(id<10?"0":"")+std::to_string(id);
  for(const char* suffix:{"",".bak",".tmp"})store_test::files[slot+suffix]={9};
 }
 store_test::files["/games/textadv/saves/other.save.slot01"]={8};
 ASSERT_TRUE(uninstall(game,error,false))<<error;
 EXPECT_TRUE(store_test::files.count(base+".slot01"));EXPECT_TRUE(store_test::files.count(base+".slot20.bak"));
 ASSERT_TRUE(install(game,error,{}));ASSERT_TRUE(uninstall(game,error,true))<<error;
 for(unsigned id=1;id<=20;++id){
  const auto slot=base+".slot"+(id<10?"0":"")+std::to_string(id);
  for(const char* suffix:{"",".bak",".tmp"})EXPECT_FALSE(store_test::files.count(slot+suffix));
 }
 EXPECT_TRUE(store_test::files.count("/games/textadv/saves/other.save.slot01"));
}
TEST_F(StoreDownload, StaleCatalogSizeFailsWithoutReplacingInstalledGame){
 existing();game.bytes-=2;EXPECT_FALSE(install(game,error,{}));EXPECT_NE(error.find("Размер файла изменился"),std::string::npos);preserved();
}
TEST_F(StoreDownload, CatalogHashMismatchFailsWithoutReplacingInstalledGame){
 existing();game.sha256=std::string(64,'0');EXPECT_FALSE(install(game,error,{}));EXPECT_NE(error.find("Контрольная сумма не совпала"),std::string::npos);preserved();
}
TEST_F(StoreDownload, UserCancellationPreservesInstalledGame){
 existing();EXPECT_FALSE(install(game,error,[](size_t,size_t){return false;}));EXPECT_EQ(error,"Загрузка отменена.");preserved();
}
TEST_F(StoreDownload, TruncatedNetworkTransferPreservesInstalledGame){
 existing();store_test::responses[game.url].failAfter=100;EXPECT_FALSE(install(game,error,{}));EXPECT_NE(error.find("Wi-Fi"),std::string::npos);preserved();
}
TEST_F(StoreDownload, SdWriteFailurePreservesInstalledGame){
 existing();store_test::failWrite=true;EXPECT_FALSE(install(game,error,{}));EXPECT_NE(error.find("SD-карту"),std::string::npos);preserved();
}
TEST_F(StoreDownload, SdCloseFailurePreservesInstalledGame){
 existing();store_test::failClose=true;EXPECT_FALSE(install(game,error,{}));EXPECT_NE(error.find("SD-карту"),std::string::npos);preserved();
}
TEST_F(StoreDownload, RejectsWrongBundleHeaderEvenWhenHashMatches){
 existing();data[0]='X';game.sha256=sha(data);store_test::responses[game.url].bytes=data;EXPECT_FALSE(install(game,error,{}));EXPECT_FALSE(error.empty());preserved();
}
TEST_F(StoreDownload, RefreshReplacesStaleCachedMetadataBeforeSuccessfulInstall){
 auto old=game;old.bytes-=2;old.sha256=std::string(64,'0');
 store_test::files["/games/textadv/catalog.json"]=catalog(old);
 std::vector<Game> games;ASSERT_TRUE(loadCachedCatalog(games));ASSERT_EQ(games.size(),1u);EXPECT_EQ(games[0].bytes,old.bytes);
 store_test::responses[CatalogUrl]={catalog(game),7};
 ASSERT_TRUE(refreshCatalog(games,error,{}))<<error;ASSERT_EQ(games.size(),1u);EXPECT_EQ(games[0].bytes,game.bytes);EXPECT_EQ(games[0].sha256,game.sha256);
 std::vector<Game> cached;ASSERT_TRUE(loadCachedCatalog(cached));ASSERT_EQ(cached.size(),1u);EXPECT_EQ(cached[0].sha256,game.sha256);
 ASSERT_TRUE(install(games[0],error,{}))<<error;EXPECT_EQ(store_test::files[path],data);
}
TEST_F(StoreDownload, InterruptedCatalogRefreshKeepsExistingCache){
 auto old=catalog(game);store_test::files["/games/textadv/catalog.json"]=old;
 store_test::responses[CatalogUrl]={catalog(game),7,40};
 std::vector<Game> games;EXPECT_FALSE(refreshCatalog(games,error,{}));EXPECT_EQ(store_test::files["/games/textadv/catalog.json"],old);
}
class LuaDownload : public StoreDownload {
 protected:
 const std::string luaPath="/games/apps/yoga.pga";
 void SetUp() override {
   StoreDownload::SetUp();data.assign(166,0);data[0]='P';data[1]='G';data[2]='A';data[3]='1';data[4]=1;data[8]=100;data[12]=50;
   game.id="yoga";game.runtime="lua";game.url=std::string(PackagePrefix)+"yoga.pga";game.bytes=data.size();game.sha256=sha(data);
   store_test::responses[game.url]={data,3};
 }
 Game newer(){auto g=game;g.version="2.0";auto b=data;b[40]=42;g.sha256=sha(b);store_test::responses[g.url]={b,7};return g;}
};
TEST_F(LuaDownload, CatalogLoadsRuntimeAndOfflineInstallationRemembersVersion) {
 store_test::responses[CatalogUrl]={catalog(game),7};std::vector<Game> games;
 ASSERT_TRUE(refreshCatalog(games,error,{}))<<error;ASSERT_EQ(games.size(),1u);EXPECT_EQ(games[0].runtime,"lua");
 ASSERT_TRUE(install(game,error,{}))<<error;EXPECT_TRUE(installed(game));EXPECT_FALSE(updateAvailable(game));EXPECT_EQ(installedVersion(game),game.version);
 const auto update=newer();EXPECT_TRUE(updateAvailable(update));
 // A refreshed catalog never prevents offline play of the still-installed version.
 store_test::responses.clear();EXPECT_TRUE(verifyInstalled(update,error))<<error;EXPECT_EQ(store_test::files[luaPath],data);
}
TEST_F(LuaDownload, UpdatesCodeIndependentlyAndKeepsProgress) {
 ASSERT_TRUE(install(game,error,{}))<<error;
 store_test::files["/games/apps/saves/yoga/state.bin"]={1,3,5};
 const auto update=newer();ASSERT_TRUE(install(update,error,{}))<<error;
 EXPECT_EQ(installedVersion(update),"2.0");EXPECT_FALSE(updateAvailable(update));EXPECT_TRUE(verifyInstalled(update,error))<<error;
 EXPECT_EQ(store_test::files["/games/apps/saves/yoga/state.bin"],(std::vector<uint8_t>{1,3,5}));
 EXPECT_FALSE(store_test::files.count(luaPath+".bak"));EXPECT_FALSE(store_test::files.count(luaPath+".meta.bak"));
}
TEST_F(LuaDownload, FailedReceiptCommitRestoresOldCodeAndVersion) {
 ASSERT_TRUE(install(game,error,{}))<<error;const auto oldReceipt=store_test::files[luaPath+".meta"];
 const auto update=newer();store_test::failRenameOnceTo=luaPath+".meta";
 EXPECT_FALSE(install(update,error,{}));EXPECT_EQ(store_test::files[luaPath],data);EXPECT_EQ(store_test::files[luaPath+".meta"],oldReceipt);
 EXPECT_TRUE(verifyInstalled(update,error))<<error;EXPECT_EQ(installedVersion(game),game.version);
}
TEST_F(LuaDownload, InterruptedUpdateRecoversMatchingBackupAndReceipt) {
 ASSERT_TRUE(install(game,error,{}))<<error;const auto oldReceipt=store_test::files[luaPath+".meta"];
 const auto update=newer();
 store_test::files[luaPath+".bak"]=data;store_test::files[luaPath+".meta.bak"]=oldReceipt;
 store_test::files.erase(luaPath+".meta");store_test::files[luaPath]=store_test::responses[game.url].bytes;
 EXPECT_TRUE(verifyInstalled(update,error))<<error;EXPECT_EQ(store_test::files[luaPath],data);EXPECT_EQ(installedVersion(game),game.version);
}
TEST_F(LuaDownload, InvalidApiNeverReplacesInstalledCode) {
 ASSERT_TRUE(install(game,error,{}));auto update=newer();auto& bad=store_test::responses[game.url].bytes;bad[4]=2;update.sha256=sha(bad);
 EXPECT_FALSE(install(update,error,{}));EXPECT_EQ(store_test::files[luaPath],data);EXPECT_TRUE(verifyInstalled(game,error));
}
TEST_F(LuaDownload, DeleteRetainsProgressAndReinstallContinues) {
 ASSERT_TRUE(install(game,error,{}));const std::string saved="/games/apps/saves/yoga/state.bin";store_test::files[saved]={9};
 ASSERT_TRUE(uninstall(game,error));EXPECT_FALSE(installed(game));EXPECT_EQ(store_test::files[saved],(std::vector<uint8_t>{9}));
 ASSERT_TRUE(install(game,error,{}));EXPECT_TRUE(verifyInstalled(game,error));EXPECT_EQ(store_test::files[saved],(std::vector<uint8_t>{9}));
}
TEST_F(LuaDownload, FullDeleteRemovesResourcesAllSavesAndOnlyYogaLegacyFiles) {
 ASSERT_TRUE(install(game,error,{}));
 for(const auto* key:{"/games/apps/saves/yoga/state.bin","/games/apps/saves/yoga/nested/other.bin","/.crosspoint/peg-english.bin","/.crosspoint/peg-triangle.bin.bak","/.crosspoint/peg-prefs.bin.tmp"})store_test::files[key]={9};
 store_test::files["/games/apps/saves/other/state.bin"]={8};store_test::files["/.crosspoint/reader.bin"]={7};
 ASSERT_TRUE(uninstall(game,error,true))<<error;
 EXPECT_FALSE(installed(game));EXPECT_EQ(store_test::files.size(),2u);EXPECT_EQ(store_test::files["/games/apps/saves/other/state.bin"],(std::vector<uint8_t>{8}));
 EXPECT_EQ(store_test::files["/.crosspoint/reader.bin"],(std::vector<uint8_t>{7}));
}

TEST_F(LuaDownload, FifteenDeletePreservesOrRemovesItsOwnSavesAndLegacyOnly) {
 game.id="fifteen";game.url=std::string(PackagePrefix)+"fifteen.pga";
 store_test::responses[game.url]={data,17};ASSERT_TRUE(install(game,error,{}))<<error;
 const std::string save="/games/apps/saves/fifteen/session.bin";
 store_test::files[save]={9};store_test::files["/.crosspoint/fifteen.bin"]={1};
 store_test::files["/.crosspoint/fifteen_prefs.bin.bak"]={1};store_test::files["/.crosspoint/peg-english.bin"]={2};
 ASSERT_TRUE(uninstall(game,error,false));EXPECT_EQ(store_test::files[save],(std::vector<uint8_t>{9}));
 ASSERT_TRUE(install(game,error,{}));ASSERT_TRUE(uninstall(game,error,true))<<error;
 EXPECT_FALSE(store_test::files.count(save));EXPECT_FALSE(store_test::files.count("/.crosspoint/fifteen.bin"));
 EXPECT_FALSE(store_test::files.count("/.crosspoint/fifteen_prefs.bin.bak"));
 EXPECT_EQ(store_test::files["/.crosspoint/peg-english.bin"],(std::vector<uint8_t>{2}));
}

TEST_F(LuaDownload, KakuroDeleteKeepsOrRemovesProgressStatisticsAndLegacyOnly) {
 game.id="kakuro";game.url=std::string(PackagePrefix)+"kakuro.pga";
 store_test::responses[game.url]={data,17};ASSERT_TRUE(install(game,error,{}))<<error;
 const std::string save="/games/apps/saves/kakuro/session.bin";
 store_test::files[save]={9};store_test::files["/.crosspoint/kakuro_v2.bin"]={1};
 store_test::files["/.crosspoint/kakuro_v2_stats.bin.tmp"]={1};store_test::files["/.crosspoint/fifteen.bin"]={2};
 ASSERT_TRUE(uninstall(game,error,false));EXPECT_TRUE(store_test::files.count(save));
 ASSERT_TRUE(install(game,error,{}));ASSERT_TRUE(uninstall(game,error,true))<<error;
 EXPECT_FALSE(store_test::files.count(save));EXPECT_FALSE(store_test::files.count("/.crosspoint/kakuro_v2.bin"));
 EXPECT_FALSE(store_test::files.count("/.crosspoint/kakuro_v2_stats.bin.tmp"));
 EXPECT_EQ(store_test::files["/.crosspoint/fifteen.bin"],(std::vector<uint8_t>{2}));
}

TEST_F(LuaDownload, ThreeExternalGamesRetainOrFullyDeleteTheirOwnLegacyData) {
 for(const auto& id:{"sudoku","sokoban","hangman"}){
  store_test::resetStorage();game.id=id;game.url=std::string(PackagePrefix)+id+".pga";store_test::responses[game.url]={data,17};
  ASSERT_TRUE(install(game,error,{}))<<error;
  const std::string saved="/games/apps/saves/"+game.id+"/session.bin";store_test::files[saved]={9};
  std::vector<std::string> legacy;
  if(game.id=="sudoku")legacy={"sudoku","sudoku_stats"};
  if(game.id=="sokoban")legacy={"sokoban"};
  if(game.id=="hangman")legacy={"hangman","hangman_stats","hangman_prefs"};
  for(const auto& name:legacy)for(const auto* suffix:{".bin",".bin.bak",".bin.tmp"})store_test::files["/.crosspoint/"+name+suffix]={1};
  store_test::files["/.crosspoint/kakuro_v2.bin"]={7};
  ASSERT_TRUE(uninstall(game,error,false));EXPECT_TRUE(store_test::files.count(saved));
  ASSERT_TRUE(install(game,error,{}));ASSERT_TRUE(uninstall(game,error,true))<<error;EXPECT_FALSE(store_test::files.count(saved));
  for(const auto& name:legacy)for(const auto* suffix:{".bin",".bin.bak",".bin.tmp"})EXPECT_FALSE(store_test::files.count("/.crosspoint/"+name+suffix));
  EXPECT_EQ(store_test::files["/.crosspoint/kakuro_v2.bin"],(std::vector<uint8_t>{7}));
 }
}

TEST_F(LuaDownload, DelveDeletionPreservesOrRemovesBothSlotsAndScalePreference) {
 prefs_test::values.clear();prefs_test::fail=false;
 game.id="delve";game.url=std::string(PackagePrefix)+"delve.pga";store_test::responses[game.url]={data,17};
 ASSERT_TRUE(install(game,error,{}))<<error;const std::string saved="/games/apps/saves/delve/session.bin";
 store_test::files[saved]={1};store_test::files["/.crosspoint/delve-a.bin"]={2};store_test::files["/.crosspoint/delve-b.bin.bak"]={3};
 prefs_test::values["delve-ui/scale"]=1;store_test::files["/.crosspoint/kakuro_v2.bin"]={7};
 ASSERT_TRUE(uninstall(game,error,false));EXPECT_TRUE(store_test::files.count(saved));EXPECT_EQ(prefs_test::values["delve-ui/scale"],1);
 ASSERT_TRUE(install(game,error,{}));ASSERT_TRUE(uninstall(game,error,true))<<error;
 EXPECT_FALSE(store_test::files.count(saved));EXPECT_FALSE(store_test::files.count("/.crosspoint/delve-a.bin"));EXPECT_FALSE(store_test::files.count("/.crosspoint/delve-b.bin.bak"));
 EXPECT_FALSE(prefs_test::values.count("delve-ui/scale"));EXPECT_EQ(store_test::files["/.crosspoint/kakuro_v2.bin"],(std::vector<uint8_t>{7}));
}

TEST_F(LuaDownload, CaseFilesDeletionPreservesOrRemovesItsProgressAndOnlyItsLegacy) {
 game.id="casefiles";game.url=std::string(PackagePrefix)+"casefiles.pga";store_test::responses[game.url]={data,17};
 ASSERT_TRUE(install(game,error,{}));const std::string saved="/games/apps/saves/casefiles/session.bin";store_test::files[saved]={1};
 for(const auto* suffix:{".bin",".bin.bak",".bin.tmp"})store_test::files[std::string("/.crosspoint/casefiles")+suffix]={2};
 store_test::files["/.crosspoint/delve-a.bin"]={7};
 ASSERT_TRUE(uninstall(game,error,false));EXPECT_TRUE(store_test::files.count(saved));
 ASSERT_TRUE(install(game,error,{}));ASSERT_TRUE(uninstall(game,error,true))<<error;EXPECT_FALSE(store_test::files.count(saved));
 for(const auto* suffix:{".bin",".bin.bak",".bin.tmp"})EXPECT_FALSE(store_test::files.count(std::string("/.crosspoint/casefiles")+suffix));
 EXPECT_EQ(store_test::files["/.crosspoint/delve-a.bin"],(std::vector<uint8_t>{7}));
}

TEST_F(LuaDownload, LamplighterDeletionPreservesOrRemovesItsProgressAndOnlyItsLegacy) {
 game.id="lamplighter";game.url=std::string(PackagePrefix)+"lamplighter.pga";store_test::responses[game.url]={data,17};
 ASSERT_TRUE(install(game,error,{}));const std::string saved="/games/apps/saves/lamplighter/session.bin";store_test::files[saved]={1};
 for(const auto* suffix:{".bin",".bin.bak",".bin.tmp"})store_test::files[std::string("/.crosspoint/lamplighter")+suffix]={2};
 store_test::files["/.crosspoint/delve-a.bin"]={7};
 ASSERT_TRUE(uninstall(game,error,false));EXPECT_TRUE(store_test::files.count(saved));
 ASSERT_TRUE(install(game,error,{}));ASSERT_TRUE(uninstall(game,error,true))<<error;EXPECT_FALSE(store_test::files.count(saved));
 for(const auto* suffix:{".bin",".bin.bak",".bin.tmp"})EXPECT_FALSE(store_test::files.count(std::string("/.crosspoint/lamplighter")+suffix));
 EXPECT_EQ(store_test::files["/.crosspoint/delve-a.bin"],(std::vector<uint8_t>{7}));
}

TEST_F(LuaDownload, ListingReadsOnlyShortHeadersEvenForLargeInstalledGames) {
 data.resize(16+128*1024+50);data[8]=0;data[9]=0;data[10]=2;data[11]=0;
 game.bytes=data.size();game.sha256=sha(data);
 for(int i=0;i<10;++i){auto entry=game;entry.id="test-"+std::to_string(i);entry.url=std::string(PackagePrefix)+entry.id+".pga";store_test::files[packagePath(entry)]=data;}
 store_test::readBytes=0;
 for(int i=0;i<10;++i){auto entry=game;entry.id="test-"+std::to_string(i);entry.url=std::string(PackagePrefix)+entry.id+".pga";EXPECT_TRUE(installed(entry));}
 EXPECT_EQ(store_test::readBytes,10u*76u);
}
TEST_F(LuaDownload, FastListingDoesNotReplaceIntegrityCheckAtLaunch) {
 store_test::files[luaPath]=data;store_test::files[luaPath][100]^=1;
 store_test::readBytes=0;EXPECT_TRUE(installed(game));EXPECT_EQ(store_test::readBytes,76u);
 EXPECT_FALSE(verifyInstalled(game,error));EXPECT_FALSE(error.empty());
 EXPECT_GE(store_test::readBytes,76u+data.size());
}
TEST_F(LuaDownload, FastListingRecognizesBackupAndOlderInstalledVersion) {
 store_test::files[luaPath+".bak"]=data;auto latest=game;latest.version="9.0";latest.bytes+=10;
 store_test::readBytes=0;EXPECT_TRUE(installed(latest));EXPECT_EQ(store_test::readBytes,76u);
 EXPECT_TRUE(verifyInstalled(game,error));EXPECT_EQ(store_test::files[luaPath],data);
}

TEST_F(StoreDownload, StaleCatalogDoesNotAdvertiseDowngradeAsAnUpdate) {
 game.version="1.1.0";ASSERT_TRUE(install(game,error,{}));
 auto cached=game;cached.version="1.0.9";cached.sha256=std::string(64,'a');
 EXPECT_FALSE(updateAvailable(cached));EXPECT_EQ(installedVersion(cached),"1.1.0");
}
TEST_F(StoreDownload, NewerNumericVersionAndSameVersionReissueAreUpdates) {
 game.version="1.9.0";ASSERT_TRUE(install(game,error,{}));
 auto newer=game;newer.version="1.10.0";EXPECT_TRUE(updateAvailable(newer));
 auto reissue=game;reissue.sha256=std::string(64,'a');EXPECT_TRUE(updateAvailable(reissue));
 auto equivalent=game;equivalent.version="1.9";EXPECT_FALSE(updateAvailable(equivalent));
}
TEST_F(StoreDownload, BackupReceiptReportsStatusWithoutChangingStorage) {
 ASSERT_TRUE(install(game,error,{}));
 store_test::files[path+".meta.bak"]=store_test::files[path+".meta"];store_test::files.erase(path+".meta");
 const auto original=store_test::files;
 EXPECT_EQ(installedVersion(game),game.version);EXPECT_FALSE(updateAvailable(game));
 EXPECT_EQ(store_test::files,original);
}
TEST_F(StoreDownload, LegacyMissingReceiptRemainsAvailableForRepair) {
 ASSERT_TRUE(install(game,error,{}));store_test::files.erase(path+".meta");
 EXPECT_TRUE(installedVersion(game).empty());EXPECT_TRUE(updateAvailable(game));
}

}

namespace {
std::vector<uint8_t> packageFixture(const char* name){
 const auto source=std::filesystem::path(__FILE__).parent_path()/"../../game-store/packages"/name;
 std::ifstream input(source,std::ios::binary);
 EXPECT_TRUE(input.good())<<source;
 return {std::istreambuf_iterator<char>(input),{}};
}
// Store tests need only the release, serial and locale, never a private story.
std::vector<uint8_t> storyFixture(uint8_t release, const char* serial, size_t size=1112) {
 auto bytes=bundle();
 bytes[15]=release;
 std::copy_n(serial,6,bytes.begin()+30);
 bytes.resize(size,' ');
 const auto locale=size-1012;
 for(int i=0;i<4;++i)bytes[8+i]=uint8_t(locale>>(8*i));
 std::fill(bytes.begin()+1012,bytes.end(),' ');
 const std::string json=R"({"schema":1,"language":"ru"})";
 std::copy(json.begin(),json.end(),bytes.begin()+1012);
 return bytes;
}
TEST_F(StoreDownload, SDOfflineLifecycle){
 store_test::responses.clear();
 std::vector<Game> found;
 ASSERT_TRUE(scanSD(found,error))<<error;
 EXPECT_TRUE(found.empty());
 const std::string dir="/games/install/";
 auto& files=store_test::files;
 files[dir+"witness.pga"]=packageFixture("witness-2.0.0.pga");
 files[dir+"zork1-ru-1.1.4.pgt"]=packageFixture("zork1-ru-1.1.4.pgt");
 files[dir+"broken.pgt"]={1,2,3};
 files[dir+"nested/other.pga"]=files[dir+"witness.pga"];
 files[dir+"other.txt"]=data;
 ASSERT_TRUE(scanSD(found,error))<<error;
 ASSERT_EQ(found.size(),2u);
 std::set<std::string> ids;
 for(const auto& local:found){
  ids.insert(local.id);
  const auto bytes=files.at(local.sdFile);
  EXPECT_EQ(local.sha256,sha(bytes));
  ASSERT_TRUE(installSD(local,error,{}))<<error;
  EXPECT_EQ(files.at(packagePath(local)),bytes);
  EXPECT_EQ(files.at(local.sdFile),bytes);
  EXPECT_TRUE(verifyInstalled(local,error))<<error;
 }
 EXPECT_EQ(ids,(std::set<std::string>{"witness","zork1-ru"}));
 std::vector<Game> catalogList;
 appendLocalInstalled(catalogList);
 appendLocalInstalled(catalogList);
 ASSERT_EQ(catalogList.size(),2u);
 for(const auto& g:catalogList){
  EXPECT_TRUE(g.sdFile.empty());
  EXPECT_TRUE(verifyInstalled(g,error))<<error;
  ASSERT_TRUE(uninstall(g,error,false))<<error;
 }
 catalogList.clear();
 appendLocalInstalled(catalogList);
 EXPECT_TRUE(catalogList.empty());
 for(const auto& g:found)EXPECT_TRUE(installSD(g,error,{}))<<error;
}
TEST_F(StoreDownload, SDFailedReplacementPreservesPreviousPackage){
 const std::string file="/games/install/zork1-ru-1.1.4.pgt";
 auto& bytes=store_test::files[file];
 bytes=packageFixture("zork1-ru-1.1.4.pgt");
 std::vector<Game> found;
 ASSERT_TRUE(scanSD(found,error))<<error;
 ASSERT_EQ(found.size(),1u);
 existing();
 EXPECT_FALSE(installSD(found[0],error,[](size_t,size_t){return false;}));
 preserved();
 store_test::failWrite=true;
 EXPECT_FALSE(installSD(found[0],error,{}));
 preserved();
 store_test::failWrite=false;
 bytes[500]^=1;
 EXPECT_FALSE(installSD(found[0],error,{}));
 preserved();
}
}

TEST_F(StoreDownload, PrivatePlanetfallMigration){
 const std::string original="/games/textadv/planetfall-ru.pgt",source="/games/install/planetfall-ru.pgt";
 auto& files=store_test::files;
 files[original]=files[source]=storyFixture(37,"851003",357190);
 std::vector<Game> list;
 appendLocalInstalled(list);
 ASSERT_EQ(list.size(),1u);
 // A synthetic legacy header must not pass the real package digest check.
 EXPECT_FALSE(verifyInstalled(list.front(),error));
 error.clear();
 ASSERT_TRUE(uninstall(list.front(),error,false))<<error;
 ASSERT_TRUE(scanSD(list,error))<<error;
 ASSERT_EQ(list.size(),1u);
 ASSERT_EQ(list.front().id,"planetfall-ru");
 ASSERT_TRUE(installSD(list.front(),error,{}))<<error;
 EXPECT_EQ(files.at(original),files.at(source));
 list.clear();
 appendLocalInstalled(list);
 ASSERT_EQ(list.size(),1u);
 ASSERT_TRUE(verifyInstalled(list.front(),error))<<error;
}
TEST_F(StoreDownload, ZorkThreeInstallation){
 const std::string original="/games/textadv/zork3-ru.pgt",source="/games/install/zork3-ru.pgt";
 auto& files=store_test::files;
 files[source]=storyFixture(25,"860811");
 std::vector<Game> list;
 ASSERT_TRUE(scanSD(list,error))<<error;
 ASSERT_EQ(list.size(),1u);
 ASSERT_EQ(list.front().id,"zork3-ru");
 ASSERT_TRUE(installSD(list.front(),error,{}))<<error;
 EXPECT_EQ(files.at(original),files.at(source));
 list.clear();
 appendLocalInstalled(list);
 ASSERT_EQ(list.size(),1u);
 ASSERT_TRUE(verifyInstalled(list.front(),error))<<error;
}

TEST_F(StoreDownload, IllustratedBundleInstallsAndChecksAllPixels){
 auto& files=store_test::files;
 const std::string dest="/games/textadv/zork3-ru.pgt";
 auto bytes=storyFixture(25,"860811");
 bytes[3]='2';
 const size_t base=bytes.size();
 auto appendUint32LE=[&](uint32_t n){for(int i=0;i<4;++i)bytes.push_back(uint8_t(n>>(8*i)));};
 bytes.insert(bytes.end(),{'A','R','T','1'});
 appendUint32LE(1);appendUint32LE(1);appendUint32LE(42);appendUint32LE(0xc260ff9fu);
 bytes.resize(bytes.size()+14112,0);
 auto& src=files["/games/install/zork3-ru.pgt"];
 src=bytes;
 std::vector<Game> list;
 ASSERT_TRUE(scanSD(list,error))<<error;
 ASSERT_EQ(list.size(),1u);
 ASSERT_TRUE(installSD(list.front(),error,{}))<<error;
 list.clear();
 appendLocalInstalled(list);
 ASSERT_EQ(list.size(),1u);
 EXPECT_TRUE(verifyInstalled(list.front(),error))<<error;
 files.at(dest).back()^=1;
 EXPECT_FALSE(verifyInstalled(list.front(),error));
 for(size_t index:{base,base+4,base+8,bytes.size()-1}){
   src=bytes;
   src[index]^=0x80;
   list.clear();
   ASSERT_TRUE(scanSD(list,error))<<error;
   EXPECT_TRUE(list.empty())<<index;
   EXPECT_NE(error.find("иллюстраций"),std::string::npos)<<error;
 }
}

TEST_F(StoreDownload, IllustratedPlanetfallReceipt){
 auto& files=store_test::files;
 const std::string path="/games/textadv/planetfall-ru.pgt";
 auto bytes=storyFixture(37,"851003");
 bytes[3]='2';
 const std::array<uint8_t,20> art={'A','R','T','1',1,0,0,0,1,0,0,0,42,0,0,0,0x9f,0xff,0x60,0xc2};
 bytes.insert(bytes.end(),art.begin(),art.end());
 bytes.resize(bytes.size()+14112,0);
 files["/games/install/planetfall-ru.pgt"]=bytes;
 std::vector<Game> list;
 ASSERT_TRUE(scanSD(list,error))<<error;
 ASSERT_EQ(list.size(),1u);
 ASSERT_TRUE(installSD(list.front(),error,{}))<<error;
 ASSERT_EQ(files.at(path),bytes);
 list.clear();
 appendLocalInstalled(list);
 ASSERT_EQ(list.size(),1u);
 ASSERT_TRUE(verifyInstalled(list.front(),error))<<error;
 files["/games/install/planetfall-ru.pgt"]=files.at(path);
 list.clear();
 ASSERT_TRUE(scanSD(list,error))<<error;
 ASSERT_EQ(list.size(),1u);
 ASSERT_EQ(list.front().id,"planetfall-ru");
}
