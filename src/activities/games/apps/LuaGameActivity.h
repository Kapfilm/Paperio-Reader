#pragma once
#if FREEINK_DEVICE_X4CLASSIC
#include "activities/Activity.h"
#include "LuaGameRuntime.h"
#include "AppHoldButton.h"
#include "util/ButtonNavigator.h"
class LuaGameActivity final : public Activity {
 public:
  LuaGameActivity(GfxRenderer& r,MappedInputManager& i,std::string path,std::string title,std::string language,bool resume=false,std::string legacyPayload={})
    :Activity("LuaGame",r,i),path_(std::move(path)),title_(std::move(title)),language_(std::move(language)),legacyPayload_(std::move(legacyPayload)),resume_(resume){}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  void prepareFramebufferForCapture() override;
  bool onLongBack() override;
  bool preventAutoSleep() override{return ready_ && runtime_.wantsTick();}
  bool shouldSkipPeriodicUpdate() const override{return true;}
  const std::string& sleepAppPath() const{return path_;}
  const std::string& sleepAppTitle() const{return title_;}
  const std::string& sleepAppLanguage() const{return language_;}
  static std::string checkInstalledYoga(const std::string& id="yoga",GfxRenderer* graphics=nullptr);
  static std::string installYogaForTest(GfxRenderer& renderer,const std::string& id="yoga");
 private:
  std::string path_,title_,language_,id_,folder_,error_,legacyPayload_;
  bool resume_=false,ready_=false,saveFailed_=false;
  paperio_apps::LuaGameRuntime runtime_;
  ButtonNavigator navigator_;
  paperio_apps::AppHoldButton confirmHold_,rightHold_;
  bool loadPackage();
  void drawFrame();
  void migrateLegacy();
  std::string loadValue(const std::string& key) const;
  bool saveValue(const std::string& key,const std::string& bytes);
  bool persist();
  void event(const char* key);
  bool refreshFrame();
};
#endif
