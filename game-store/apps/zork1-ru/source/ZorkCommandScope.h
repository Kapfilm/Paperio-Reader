#pragma once
#include "Zork1CommandObjects.h"
#include "Zork1Atlas.h"
#include "engine/ZMachine.h"
#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace textadv_ui::zorkscope {
// Flag numbers and properties verified against every unambiguous source object
// in release119 (880429), independently of transcript wording and UI locale.
inline constexpr unsigned Invisible=7,Open=11,Transparent=12,On=19,Actor=30,Weapon=29;
inline constexpr uint16_t Player=44,Rooms=39,LocalGlobals=48,Globals=61;
struct Word { uint16_t id; std::string word,label; bool carried; };
struct Scope { bool lit=false; std::vector<Word> words; };
inline bool supported(const textadv::ZMachine& machine){return machine.matchesStory(zork1atlas::StoryRelease,zork1atlas::StorySerial,zork1atlas::StoryChecksum);}
inline Scope currentScope(const textadv::ZMachine& machine) {
  Scope result;if(!supported(machine) || !zork1atlas::find(machine.currentRoomId()))return result;
  std::array<bool,251> visible{},carried{},seen{};
  const auto addTree=[&](auto&& self,uint16_t parent,bool inventory,unsigned depth)->void{
    if(depth>16)return;
    for(uint16_t id=1;id<=250;++id){
      if(id==Player || seen[id] || machine.objectParent(id)!=parent || machine.objectFlag(id,Invisible))continue;
      seen[id]=true;visible[id]=true;carried[id]=inventory;
      if(machine.objectFlag(id,Open) || machine.objectFlag(id,Transparent))self(self,id,inventory,depth+1);
    }
  };
  addTree(addTree,Player,true,0);
  addTree(addTree,machine.currentRoomId(),false,0);
  const auto locals=machine.objectProperty(machine.currentRoomId(),5);
  for(auto id:locals)if(id && id<=250 && !machine.objectFlag(id,Invisible))visible[id]=true;
  result.lit=machine.objectFlag(machine.currentRoomId(),On);
  for(uint16_t id=1;id<=250;++id)if(visible[id] && machine.objectFlag(id,On))result.lit=true;
  // Room objects are concealed by darkness; possessions remain selectable so
  // the player can light a carried lamp instead of learning hidden scenery.
  for(uint16_t id=1;id<=250;++id){
    if(!visible[id] || (!result.lit && !carried[id]))continue;
    const auto* lexeme=noun(id);if(!lexeme)continue;
    auto label=machine.objectTitle(id);if(label.empty())continue;
    result.words.push_back({id,lexeme->word,std::move(label),carried[id]});
  }
  std::stable_sort(result.words.begin(),result.words.end(),[](const Word& a,const Word& b){return a.carried<b.carried;});
  if(result.lit){
    std::vector<uint16_t> routines;
    const auto pseudos=machine.objectProperty(machine.currentRoomId(),4);
    for(size_t i=0;i+3<pseudos.size();i+=4){
      const uint16_t routine=uint16_t(pseudos[i+2])<<8|pseudos[i+3];
      if(std::find(routines.begin(),routines.end(),routine)!=routines.end())continue;
      routines.push_back(routine);
      auto token=machine.dictionaryWord(uint16_t(pseudos[i])<<8|pseudos[i+1]);
      if(!token.empty() && std::none_of(result.words.begin(),result.words.end(),[&](const Word& w){return w.word==token;}))
        result.words.push_back({0,token,"",false});
    }
  }
  return result;
}
}
