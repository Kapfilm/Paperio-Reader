#pragma once
#if FREEINK_DEVICE_X4CLASSIC || PAPERIO_ZORK_EXTERNAL_DATA
#include "ZorkPackageData.h"
namespace textadv_ui::zork1atlas {
enum Area : uint8_t {Surface=0,Underground=1,Maze=2,CoalMine=3,River=4};
using Place=zorkpackage::Place;using Bounds=zorkpackage::Bounds;
inline const auto& StoryRelease=zorkpackage::data().release;
inline const auto& StoryChecksum=zorkpackage::data().checksum;
inline const auto& StorySerial=zorkpackage::data().serial;
inline const auto& StorySha256=zorkpackage::data().sha256;
inline const auto& Places=zorkpackage::data().places;
inline const auto& PlaceCount=zorkpackage::data().placeCount;
inline const auto& HouseBounds=zorkpackage::data().houseBounds;
inline const auto& HouseLabelX=zorkpackage::data().houseLabelX;
inline const auto& HouseLabelY=zorkpackage::data().houseLabelY;
inline const Place* find(uint16_t id){for(const auto& p:Places)if(p.id==id)return &p;return nullptr;}
inline size_t areaCount(){return zorkpackage::data().areaCount;}
inline bool schematic(){return zorkpackage::data().schematic;}
inline int nodeWidth(){return zorkpackage::data().nodeWidth;}
inline int nodeHeight(){return zorkpackage::data().nodeHeight;}
inline const char* areaName(uint8_t area){return area<areaCount()?zorkpackage::data().areaNames[area]:"";}
inline Bounds bounds(uint8_t area){return area<areaCount()?zorkpackage::data().areaBounds[area]:Bounds{};}
}
#else
#include "../../../../game-store/apps/zork1-ru/source/Zork1Atlas.h"
namespace textadv_ui::zork1atlas {
inline constexpr uint8_t River=4;
inline bool schematic(){return false;}
inline size_t areaCount(){return 4;}
inline int nodeWidth(){return 140;}
inline int nodeHeight(){return 74;}
}
#endif
