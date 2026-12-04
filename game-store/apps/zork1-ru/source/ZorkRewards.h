#pragma once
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
