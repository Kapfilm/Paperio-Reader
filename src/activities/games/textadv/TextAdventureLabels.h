#pragma once
#include <map>
#include <string>
#if defined(ESP_PLATFORM) && FREEINK_DEVICE_X4CLASSIC
#include "engine/ZMachine.h"
#endif

namespace textadv_ui {
#if defined(ESP_PLATFORM) && FREEINK_DEVICE_X4CLASSIC
using CommandLabels = std::map<std::string, std::string, std::less<std::string>,
    textadv::ExternalAllocator<std::pair<const std::string, std::string>>>;
#else
using CommandLabels = std::map<std::string, std::string>;
#endif
}
