#pragma once
#if FREEINK_DEVICE_X4CLASSIC || PAPERIO_ZORK_EXTERNAL_DATA
#include "ZorkPackageData.h"
namespace textadv_ui {
inline void correctZorkCommandLabels(std::map<std::string,std::string>& labels){
 for(const auto& item:zorkpackage::data().labels)labels[item.first]=item.second;
 labels.erase("use");
}
}
#else
#include "../../../../game-store/apps/zork1-ru/source/ZorkCommandVocabulary.h"
#endif
