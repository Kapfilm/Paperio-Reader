#pragma once
#if FREEINK_DEVICE_X4CLASSIC || PAPERIO_ZORK_EXTERNAL_DATA
#include "ZorkPackageData.h"
#include <string>
namespace textadv_ui::zorkrewards {
inline int rank(int score) {
  int result=0;
  const auto& ranks=zorkpackage::data().rewards.ranks;
  for(size_t i=0;i<ranks.size();++i)if(score>=ranks[i].minimum)result=int(i);
  return result;
}
inline const char* title(int score) {
  const auto& ranks=zorkpackage::data().rewards.ranks;
  return ranks.empty()?"":ranks[rank(score)].title;
}
inline std::string earned(int before,int after) {
  if(after<=before || !zorkpackage::loaded())return {};
  auto text="\nНаграда: +"+std::to_string(after-before)+" очк. Всего: "+std::to_string(after)+"/"+
    std::to_string(zorkpackage::data().rewards.maxScore)+".\n";
  if(rank(after)>rank(before))text+=std::string("Новое звание: ")+title(after)+".\n";
  return text;
}
}
#else
#include <string>
namespace textadv_ui::zorkrewards {
inline int rank(int score) {
  if(score==350)return 7;
  if(score>330)return 6;
  if(score>300)return 5;
  if(score>200)return 4;
  if(score>100)return 3;
  if(score>50)return 2;
  return score>25?1:0;
}
inline const char* title(int score) {
  static constexpr const char* names[]={"Новичок","Любитель приключений","Начинающий искатель приключений",
    "Младший искатель приключений","Искатель приключений","Мастер","Волшебник","Мастер приключений"};
  return names[rank(score)];
}
inline std::string earned(int before,int after) {
  if(after<=before)return {};
  auto text="\nНаграда: +"+std::to_string(after-before)+" очк. Всего: "+std::to_string(after)+"/350.\n";
  if(rank(after)>rank(before))text+=std::string("Новое звание: ")+title(after)+".\n";
  return text;
}
}

#endif
