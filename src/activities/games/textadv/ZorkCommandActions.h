#pragma once
#include "TextAdventureLabels.h"
#if FREEINK_DEVICE_X4CLASSIC || PAPERIO_ZORK_EXTERNAL_DATA
#include "ZorkPackageData.h"
namespace textadv_ui::zorkcommands {
using Action=zorkpackage::Action;using Link=zorkpackage::Link;
inline const auto& Actions=zorkpackage::data().actions;
inline const auto& Links=zorkpackage::data().links;
inline void labels(textadv_ui::CommandLabels& out){
 for(const auto& item:zorkpackage::data().labels)out[item.first]=item.second;
 for(const auto& action:Actions)out[action.word]=action.label;
 for(const auto& link:Links)out[link.word]=link.label;
}
inline void appendObject(std::string& draft,const std::string& word){
  const auto comma=draft.find(',');
  if(comma!=std::string::npos){
    const auto actor=draft.substr(0,comma+1);
    auto body=draft.substr(comma+1);while(!body.empty() && body.front()==' ')body.erase(0,1);
    appendObject(body,word);draft=actor+" "+body;return;
  }
  // Cards carry parser phrases, never the translated display descriptions.
  // Object names can contain spaces: count arguments by grammar, not words.
  const Action* action=nullptr;
  for(const auto& a:Actions){
    const std::string verb=a.word;
    if((draft==verb || draft.rfind(verb+" ",0)==0) &&
       (!action || verb.size()>std::string(action->word).size()))action=&a;
  }
  const std::string verb=action?action->word:"";
  const char* link=nullptr;
  bool required=false;
  for(const auto& rule:zorkpackage::data().grammar)if(verb==rule.verb){link=rule.link;required=rule.required;break;}
  bool wordIsLink=false;
  for(const auto& l:Links)if(word==l.word)wordIsLink=true;
  bool hasLink=false;
  if(action && draft.size()>verb.size()){
    const auto arguments=" "+draft.substr(verb.size()+1)+" ";
    for(const auto& l:Links)if(arguments.find(std::string(" ")+l.word+" ")!=std::string::npos)hasLink=true;
  }
  if(wordIsLink){
    // Let the player replace the suggested IN with ON/UNDER/etc.
    for(const auto& l:Links){
      const std::string suffix=std::string(" ")+l.word;
      if(draft.size()>suffix.size() && draft.compare(draft.size()-suffix.size(),suffix.size(),suffix)==0){
        draft.resize(draft.size()-suffix.size());break;
      }
    }
  } else if(link && draft.size()>verb.size() && !hasLink)draft+=std::string(" ")+link;
  const bool first=action && draft==verb && !wordIsLink;
  if(!draft.empty())draft+=' ';
  draft+=word;
  if(first && required)draft+=std::string(" ")+link;
}

inline bool awaitingObject(const std::string& draft){
  for(const auto& l:Links){
    const std::string suffix=std::string(" ")+l.word;
    if(draft.size()>suffix.size() && draft.compare(draft.size()-suffix.size(),suffix.size(),suffix)==0)return true;
  }
  return false;
}

}
#else
#include "../../../../game-store/apps/zork1-ru/source/ZorkCommandActions.h"
#endif
