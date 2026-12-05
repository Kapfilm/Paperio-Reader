#pragma once
#include <cstdint>
namespace textadv_ui::zorkscope {
// Lexemes from the shipped Zork I release119 source and object table. Room
// and inventory presence is read from the LIVE VM, never this initial data.
struct Noun { uint16_t id; const char* word; };
inline constexpr Noun Nouns[] = {
  {1, "forest"}, // FOREST
  {6, "water"}, // GLOBAL-WATER
  {7, "bare pair"}, // HANDS
  {9, "control panel"}, // CONTROL-PANEL
  {10, "exquisite figurine"}, // JADE
  {12, "flaming torch"}, // TORCH
  {14, "hot food"}, // LUNCH
  {17, "match"}, // MATCH: the matchbook also supplies individual matches.
  {20, "me"}, // ME
  {23, "poseidon trident"}, // TRIDENT
  {24, "antique parchment"}, // MAP
  {26, "burning candles"}, // CANDLES
  {28, "granite wall"}, // GRANITE-WALL
  {29, "grate"}, // GRATE
  {35, "altar"}, // ALTAR
  {36, "bloody axe"}, // AXE
  {41, "zork manual"}, // OWNERS-MANUAL
  {43, "dark chimney"}, // CHIMNEY
  {44, "adventurer"}, // ADVENTURER
  {49, "leak"}, // LEAK
  {55, "large rug"}, // RUG
  {56, "song bird"}, // SONGBIRD
  {57, "wooden railing"}, // RAILING
  {58, "large rope"}, // ROPE
  {59, "rainbow"}, // RAINBOW
  {60, "small coal"}, // COAL
  {63, "yellow button"}, // YELLOW-BUTTON
  {65, "white house"}, // WHITE-HOUSE
  {66, "it"}, // IT
  {68, "plastic boat"}, // PUNCTURED-BOAT
  {70, "vampire bat"}, // BAT
  {71, "ancient prayer"}, // PRAYER
  {73, "forest trail"}, // PATHOBJ
  {76, "small advertisement"}, // ADVERTISEMENT
  {77, "boards"}, // BOARD
  {79, "white pedestal"}, // PEDESTAL
  {80, "clockwork canary"}, // CANARY
  {83, "small bell"}, // BELL
  {84, "old wall"}, // ENGRAVINGS
  {88, "wooden ladder"}, // LADDER
  {91, "rusty lantern"}, // BURNED-OUT-LANTERN
  {92, "beauti painting"}, // PAINTING
  {94, "large bag"}, // LARGE-BAG
  {96, "skeleton key"}, // KEYS
  {97, "old bag"}, // BAG-OF-COINS
  {98, "rocky wall"}, // CLIMBABLE-CLIFF
  {99, "brown bag"}, // SANDWICH-BAG
  {100, "wooden door"}, // WOODEN-DOOR
  {101, "switch"}, // MACHINE-SWITCH
  {103, "white cliff"}, // WHITE-CLIFF
  {105, "birds egg"}, // EGG
  {107, "large tree"}, // TREE
  {108, "cage"}, // RAISED-BASKET
  {109, "small pump"}, // PUMP
  {113, "massive barrow"}, // BARROW
  {114, "screw screwdriver"}, // SCREWDRIVER
  {115, "broken egg"}, // BROKEN-EGG
  {116, "zorkmid"}, // ZORKMID
  {118, "impassable mountain"}, // MOUNTAIN-RANGE
  {119, "large emerald"}, // EMERALD
  {121, "front door"}, // FRONT-DOOR
  {124, "sailor"}, // SAILOR
  {126, "beauti scarab"}, // SCARAB
  {131, "sand"}, // SAND
  {132, "shovel"}, // SHOVEL
  {133, "brass bauble"}, // BAUBLE
  {135, "birds nest"}, // NEST
  {136, "viscous material"}, // PUTTY
  {138, "clear bottle"}, // BOTTLE
  {140, "crystal skull"}, // SKULL
  {142, "small gunk"}, // GUNK
  {144, "mangled bodies"}, // BODIES
  {146, "brass lamp"}, // LAMP
  {148, "blessings"}, // BLESSINGS
  {149, "broken canary"}, // BROKEN-CANARY
  {150, "nasty troll"}, // TROLL
  {151, "brown button"}, // BROWN-BUTTON
  {154, "gold pot"}, // POT-OF-GOLD
  {157, "leaves"}, // LEAVES
  {159, "lungs"}, // LUNGS
  {163, "broken lamp"}, // BROKEN-LAMP
  {164, "shady thief"}, // THIEF
  {165, "nasty knives"}, // KNIFE
  {168, "brass bell"}, // HOT-BELL
  {169, "kitchen table"}, // KITCHEN-TABLE
  {172, "lurking grue"}, // GRUE
  {177, "stone stairs"}, // STAIRS
  {179, "solid coffin"}, // COFFIN
  {180, "tan label"}, // BOAT-LABEL
  {181, "wooden timbers"}, // TIMBERS
  {183, "reflection"}, // MIRROR-2
  {185, "red buoy"}, // BUOY
  {186, "water"}, // WATER
  {189, "ground"}, // GROUND
  {190, "huge door"}, // BARROW-DOOR
  {192, "huge diamond"}, // DIAMOND
  {195, "tube"}, // TUBE
  {196, "large book"}, // BOOK
  {197, "trophy case"}, // TROPHY-CASE
  {198, "intnum"}, // INTNUM
  {199, "hungry cyclops"}, // CYCLOPS
  {200, "small bubble"}, // BUBBLE
  {201, "platinum bar"}, // BAR
  {203, "lowered cage"}, // LOWERED-BASKET
  {204, "sharp sceptre"}, // SCEPTRE
  {206, "bones"}, // BONES
  {207, "machine"}, // MACHINE
  {208, "inflat boat"}, // INFLATED-BOAT
  {210, "metal bolt"}, // BOLT
  {211, "invisible ghosts"}, // GHOSTS
  {212, "red button"}, // RED-BUTTON
  {213, "boarded window"}, // BOARDED-WINDOW
  {214, "sapphire bracelet"}, // BRACELET
  {215, "tour guide"}, // GUIDE
  {217, "garlic"}, // GARLIC
  {219, "plastic boat"}, // INFLATABLE-BOAT
  {222, "narrow crack"}, // CRACK
  {223, "dam"}, // DAM
  {225, "blue button"}, // BLUE-BUTTON
  {226, "frigid river"}, // RIVER
  {227, "elvish sword"}, // SWORD
  {229, "old trunk"}, // TRUNK
  {230, "small mailbox"}, // MAILBOX
  {231, "steep chute"}, // SLIDE
  {232, "rusty knives"}, // RUSTY-KNIFE
  {233, "overboard"}, // TEETH
  {234, "reflection"}, // MIRROR-1
  {236, "wrench"}, // WRENCH
  {237, "tool chest"}, // TOOL-CHEST
  {239, "surrounding wall"}, // WALL
  {240, "trap door"}, // TRAP-DOOR
  {242, "silver chalice"}, // CHALICE
  {243, "kitchen window"}, // KITCHEN-WINDOW
  {246, "vicious stiletto"}, // STILETTO
  {250, "table"}, // ATTIC-TABLE
};
inline const Noun* noun(uint16_t id){for(const auto& n:Nouns)if(n.id==id)return &n;return nullptr;}
}
