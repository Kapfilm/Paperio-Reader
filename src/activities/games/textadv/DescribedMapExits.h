#pragma once
#include <cstdint>
#include <string>

namespace textadv_ui {
// Only directions actually printed beside a passage are recorded. No story
// exit table or destination IDs are consulted (not even for the carousel).
inline uint16_t describedMapExits(const std::string& text) {
  uint16_t mask=0;
  size_t start=0;
  while(start<text.size()) {
    const size_t end=text.find_first_of(".!?\n",start);
    std::string sentence=text.substr(start,end==std::string::npos?end:end-start);
    start=end==std::string::npos?text.size():end+1;
    const auto first=sentence.find_first_not_of(" \t\r");
    if(first!=std::string::npos && sentence[first]=='>')continue;
    const auto has=[&](const char* value){return sentence.find(value)!=std::string::npos;};
    if(!(has("выход") || has("Выход") || has("проход") || has("Проход") || has("туннел") || has("коридор") || has("двер") || has("путь") || has("путей") || has("лестниц") || has("ступен") || has("ход,")))continue;
    if(has("нет ") || has("не вед") || has("не можете") || has("невозможно") || has("отсутств") || has("никак"))continue;
    if(has("вверх"))mask |= 1u<<8;
    if(has("вниз"))mask |= 1u<<9;
    const char* terms[][4]={
      {"северо-вост","Северо-вост","северо-вост","северо-вост"},
      {"северо-запад","Северо-запад","северо-запад","северо-запад"},
      {"юго-вост","Юго-вост","юго-вост","юго-вост"},
      {"юго-запад","Юго-запад","юго-запад","юго-запад"},
      {"север","Север","север","север"}, {"юг","Юг","южн","Южн"},
      {"запад","Запад","запад","запад"}, {"восток","Восток","восточ","Восточ"}};
    static const int directions[]={4,5,6,7,0,1,2,3};
    for(int i=0;i<8;++i)for(const auto* term:terms[i]){
      size_t at=0;
      while((at=sentence.find(term,at))!=std::string::npos){
        mask |= uint16_t(1u<<directions[i]);
        // Consume diagonal stems before checking their cardinal components.
        const auto length=std::char_traits<char>::length(term);
        sentence.replace(at,length,length,' ');at+=length;
      }
    }
  }
  return mask;
}
}
