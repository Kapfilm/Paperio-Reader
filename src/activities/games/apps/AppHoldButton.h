#pragma once
#include <cstdint>
namespace paperio_apps {
class AppHoldButton {
 public:
  enum class Action {None,Short,Long,IgnoreRelease};
  Action update(bool enabled,bool pressed,bool held,bool released,uint32_t now){
    if(suppress_){
      if(released || !held){suppress_=false;tracking_=false;return Action::IgnoreRelease;}
      return Action::None;
    }
    if(!enabled){tracking_=false;return Action::None;}
    if(pressed){started_=now;tracking_=true;}
    if(tracking_ && held && uint32_t(now-started_)>=650){tracking_=false;suppress_=true;return Action::Long;}
    if(released){const bool shortPress=tracking_;tracking_=false;return shortPress?Action::Short:Action::None;}
    return Action::None;
  }
  bool blocksNormal()const{return suppress_;}
 private:
  uint32_t started_=0;bool tracking_=false,suppress_=false;
};
}
