#pragma once
#include <map>
#include <string>

namespace textadv_ui {
// Context-specific Zork vocabulary. Apply after loading old SD packages too.
inline void correctZorkCommandLabels(std::map<std::string,std::string>& labels) {
  const std::pair<const char*,const char*> corrections[] = {
    {"drop", "оставить"},
    {"in", "в"},
    {"into", "в"},
    {"on", "на"},
    {"off", "с"},
    {"at", "у"},
    {"i", "инвентарь"},
    {"invent", "инвентарь"},
    {"inventory", "инвентарь"},
    {"bar", "слиток"},
    {"bubble", "колпачок"},
    {"canvas", "холст"},
    {"casket", "гроб"},
    {"chalic", "кубок"},
    {"chalice", "кубок"},
    {"cup", "кубок"},
    {"trunk", "сундук"},
    {"ramp", "скат"},
    {"matchb", "спичечная книжечка"},
    {"matchbook", "спичечная книжечка"},
    {"toolch", "ящики с инструментами"},
    {"toolchest", "ящики с инструментами"},
    {"toolchests", "ящики с инструментами"},
    {"chests", "ящики с инструментами"},
    {"paste", "паста"},
    {"oil", "смазать"},
    {"stuff", "положить"},
    {"block", "разрушить"},
    {"cast", "изгнать"},
    {"drive", "изгнать"},
    {"lean", "опереться"},
    {"slide", "подвинуть"},
    {"glue", "заклеить"},
    {"patch", "заделать"},
    {"plug", "заткнуть"},
    {"print", "надпись"},
    {"diagno", "проверить здоровье"},
    {"diagnose", "проверить здоровье"},
    {"winnag", "победить"},
    {"winnage", "победить"},
    {"turn on", "включить"},
    {"turn off", "выключить"},
    {"pump up", "накачать"},
  };
  for (const auto& value : corrections) labels[value.first] = value.second;
  labels.erase("use"); // Zork I has specific verbs, no generic USE instruction.
}
}
