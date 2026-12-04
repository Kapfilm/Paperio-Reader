#pragma once
#if FREEINK_DEVICE_X4CLASSIC || PAPERIO_ZORK_EXTERNAL_DATA
#include "ZorkPackageData.h"
namespace textadv_ui::zorkscope {
using Noun=zorkpackage::Noun;
inline const auto& Nouns=zorkpackage::data().nouns;
inline const Noun* noun(uint16_t id){for(const auto& n:Nouns)if(n.id==id)return &n;return nullptr;}
}
#else
#include "../../../../game-store/apps/zork1-ru/source/Zork1CommandObjects.h"
#endif
