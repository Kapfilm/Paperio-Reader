#include "LuaGameActivity.h"
#include "AppSaveCodec.h"
#include "LegacyGameSaves.h"
#if FREEINK_DEVICE_X4CLASSIC
#include <ArduinoJson.h>
#include <HalStorage.h>
#include <HalClock.h>
#include <WiFi.h>
#include <Preferences.h>
#include <ctime>
#include <map>
#include "WifiCredentialStore.h"
#include "CrossPointSettings.h"
#include "activities/NetworkMemoryTrim.h"
#include <algorithm>
#include <cstring>
#include "activities/games/store/GameStoreModel.h"
#include "activities/games/store/GameStoreBackend.h"
#include "components/UITheme.h"
#include "UiFonts.h"
#include "fontIds.h"
namespace {
bool read(const std::string& path,std::string& bytes,size_t max){
  HalFile f;if(!Storage.openFileForRead("APP",path,f) || f.size()>max)return false;
  bytes.assign(f.size(),'\0');return f.read(bytes.data(),bytes.size())==int(bytes.size());
}
int gameFont(int font){return font==1?UI_12_FONT_ID:font==3 || font==4?UI_HINT_FONT_ID:font==5?STATUS_LARGE_FONT_ID:UI_10_FONT_ID;}
void configureTextMetrics(paperio_apps::LuaGameRuntime& vm,const GfxRenderer& graphics){
  vm.setTextWidth([&graphics](const std::string& text,int font){
    return font==4?graphics.getTextWidthScaled(gameFont(font),text.c_str(),EpdFontFamily::REGULAR,0.5f):graphics.getTextWidth(gameFont(font),text.c_str());
  });
  vm.setLineHeight([&graphics](int font){return font==4?int(graphics.getLineHeight(gameFont(font))*0.5f+0.5f):graphics.getLineHeight(gameFont(font));});
  vm.setTextHeight([&graphics](int font){return font==4?int(graphics.getTextHeight(gameFont(font))*0.5f+0.5f):graphics.getTextHeight(gameFont(font));});
}
bool keyValid(const std::string& key){return game_store::validId(key);}
}
bool LuaGameActivity::loadPackage(){
  const std::string prefix="/games/apps/";
  if(path_.rfind(prefix,0)!=0 || path_.size()<prefix.size()+5 || path_.substr(path_.size()-4)!=".pga")return false;
  id_=path_.substr(prefix.size(),path_.size()-prefix.size()-4);
  if(!game_store::validId(id_))return false;
  std::string bytes;if(!read(path_,bytes,256*1024) || bytes.size()<16)return false;
  const auto* b=reinterpret_cast<const uint8_t*>(bytes.data());
  const size_t source=game_store::little32(b+8),manifest=game_store::little32(b+12);
  if(bytes.compare(0,4,"PGA1") || game_store::little32(b+4)!=1 || source==0 || source>128*1024 || manifest<2 ||
     manifest>4096 || source+manifest+16!=bytes.size())return false;
  JsonDocument doc;
  if(deserializeJson(doc,bytes.data()+16+source,manifest) || doc["id"].as<std::string>()!=id_ ||
     doc["runtime"].as<std::string>()!="lua" || doc["api"].as<int>()!=1)return false;
  folder_="/games/apps/saves/"+id_;
  migrateLegacy();
  if(!Storage.ensureDirectoryExists(folder_.c_str()))return false;
  configureTextMetrics(runtime_,renderer);
  runtime_.setDate([]{
    const auto now=HalClock::now();if(now<=0)return uint32_t(0);
    tm date{};localtime_r(&now,&date);return uint32_t((date.tm_year+1900)*10000+(date.tm_mon+1)*100+date.tm_mday);
  });
  runtime_.setStorage([this](const std::string& key){return loadValue(key);},
                      [this](const std::string& key,const std::string& value){return saveValue(key,value);});
  if(!runtime_.load(std::string_view(bytes.data()+16,source),error_))return false;
  if(id_=="sokoban" && !legacyPayload_.empty() && (legacyPayload_.size()>2048 || !saveValue("sokoban-sleep",legacyPayload_)))return false;
  return runtime_.init(loadValue("session"),resume_,error_);
}
void LuaGameActivity::migrateLegacy(){
  const auto keys=paperio_apps::legacyGameSaves(id_);
  if(keys.empty() || loadValue("migration-complete")=="1")return;
  if(!Storage.ensureDirectoryExists(folder_.c_str()))return;
  bool complete=true;
  for(const auto& key:keys){
    for(const char* suffix:{"",".bak",".tmp"}){
      std::string bytes;
      if(read(std::string("/.crosspoint/")+key.first+".bin"+suffix,bytes,id_=="delve"?8300:2048) && !bytes.empty()){
        const std::string ownKey=key.second+(suffix[0]? (suffix[1]=='b'?"-backup":"-temporary") : "");
        if(loadValue(ownKey).empty() && !saveValue(ownKey,bytes))complete=false;
      }
    }
  }
  if(id_=="delve" && loadValue("delve-view").empty()){
    Preferences prefs;uint8_t scale=0;
    if(prefs.begin("delve-ui",true)){scale=prefs.getUChar("scale",0);prefs.end();}
    if(!saveValue("delve-view",scale==1?"1":"0"))complete=false;
  }
  if(complete)saveValue("migration-complete","1");
}
std::string LuaGameActivity::loadValue(const std::string& key) const{
  if(!keyValid(key))return {};
  const auto path=folder_+"/"+key+".bin";
  for(const auto& candidate:{path,path+".bak",path+".tmp"}){
    std::string bytes,value;
    if(read(candidate,bytes,paperio_apps::LuaGameRuntime::SaveLimit+8) && paperio_apps::unpackSave(bytes,value))return value;
  }
  return {};
}
bool LuaGameActivity::saveValue(const std::string& key,const std::string& bytes){
  if(!keyValid(key) || bytes.size()>paperio_apps::LuaGameRuntime::SaveLimit || !Storage.ensureDirectoryExists(folder_.c_str()))return false;
  const auto path=folder_+"/"+key+".bin",temp=path+".tmp",backup=path+".bak";
  const auto stored=paperio_apps::packSave(bytes);
  HalFile f;if(!Storage.openFileForWrite("APP",temp,f))return false;
  const bool written=f.write(reinterpret_cast<const uint8_t*>(stored.data()),stored.size())==stored.size();
  f.flush();const bool closed=f.close();
  std::string check;
  if(!written || !closed || !read(temp,check,paperio_apps::LuaGameRuntime::SaveLimit+8) || check!=stored){Storage.remove(temp.c_str());return false;}
  if(Storage.exists(path.c_str())){
    std::string old,value;
    const bool oldValid=read(path,old,paperio_apps::LuaGameRuntime::SaveLimit+8) && paperio_apps::unpackSave(old,value);
    if(oldValid){
      if(Storage.exists(backup.c_str()) && !Storage.remove(backup.c_str()))return false;
      if(!Storage.rename(path.c_str(),backup.c_str()))return false;
    } else if(!Storage.remove(path.c_str()))return false;
  }
  if(!Storage.rename(temp.c_str(),path.c_str())){
    if(!Storage.exists(path.c_str()) && Storage.exists(backup.c_str()))Storage.rename(backup.c_str(),path.c_str());
    return false;
  }
  return true;
}
bool LuaGameActivity::persist(){
  if(!ready_)return true;
  LOG_INF("APP","Saving session");
  std::string value;
  saveFailed_=!runtime_.serialize(value,error_) || !saveValue("session",value);
  LOG_INF("APP","Session saved=%d",!saveFailed_);
  return !saveFailed_;
}
bool LuaGameActivity::refreshFrame(){
  if(!runtime_.render(renderer.getScreenWidth(),renderer.getScreenHeight(),error_)){ready_=false;return false;}
  return true;
}
void LuaGameActivity::onEnter(){
  Activity::onEnter();renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  ready_=loadPackage();if(!ready_ && error_.empty())error_="Не удалось открыть пакет игры. Переустановите её из магазина.";
  if(ready_)refreshFrame();
  LOG_INF("APP","Loaded id=%s ready=%d commands=%u",id_.c_str(),ready_,unsigned(runtime_.frame().size()));
  requestUpdate();
}
void LuaGameActivity::onExit(){persist();Activity::onExit();}
void LuaGameActivity::event(const char* key){
  bool pending=false;
  {
    RenderLock lock;
    if(!ready_)return;
    if(!runtime_.event(key,error_)){ready_=false;}
    else {pending=runtime_.wantsTick();if(!pending)persist();if(std::strcmp(key,"tick")!=0 || !pending)refreshFrame();}
  }
  if(ready_ && runtime_.exitRequested() && !saveFailed_){if(resume_)activityManager.goToGames();else finish();return;}
  if(std::strcmp(key,"tick")!=0 || !pending)requestUpdate();
}
bool LuaGameActivity::onLongBack(){
  if(!ready_){if(resume_)activityManager.goToGames();else finish();return true;}
  event("long_back");return true;
}
void LuaGameActivity::loop(){
  if(!ready_){
    if(mappedInput.wasReleased(MappedInputManager::Button::Back)){
      if(resume_)activityManager.goToGames();else finish();
    }
    return;
  }
  using Button=MappedInputManager::Button;using Action=paperio_apps::AppHoldButton::Action;
  const auto mask=runtime_.requestedHolds();const bool holdConfirm=(mask&1)!=0,holdRight=(mask&2)!=0;
  const auto confirm=confirmHold_.update(holdConfirm,mappedInput.wasPressed(Button::Confirm),mappedInput.isPressed(Button::Confirm),mappedInput.wasReleased(Button::Confirm),millis());
  const auto right=rightHold_.update(holdRight,mappedInput.wasPressed(Button::Right),mappedInput.isPressed(Button::Right),mappedInput.wasReleased(Button::Right),millis());
  if(confirm==Action::Long){event("long_confirm");return;}
  if(right==Action::Long){event("long_right");return;}
  const auto arrow=[&](Button button,const char* key){
    if(runtime_.repeatsArrows())navigator_.onPressAndContinuous({button},[&]{event(key);});
    else if(mappedInput.wasPressed(button))event(key);
  };
  arrow(Button::Up,"up");arrow(Button::Down,"down");arrow(Button::Left,"left");
  if(right==Action::Short)event("right");
  else if(!holdRight && right!=Action::IgnoreRelease && !rightHold_.blocksNormal())arrow(Button::Right,"right");
  if(confirm==Action::Short || (!holdConfirm && confirm!=Action::IgnoreRelease && !confirmHold_.blocksNormal() && mappedInput.wasReleased(Button::Confirm)))event("confirm");
  else if(mappedInput.wasReleased(Button::Back))event("back");
  else if(mappedInput.wasReleased(Button::Power))event("undo");
  else if(runtime_.wantsTick())event("tick");
}
void LuaGameActivity::drawFrame(){
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);renderer.clearScreen();
  const auto& m=UITheme::getInstance().getMetrics();
  const int w=renderer.getScreenWidth(),h=renderer.getScreenHeight();
  if(!ready_){
    GUI.drawHeader(renderer,Rect{0,m.topPadding,w,m.headerHeight},title_.c_str());
    int y=m.topPadding+m.headerHeight+20;
    for(const auto& line:renderer.wrappedText(UI_10_FONT_ID,error_.c_str(),w-32,12)){
      renderer.drawText(UI_10_FONT_ID,16,y,line.c_str());y+=renderer.getLineHeight(UI_10_FONT_ID)+4;
    }
    const auto labels=mappedInput.mapLabels("Назад","","","");GUI.drawButtonHints(renderer,labels.btn1,labels.btn2,labels.btn3,labels.btn4,true);
  } else for(const auto& c:runtime_.frame()){
    using Kind=paperio_apps::DrawCommand::Kind;
    switch(c.kind){
      case Kind::Header:GUI.drawHeader(renderer,Rect{0,m.topPadding,w,m.headerHeight},c.text.c_str());break;
      case Kind::Hints:{const auto labels=mappedInput.mapLabels(c.hints[0].c_str(),c.hints[1].c_str(),c.hints[2].c_str(),c.hints[3].c_str());
        GUI.drawButtonHints(renderer,labels.btn1,labels.btn2,labels.btn3,labels.btn4,true);break;}
      case Kind::Text:{const int font=c.font==1?UI_12_FONT_ID:c.font==3?UI_HINT_FONT_ID:c.font==5?STATUS_LARGE_FONT_ID:UI_10_FONT_ID;
        if(c.font==4)renderer.drawTextScaled(UI_HINT_FONT_ID,c.x,c.y,c.text.c_str(),!c.white,EpdFontFamily::REGULAR,0.5f);
        else renderer.drawText(font,c.x,c.y,c.text.c_str(),!c.white);break;}
      case Kind::Rect:if(c.filled)renderer.fillRect(c.x,c.y,c.w,c.h,!c.white);else renderer.drawRect(c.x,c.y,c.w,c.h,c.width,!c.white);break;
      case Kind::Line:renderer.drawLine(c.x,c.y,c.x2,c.y2,c.width,true);break;
      case Kind::Bitmap:{
        std::array<uint16_t,16> rows{};
        for(int row=0;row<16;++row)for(int digit=0;digit<4;++digit){
          const char hex=c.text[row*4+digit];const unsigned nibble=hex<='9'?unsigned(hex-'0'):hex<='F'?unsigned(hex-'A'+10):unsigned(hex-'a'+10);
          rows[row]=uint16_t((rows[row]<<4)|nibble);
        }
        for(int py=0;py<c.h;++py)for(int px=0;px<c.w;++px)
          if(rows[py*16/c.h] & (0x8000u>>(px*16/c.w)))renderer.drawPixel(c.x+px,c.y+py,!c.white);
        break;
      }
      case Kind::Circle:if(c.filled)renderer.fillRoundedRect(c.x-c.r,c.y-c.r,2*c.r+1,2*c.r+1,c.r,c.white?Color::White:Color::Black);
        else renderer.drawRoundedRect(c.x-c.r,c.y-c.r,2*c.r+1,2*c.r+1,c.width,c.r,!c.white);break;
    }
  }
  if(saveFailed_)renderer.drawText(UI_HINT_FONT_ID,16,h-m.buttonHintsHeight-22,"Не удалось сохранить прогресс");
}
void LuaGameActivity::render(RenderLock&&){drawFrame();renderer.displayBuffer(HalDisplay::FAST_REFRESH);}
void LuaGameActivity::prepareFramebufferForCapture(){drawFrame();}
std::string LuaGameActivity::checkInstalledYoga(const std::string& id,GfxRenderer* graphics){
  std::vector<game_store::Game> games;if(!game_store::loadCachedCatalog(games))return "LUA_CHECK:NO_CATALOG";
  for(const auto& game:games)if(game.id==id && game.runtime=="lua"){
    std::string error;if(!game_store::verifyInstalled(game,error))return "LUA_CHECK:NOT_INSTALLED "+error;
    std::string bytes;if(!read(game_store::packagePath(game),bytes,256*1024) || bytes.size()<16)return "LUA_CHECK:PACKAGE_FAILED";
    const auto length=game_store::little32(reinterpret_cast<const uint8_t*>(bytes.data())+8);
    if(length>bytes.size()-16)return "LUA_CHECK:PACKAGE_FAILED";
    paperio_apps::LuaGameRuntime runtime;
    if(graphics)configureTextMetrics(runtime,*graphics);
    runtime.setDate([]{return uint32_t(20261203);});
    runtime.setSeed([]{return uint32_t(123456);});
    runtime.setClock([]{return uint64_t(100);});
    std::map<std::string,std::string> temporarySaves;
    runtime.setStorage([&](const std::string& key){return temporarySaves[key];},
                       [&](const std::string& key,const std::string& value){temporarySaves[key]=value;return true;});
    const auto settle=[&](paperio_apps::LuaGameRuntime& vm){
      for(unsigned tick=0;vm.wantsTick();++tick){
        if(tick>=20000){error="background task did not finish";return false;}
        if(!vm.event("tick",error))return false;
      }
      return true;
    };
    if(!runtime.load(std::string_view(bytes.data()+16,length),error) || !runtime.init("",false,error) || !settle(runtime) || !runtime.render(480,800,error))return "LUA_CHECK:FAILED "+error;
    for(const char* key:{"confirm","up","up","confirm","down","down","confirm"})
      if(!runtime.event(key,error) || !settle(runtime))return "LUA_CHECK:INPUT_FAILED "+error;
    std::string saved;
    if(!runtime.serialize(saved,error) || saved.empty() || (id=="yoga" && (saved.size()!=20 || saved[17]!=1)))return "LUA_CHECK:MOVE_FAILED";
    if(!runtime.render(480,800,error))return "LUA_CHECK:RENDER_FAILED "+error;
    const auto commands=runtime.frame().size(),heap=runtime.heapBytes();
    runtime.reset();
    paperio_apps::LuaGameRuntime restored;
    if(graphics)configureTextMetrics(restored,*graphics);
    restored.setDate([]{return uint32_t(20261203);});
    restored.setSeed([]{return uint32_t(123456);});
    restored.setClock([]{return uint64_t(100);});
    restored.setStorage([&](const std::string& key){return temporarySaves[key];},
                        [&](const std::string& key,const std::string& value){temporarySaves[key]=value;return true;});
    if(!restored.load(std::string_view(bytes.data()+16,length),error) || !restored.init(saved,true,error) || !settle(restored))return "LUA_CHECK:RESTORE_FAILED "+error;
    std::string check;
    if(!restored.serialize(check,error) || check!=saved)return "LUA_CHECK:RESTORE_MISMATCH";
    return "LUA_CHECK:OK id="+id+" version="+game_store::installedVersion(game)+" move=1 restored=1 commands="+std::to_string(commands)+" heap="+std::to_string(heap);
  }
  return "LUA_CHECK:NOT_IN_CATALOG";
}
std::string LuaGameActivity::installYogaForTest(GfxRenderer& renderer,const std::string& id){
  WIFI_STORE.loadFromFile();
  const auto* credential=WIFI_STORE.findCredential(WIFI_STORE.getLastConnectedSsid());
  if(WiFi.status()!=WL_CONNECTED && !credential)return "LUA_INSTALL:NO_SAVED_WIFI";
  trimMemoryForNetworkSession(renderer,"APP_TEST");
  const auto cleanup=[&]{
    if(WiFi.getMode()!=WIFI_MODE_NULL)HalClock::wifiOff(true,SETTINGS.ntpServer);
    restoreDisplayAfterNetworkSession(renderer);
  };
  if(WiFi.status()!=WL_CONNECTED){
    WiFi.mode(WIFI_STA);WiFi.begin(credential->ssid.c_str(),credential->password.c_str());
    const auto started=millis();
    while(WiFi.status()!=WL_CONNECTED && millis()-started<15000)delay(50);
  }
  if(WiFi.status()!=WL_CONNECTED){cleanup();return "LUA_INSTALL:WIFI_FAILED";}
  std::vector<game_store::Game> games;std::string error;
  if(!game_store::refreshCatalog(games,error,{})){cleanup();return "LUA_INSTALL:CATALOG_FAILED "+error;}
  bool found=false,ok=false;
  for(const auto& game:games)if(game.id==id){
    found=true;ok=game_store::install(game,error,{});break;
  }
  cleanup();
  if(!found)return "LUA_INSTALL:NOT_IN_CATALOG";
  if(!ok)return "LUA_INSTALL:FAILED "+error;
  return "LUA_INSTALL:OK "+(id=="zork1-ru"? std::string("id=zork1-ru") : checkInstalledYoga(id,&renderer));
}

#endif
