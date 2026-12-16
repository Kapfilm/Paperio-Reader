#pragma once
#include "TextAdventureLabels.h"
#if FREEINK_DEVICE_X4CLASSIC || PAPERIO_ZORK_EXTERNAL_DATA
#include "ZorkPackageData.h"
namespace textadv_ui {
inline void correctZorkCommandLabels(textadv_ui::CommandLabels& labels){
 for(const auto& item:zorkpackage::data().labels)labels[item.first]=item.second;
 labels.erase("use");
}
}
#else
#include "../../../../game-store/apps/zork1-ru/source/ZorkCommandVocabulary.h"
#endif
