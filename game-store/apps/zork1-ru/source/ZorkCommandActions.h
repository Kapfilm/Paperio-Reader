#pragma once
#include <string>
#include <map>
namespace textadv_ui::zorkcommands {
struct Action {const char* word;const char* label;int page;};
inline constexpr Action Actions[]={
  {"look","Осмотреться",0},
  {"inventory","Инвентарь",0},
  {"examine","Осмотреть",0},
  {"touch","Прикоснуться",0},
  {"take","Взять",0},
  {"drop","Оставить",0},
  {"put down","Положить на землю",0},
  {"move","Сдвинуть",0},
  {"open","Открыть",0},
  {"close","Закрыть",0},
  {"attack","Ударить",0},
  {"read","Читать",0},
  {"turn on","Включить",0},
  {"turn off","Выключить",0},
  {"put","Положить",0},
  {"give","Отдать",0},
  {"throw","Бросить",0},
  {"wait","Подождать",0},
  {"yes","Да",0},
  {"no","Нет",0},
  {"count","Посчитать",0},
  {"smell","Понюхать",0},
  {"find","Найти",0},
  {"search","Обыскать",1},
  {"look in","Заглянуть внутрь",1},
  {"look under","Посмотреть под",1},
  {"look behind","Посмотреть за",1},
  {"turn","Повернуть",1},
  {"push","Нажать",1},
  {"pull","Потянуть",1},
  {"knock on","Постучать в",1},
  {"brush","Почистить",1},
  {"unlock","Отпереть",1},
  {"lock","Запереть",1},
  {"tie","Привязать",1},
  {"untie","Отвязать",1},
  {"raise","Поднять",1},
  {"lower","Опустить",1},
  {"dig","Копать",1},
  {"light","Зажечь",1},
  {"extinguish","Потушить",1},
  {"ring","Позвонить",1},
  {"wave","Взмахнуть",1},
  {"wind","Завести",1},
  {"rub","Потереть",1},
  {"squeeze","Выдавить",1},
  {"fill","Наполнить",1},
  {"pour","Вылить",1},
  {"plug","Заделать",1},
  {"inflate","Надуть",2},
  {"deflate","Сдуть",2},
  {"board","Сесть в",2},
  {"disembark","Выйти из",2},
  {"launch","Спустить на воду",2},
  {"climb","Взобраться на",2},
  {"follow","Следовать за",2},
  {"jump","Прыгнуть",2},
  {"jump over","Перепрыгнуть",2},
  {"swim","Плыть",2},
  {"swim in","Плыть в",2},
  {"climb up","Подняться по",2},
  {"climb down","Спуститься по",2},
  {"enter","Войти через",2},
  {"cross","Перейти",2},
  {"eat","Съесть",2},
  {"drink","Выпить",2},
  {"pray","Помолиться",2},
  {"say","Произнести",2},
  {"odysseus","Одиссей",2},
  {"diagnose","Здоровье",2},
  {"score","Счёт",2},
  {"burn","Поджечь",2},
  {"cut","Разрезать",2},
  {"break","Разбить",2},
  {"shake","Потрясти",2},
  {"wake","Разбудить",2},
  {"listen to","Послушать",2},
  {"exorcise","Изгнать духов",2},
};
struct Link {const char* word;const char* label;};
inline constexpr Link Links[]={
  {"with","с помощью"},
  {"to","к"},
  {"in","в"},
  {"on","на"},
  {"under","под"},
  {"behind","за"},
  {"from","из"},
  {"at","в цель"},
  {"off","с"},
  {"over","через"},
  {"for","для"},
  {"about","о"},
};
inline void labels(std::map<std::string,std::string>& out){
  for(const auto& action:Actions)out[action.word]=action.label;
  for(const auto& link:Links)out[link.word]=link.label;
  out["paint"]="краска";
  out["echo"]="Эхо";out["odysseus"]="Одиссей";out["ulysses"]="Улисс";out["land"]="К берегу";
}
inline void appendObject(std::string& draft,const std::string& word){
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
  if(verb=="put"){link="in";required=true;}
  else if(verb=="give" || verb=="tie"){link="to";required=true;}
  else if(verb=="attack" || verb=="unlock" || verb=="lock" || verb=="turn" ||
          verb=="dig" || verb=="inflate" || verb=="plug" || verb=="cut" || verb=="burn" || verb=="break"){
    link="with";required=true;
  } else if(verb=="light" || verb=="fill" || verb=="turn on" || verb=="brush")link="with";
  else if(verb=="squeeze")link="on";
  else if(verb=="throw")link="at";
  else if(verb=="pour")link="in";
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
