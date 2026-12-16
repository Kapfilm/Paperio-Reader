#pragma once
#include "TextAdventureLabels.h"
#include "TextAdventureCommands.h"
#include <cctype>
#include <map>
#include <string>
#include <vector>

namespace textadv_ui {
// A short reply such as "Taken" is not a replacement for the room description.
// Keep recently observed words available for the next command. New observations
// come first, so the fixed-size one-page vocabulary can age out old contexts.
template<class Knows>
std::vector<std::string> observedWords(const std::string& text,
                                     const textadv_ui::CommandLabels& labels,
                                     const std::vector<std::string>& previous,
                                     Knows knows,size_t limit=70) {
  std::vector<std::string> result;
  const auto remember=[&](const std::string& raw){
    const auto token=lower(raw);
    if(token.size()<2 || token.size()>=48 || !knows(token))return;
    const auto found=labels.find(token);
    const auto label=lower(found==labels.end()?token:found->second);
    for(auto& existing:result){
      const auto entry=labels.find(existing);
      if(lower(entry==labels.end()?existing:entry->second)==label){
        // Keep a complete token rather than a Z3 six-character alias.
        if(token.size()>existing.size())existing=token;
        return;
      }
    }
    if(result.size()<limit)result.push_back(token);
  };
  std::string word;
  const auto add=[&](){remember(word);word.clear();};
  for(const unsigned char c:text){
    if(std::isalpha(c) || c>=128 || c=='\'')word+=char(c);
    else add();
  }
  add();
  const auto description=lower(text);
  for(const auto& entry:labels)if(containsPhrase(description,lower(entry.second)))remember(entry.first);
  for(const auto& token:previous)remember(token);
  return result;
}
// Recreate the same recent-first pool after restoring a save. Process replies
// chronologically so an old long room description cannot crowd out the latest
// items when the 70-card limit is reached.
template<class Knows>
std::vector<std::string> rebuildObservedWords(const std::string& transcript,
    const textadv_ui::CommandLabels& labels,Knows knows,size_t limit=70,size_t historyLimit=5000) {
  std::vector<std::string> result;
  size_t start=transcript.size()>historyLimit?transcript.size()-historyLimit:0;
  while(start<transcript.size() && (static_cast<unsigned char>(transcript[start])&0xc0)==0x80)++start;
  while(start<transcript.size()) {
    auto next=transcript.find("\n> ",start+1);
    if(next==std::string::npos)next=transcript.size();
    result=observedWords(transcript.substr(start,next-start),labels,result,knows,limit);
    start=next;
  }
  return result;
}

}
