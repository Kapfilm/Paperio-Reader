#pragma once
#if FREEINK_DEVICE_X4CLASSIC
#include "GameStoreModel.h"
#include <functional>
namespace game_store {
using Progress = std::function<bool(size_t, size_t)>;
bool scanSD(std::vector<Game>& games, std::string& error);
bool installSD(const Game& game, std::string& error, const Progress& progress);
void appendLocalInstalled(std::vector<Game>& games);
bool loadCachedCatalog(std::vector<Game>& games);
bool refreshCatalog(std::vector<Game>& games, std::string& error, const Progress& progress);
bool installed(const Game& game);
bool updateAvailable(const Game& game);
std::string installedVersion(const Game& game);
bool verifyInstalled(const Game& game, std::string& error);
bool install(const Game& game, std::string& error, const Progress& progress);
bool uninstall(const Game& game, std::string& error, bool deleteSaves = false);
} // namespace game_store
#endif
