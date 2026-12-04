#pragma once
#include <cstddef>
#include <cstdint>

namespace textadv_ui::zorkschematic {
// Paperio's independently drawn Russian schematic, inspired by the user's
// supplied overview credited "By: Chad". No image pixels or vector art are used.
// Compass arrows and one-way/vertical links come from observed game exits;
// the bends between these room centres are schematic, not movement commands.
// Bound only to the same 110 room IDs as the release-119 legacy atlas.
enum Area : uint8_t { Surface = 0, Underground = 1, Maze = 2, CoalMine = 3, River = 4 };
struct Place { uint16_t id; int x, y; uint8_t area; const char* label; };
struct Bounds { int left, top, right, bottom; };
struct AreaSpec { const char* name; Bounds bounds; };
inline constexpr int NodeWidth = 140;
inline constexpr int NodeHeight = 74;
inline constexpr uint8_t AreaOrder[] = {Surface, Underground, Maze, River, CoalMine};
inline constexpr AreaSpec Areas[] = {
  {"Лес и дом", {200, 130, 2450, 1390}},
  {"Подземелье", {0, 190, 1600, 2570}},
  {"Лабиринт", {100, 190, 1300, 1130}},
  {"Шахта", {200, 190, 1200, 1130}},
  {"Плотина и река", {0, 190, 1600, 1610}},
};
inline constexpr Place Places[] = {
  {160, 600, 200, 0, "Поляна с решёткой"},  // GRATING-CLEARING
  {87, 300, 360, 0, "Лес 1"},  // FOREST-1
  {238, 600, 360, 0, "Лесная тропа"},  // PATH
  {5, 850, 360, 0, "На дереве"},  // UP-A-TREE
  {32, 1100, 360, 0, "Лес 2"},  // FOREST-2
  {167, 1350, 360, 0, "Лес 4 у гор"},  // MOUNTAINS
  {137, 600, 520, 0, "Севернее дома"},  // NORTH-OF-HOUSE
  {187, 850, 600, 0, "Чердак"},  // ATTIC
  {64, 300, 760, 0, "Западнее дома"},  // WEST-OF-HOUSE
  {75, 600, 760, 0, "Гостиная"},  // LIVING-ROOM
  {27, 850, 760, 0, "Кухня"},  // KITCHEN
  {85, 1100, 760, 0, "За домом (восток)"},  // EAST-OF-HOUSE
  {128, 1350, 760, 0, "Восточная поляна"},  // CLEARING
  {244, 300, 1000, 0, "Курган"},  // STONE-BARROW
  {209, 600, 1000, 0, "Южнее дома"},  // SOUTH-OF-HOUSE
  {22, 1600, 1000, 0, "Вид на каньон"},  // CANYON-VIEW
  {21, 1850, 1160, 0, "Скалистый уступ"},  // CLIFF-MIDDLE
  {125, 2350, 1160, 0, "Конец радуги"},  // END-OF-RAINBOW
  {221, 600, 1240, 0, "Лес 3"},  // FOREST-3
  {74, 2100, 1320, 0, "Дно каньона"},  // CANYON-BOTTOM
  {139, 700, 260, 1, "Холодный проход"},  // COLD-PASSAGE
  {110, 700, 420, 1, "Зеркальный зал (С)"},  // MIRROR-ROOM-1
  {102, 500, 580, 1, "Петляющий проход"},  // TWISTING-PASSAGE
  {62, 700, 580, 1, "Северная пещера"},  // SMALL-CAVE
  {4, 700, 740, 1, "Зал Атлантиды"},  // ATLANTIS-ROOM
  {216, 300, 1060, 1, "Зал с решёткой"},  // GRATING-ROOM
  {106, 900, 1060, 1, "Пропасть"},  // CHASM-ROOM
  {175, 900, 1220, 1, "Проход С–Ю"},  // NS-PASSAGE
  {127, 300, 1380, 1, "Зал тролля"},  // TROLL-ROOM
  {130, 500, 1380, 1, "Проход З–В"},  // EW-PASSAGE
  {15, 900, 1380, 1, "Круглый зал"},  // ROUND-ROOM
  {205, 1100, 1380, 1, "Гулкий зал"},  // LOUD-ROOM
  {25, 1500, 1380, 1, "Сырая пещера"},  // DAMP-CAVE
  {33, 300, 1540, 1, "Подвал"},  // CELLAR
  {220, 700, 1540, 1, "Мастерская"},  // STUDIO
  {228, 900, 1540, 1, "Узкий проход"},  // NARROW-PASSAGE
  {69, 1100, 1540, 1, "Пещера надписей"},  // ENGRAVINGS-CAVE
  {11, 1300, 1540, 1, "Зал под куполом"},  // DOME-ROOM
  {247, 500, 1700, 1, "К востоку от пропасти"},  // EAST-OF-CHASM
  {122, 700, 1700, 1, "Галерея"},  // GALLERY
  {18, 1300, 1700, 1, "Факельный зал"},  // TORCH-ROOM
  {78, 100, 1860, 1, "Зал циклопа"},  // CYCLOPS-ROOM
  {117, 300, 1860, 1, "Странный проход"},  // STRANGE-PASSAGE
  {52, 900, 1860, 1, "Зеркальный зал (Ю)"},  // MIRROR-ROOM-2
  {2, 1300, 1860, 1, "Храм"},  // NORTH-TEMPLE
  {241, 1500, 1860, 1, "Египетский зал"},  // EGYPT-ROOM
  {82, 100, 2020, 1, "Сокровищница"},  // TREASURE-ROOM
  {129, 1300, 2020, 1, "Алтарь"},  // SOUTH-TEMPLE
  {145, 900, 2180, 1, "Извилистый проход"},  // WINDING-PASSAGE
  {176, 1300, 2180, 1, "Южная пещера"},  // TINY-CAVE
  {38, 1300, 2340, 1, "Вход в Аид"},  // ENTRANCE-TO-HADES
  {13, 1300, 2500, 1, "Царство мёртвых"},  // LAND-OF-LIVING-DEAD
  {104, 800, 260, 2, "Лабиринт 1"},  // MAZE-1
  {19, 400, 420, 2, "Лабиринт 2"},  // MAZE-2
  {54, 600, 420, 2, "Лабиринт 3"},  // MAZE-3
  {193, 1000, 420, 2, "Лабиринт 4"},  // MAZE-4
  {147, 1200, 420, 2, "Тупик 1"},  // DEAD-END-1
  {153, 200, 580, 2, "Тупик 4"},  // DEAD-END-4
  {218, 400, 580, 2, "Лабиринт 5"},  // MAZE-5
  {141, 600, 580, 2, "Тупик 2"},  // DEAD-END-2
  {42, 200, 740, 2, "Лабиринт 12"},  // MAZE-12
  {134, 400, 740, 2, "Лабиринт 6"},  // MAZE-6
  {158, 800, 740, 2, "Лабиринт 7"},  // MAZE-7
  {161, 400, 900, 2, "Лабиринт 13"},  // MAZE-13
  {81, 600, 900, 2, "Лабиринт 9"},  // MAZE-9
  {51, 800, 900, 2, "Лабиринт 14"},  // MAZE-14
  {50, 1000, 900, 2, "Лабиринт 8"},  // MAZE-8
  {152, 200, 1060, 2, "Лабиринт 11"},  // MAZE-11
  {34, 600, 1060, 2, "Лабиринт 10"},  // MAZE-10
  {170, 800, 1060, 2, "Лабиринт 15"},  // MAZE-15
  {143, 1200, 1060, 2, "Тупик 3"},  // DEAD-END-3
  {93, 500, 260, 3, "Зловонный зал"},  // SMELLY-ROOM
  {46, 700, 260, 3, "Газовый зал"},  // GAS-ROOM
  {173, 900, 260, 3, "Шахта 1"},  // MINE-1
  {90, 1100, 260, 3, "Шахта 2"},  // MINE-2
  {112, 1100, 420, 3, "Шахта 3"},  // MINE-3
  {235, 300, 580, 3, "Летучие мыши"},  // BAT-ROOM
  {245, 500, 580, 3, "Шахтный колодец"},  // SHAFT-ROOM
  {3, 1100, 580, 3, "Шахта 4"},  // MINE-4
  {171, 300, 740, 3, "Скрипучий зал"},  // SQUEEKY-ROOM
  {188, 500, 740, 3, "Вход в шахту"},  // MINE-ENTRANCE
  {16, 1100, 740, 3, "Верх лестницы"},  // LADDER-TOP
  {31, 500, 900, 3, "Зал со скатом"},  // SLIDE-ROOM
  {249, 700, 900, 3, "Сквозняк"},  // LOWER-SHAFT
  {8, 900, 900, 3, "Зал с балками"},  // TIMBER-ROOM
  {72, 1100, 900, 3, "Низ лестницы"},  // LADDER-BOTTOM
  {89, 700, 1060, 3, "Машинная комната"},  // MACHINE-ROOM
  {156, 1100, 1060, 3, "Тупик шахты"},  // DEAD-END-5
  {191, 300, 260, 4, "Водохр.: север"},  // RESERVOIR-NORTH
  {224, 900, 260, 4, "Ремонтная комната"},  // MAINTENANCE-ROOM
  {86, 100, 420, 4, "Ручей"},  // IN-STREAM
  {95, 300, 420, 4, "Водохранилище"},  // RESERVOIR
  {120, 700, 420, 4, "Вестибюль плотины"},  // DAM-LOBBY
  {67, 100, 580, 4, "У ручья"},  // STREAM-VIEW
  {123, 300, 580, 4, "Водохр.: юг"},  // RESERVOIR-SOUTH
  {178, 700, 580, 4, "Плотина"},  // DAM-ROOM
  {162, 500, 740, 4, "Глубокий каньон"},  // DEEP-CANYON
  {111, 900, 740, 4, "Подножие плотины"},  // DAM-BASE
  {37, 1100, 740, 4, "Река 1"},  // RIVER-1
  {174, 1100, 900, 4, "Река 2"},  // RIVER-2
  {184, 900, 1060, 4, "Белые скалы (С)"},  // WHITE-CLIFFS-NORTH
  {45, 1100, 1060, 4, "Река 3"},  // RIVER-3
  {155, 1500, 1060, 4, "Песчаная пещера"},  // SANDY-CAVE
  {166, 900, 1220, 4, "Белые скалы (Ю)"},  // WHITE-CLIFFS-SOUTH
  {182, 1100, 1220, 4, "Река 4"},  // RIVER-4
  {30, 1300, 1220, 4, "Песчаный пляж"},  // SANDY-BEACH
  {53, 1100, 1380, 4, "Река 5"},  // RIVER-5
  {40, 1300, 1380, 4, "Берег"},  // SHORE
  {202, 1100, 1540, 4, "На радуге"},  // ON-RAINBOW
  {47, 1300, 1540, 4, "Водопад Арагейн"},  // ARAGAIN-FALLS
};
inline constexpr size_t PlaceCount = sizeof(Places) / sizeof(Places[0]);
}  // namespace textadv_ui::zorkschematic
