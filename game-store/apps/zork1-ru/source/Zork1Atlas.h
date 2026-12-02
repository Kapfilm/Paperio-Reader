#pragma once
#include <cstddef>
#include <cstdint>

namespace textadv_ui { namespace zork1atlas {
// Room centres follow PaulloDEC's Zork I vector redraw (June 2026), itself
// based on Infocom's Dept. of Touristry maps. Coordinates are rounded PDF
// points, with north upward; they are schematic rather than metric distances.
// Author/source: https://www.reddit.com/r/zork/comments/1liy1kg/
// Author permits sharing/remixing in that post; credit requested and retained.
// https://drive.google.com/drive/folders/1jt6yPJZWjJOGpp9ANJSxh4Rcby2wf8vq
// This file contains our own Russian labels and room bindings, no copied art.
// Binding targets ONLY the shipped Zork I release 119 (880429), checksum 48964.
// IDs were matched to all 110 room objects and 308 direct destination properties.
// Unknown/unvisited rooms must never be rendered merely because they exist here.
inline constexpr uint16_t StoryRelease = 119;
inline constexpr uint16_t StoryChecksum = 48964;
inline constexpr const char* StorySerial = "880429";
inline constexpr const char* StorySha256 = "37084966477dff679282de42974b2077156b1bd68fad92a65d4ea94d8eb64d79";
enum Area : uint8_t { Surface = 0, Underground = 1, Maze = 2, CoalMine = 3 };
struct Place { uint16_t id; int x, y; uint8_t area; const char* label; };
struct Bounds { int left, top, right, bottom; };
inline constexpr Bounds HouseBounds{309, 396, 533, 601};
inline constexpr int HouseLabelX = 350, HouseLabelY = 420;
inline constexpr Place Places[] = {
  {64, 253, 497, 0, "Западнее дома"},  // WEST-OF-HOUSE
  {244, 188, 601, 0, "Курган"},  // STONE-BARROW
  {137, 421, 337, 0, "Севернее дома"},  // NORTH-OF-HOUSE
  {209, 421, 657, 0, "Южнее дома"},  // SOUTH-OF-HOUSE
  {85, 589, 497, 0, "За домом (восток)"},  // EAST-OF-HOUSE
  {87, 157, 258, 0, "Лес 1"},  // FOREST-1
  {32, 677, 258, 0, "Лес 2"},  // FOREST-2
  {167, 805, 258, 0, "Лес 4 у гор"},  // MOUNTAINS
  {221, 678, 745, 0, "Лес 3"},  // FOREST-3
  {238, 421, 258, 0, "Лесная тропа"},  // PATH
  {5, 493, 186, 0, "На дереве"},  // UP-A-TREE
  {160, 421, 122, 0, "Поляна с решёткой"},  // GRATING-CLEARING
  {128, 677, 497, 0, "Восточная поляна"},  // CLEARING
  {27, 477, 505, 0, "Кухня"},  // KITCHEN
  {187, 477, 433, 0, "Чердак"},  // ATTIC
  {75, 405, 505, 0, "Гостиная"},  // LIVING-ROOM
  {33, 348, 1292, 1, "Подвал"},  // CELLAR
  {127, 348, 1180, 1, "Зал тролля"},  // TROLL-ROOM
  {247, 348, 1371, 1, "К востоку от пропасти"},  // EAST-OF-CHASM
  {122, 428, 1371, 1, "Галерея"},  // GALLERY
  {220, 428, 1292, 1, "Мастерская"},  // STUDIO
  {104, 464, 152, 2, "Лабиринт 1"},  // MAZE-1
  {19, 219, 264, 2, "Лабиринт 2"},  // MAZE-2
  {54, 286, 264, 2, "Лабиринт 3"},  // MAZE-3
  {193, 352, 228, 2, "Лабиринт 4"},  // MAZE-4
  {147, 407, 190, 2, "Тупик 1"},  // DEAD-END-1
  {218, 299, 357, 2, "Лабиринт 5"},  // MAZE-5
  {141, 375, 357, 2, "Тупик 2"},  // DEAD-END-2
  {134, 268, 429, 2, "Лабиринт 6"},  // MAZE-6
  {158, 371, 429, 2, "Лабиринт 7"},  // MAZE-7
  {50, 503, 533, 2, "Лабиринт 8"},  // MAZE-8
  {143, 541, 607, 2, "Тупик 3"},  // DEAD-END-3
  {81, 268, 496, 2, "Лабиринт 9"},  // MAZE-9
  {34, 268, 570, 2, "Лабиринт 10"},  // MAZE-10
  {152, 134, 609, 2, "Лабиринт 11"},  // MAZE-11
  {216, 312, 1021, 1, "Зал с решёткой"},  // GRATING-ROOM
  {42, 68, 533, 2, "Лабиринт 12"},  // MAZE-12
  {153, 68, 467, 2, "Тупик 4"},  // DEAD-END-4
  {161, 211, 533, 2, "Лабиринт 13"},  // MAZE-13
  {51, 418, 505, 2, "Лабиринт 14"},  // MAZE-14
  {170, 409, 579, 2, "Лабиринт 15"},  // MAZE-15
  {78, 162, 1292, 1, "Зал циклопа"},  // CYCLOPS-ROOM
  {117, 231, 1292, 1, "Странный проход"},  // STRANGE-PASSAGE
  {82, 162, 1366, 1, "Сокровищница"},  // TREASURE-ROOM
  {123, 600, 949, 1, "Водохр.: юг"},  // RESERVOIR-SOUTH
  {95, 600, 869, 1, "Водохранилище"},  // RESERVOIR
  {191, 600, 793, 1, "Водохр.: север"},  // RESERVOIR-NORTH
  {67, 459, 949, 1, "У ручья"},  // STREAM-VIEW
  {86, 459, 869, 1, "Ручей"},  // IN-STREAM
  {110, 553, 555, 1, "Зеркальный зал (С)"},  // MIRROR-ROOM-1
  {52, 537, 1355, 1, "Зеркальный зал (Ю)"},  // MIRROR-ROOM-2
  {62, 600, 636, 1, "Северная пещера"},  // SMALL-CAVE
  {176, 584, 1436, 1, "Южная пещера"},  // TINY-CAVE
  {139, 553, 476, 1, "Холодный проход"},  // COLD-PASSAGE
  {228, 537, 1276, 1, "Узкий проход"},  // NARROW-PASSAGE
  {145, 489, 1436, 1, "Извилистый проход"},  // WINDING-PASSAGE
  {102, 505, 636, 1, "Петляющий проход"},  // TWISTING-PASSAGE
  {4, 600, 714, 1, "Зал Атлантиды"},  // ATLANTIS-ROOM
  {130, 436, 1180, 1, "Проход З–В"},  // EW-PASSAGE
  {15, 537, 1180, 1, "Круглый зал"},  // ROUND-ROOM
  {162, 662, 1013, 1, "Глубокий каньон"},  // DEEP-CANYON
  {25, 707, 1180, 1, "Сырая пещера"},  // DAMP-CAVE
  {205, 629, 1144, 1, "Гулкий зал"},  // LOUD-ROOM
  {175, 537, 1093, 1, "Проход С–Ю"},  // NS-PASSAGE
  {106, 537, 1013, 1, "Пропасть"},  // CHASM-ROOM
  {38, 584, 1507, 1, "Вход в Аид"},  // ENTRANCE-TO-HADES
  {13, 584, 1580, 1, "Царство мёртвых"},  // LAND-OF-LIVING-DEAD
  {69, 633, 1276, 1, "Пещера надписей"},  // ENGRAVINGS-CAVE
  {241, 787, 1437, 1, "Египетский зал"},  // EGYPT-ROOM
  {11, 707, 1276, 1, "Зал под куполом"},  // DOME-ROOM
  {18, 707, 1357, 1, "Факельный зал"},  // TORCH-ROOM
  {2, 707, 1437, 1, "Храм"},  // NORTH-TEMPLE
  {129, 707, 1516, 1, "Алтарь"},  // SOUTH-TEMPLE
  {178, 779, 904, 1, "Плотина"},  // DAM-ROOM
  {120, 828, 787, 1, "Вестибюль плотины"},  // DAM-LOBBY
  {224, 866, 745, 1, "Ремонтная комната"},  // MAINTENANCE-ROOM
  {111, 789, 1029, 1, "Подножие плотины"},  // DAM-BASE
  {37, 885, 1024, 1, "Река 1"},  // RIVER-1
  {174, 886, 1105, 1, "Река 2"},  // RIVER-2
  {45, 886, 1184, 1, "Река 3"},  // RIVER-3
  {184, 795, 1180, 1, "Белые скалы (С)"},  // WHITE-CLIFFS-NORTH
  {166, 795, 1262, 1, "Белые скалы (Ю)"},  // WHITE-CLIFFS-SOUTH
  {182, 884, 1264, 1, "Река 4"},  // RIVER-4
  {53, 884, 1345, 1, "Река 5"},  // RIVER-5
  {40, 987, 1345, 1, "Берег"},  // SHORE
  {30, 987, 1264, 1, "Песчаный пляж"},  // SANDY-BEACH
  {155, 1051, 1200, 1, "Песчаная пещера"},  // SANDY-CAVE
  {47, 1048, 1579, 1, "Водопад Арагейн"},  // ARAGAIN-FALLS
  {202, 967, 1579, 1, "На радуге"},  // ON-RAINBOW
  {125, 982, 665, 0, "Конец радуги"},  // END-OF-RAINBOW
  {74, 910, 745, 0, "Дно каньона"},  // CANYON-BOTTOM
  {21, 869, 665, 0, "Скалистый уступ"},  // CLIFF-MIDDLE
  {22, 830, 584, 0, "Вид на каньон"},  // CANYON-VIEW
  {188, 474, 398, 1, "Вход в шахту"},  // MINE-ENTRANCE
  {171, 395, 398, 1, "Скрипучий зал"},  // SQUEEKY-ROOM
  {235, 395, 318, 1, "Летучие мыши"},  // BAT-ROOM
  {245, 841, 348, 3, "Шахтный колодец"},  // SHAFT-ROOM
  {93, 841, 268, 3, "Зловонный зал"},  // SMELLY-ROOM
  {46, 841, 188, 3, "Газовый зал"},  // GAS-ROOM
  {16, 998, 380, 3, "Верх лестницы"},  // LADDER-TOP
  {72, 998, 427, 3, "Низ лестницы"},  // LADDER-BOTTOM
  {156, 998, 499, 3, "Тупик шахты"},  // DEAD-END-5
  {8, 920, 427, 3, "Зал с балками"},  // TIMBER-ROOM
  {249, 841, 427, 3, "Сквозняк"},  // LOWER-SHAFT
  {89, 841, 506, 3, "Машинная комната"},  // MACHINE-ROOM
  {173, 920, 252, 3, "Шахта 1"},  // MINE-1
  {90, 1005, 125, 3, "Шахта 2"},  // MINE-2
  {112, 1038, 220, 3, "Шахта 3"},  // MINE-3
  {3, 998, 301, 3, "Шахта 4"},  // MINE-4
  {31, 474, 476, 1, "Зал со скатом"},  // SLIDE-ROOM
};
inline constexpr size_t PlaceCount = sizeof(Places) / sizeof(Places[0]);
inline const Place* find(uint16_t id) {
  for (const auto& place : Places) if (place.id == id) return &place;
  return nullptr;
}
inline const char* areaName(uint8_t area) {
  switch (area) {
    case Surface: return "Дом и лес";
    case Underground: return "Подземелье";
    case Maze: return "Лабиринт";
    case CoalMine: return "Угольная шахта";
    default: return "Неизвестная область";
  }
}
inline Bounds bounds(uint8_t area) {
  // Extents include a margin around room centres and preserve source aspect.
  switch (area) {
    case Surface: return {100, 70, 1040, 790};
    case Underground: return {120, 275, 1100, 1625};
    case Maze: return {30, 105, 580, 655};
    case CoalMine: return {790, 80, 1100, 550};
    default: return {0, 0, 1000, 1000};
  }
}
} }  // namespace textadv_ui::zork1atlas
