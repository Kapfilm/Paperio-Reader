add_executable(TextAdventureEngineTest TextAdventureEngineTest.cpp ../../src/activities/games/textadv/engine/ZMachine.cpp)
target_include_directories(TextAdventureEngineTest PRIVATE ../../src)
target_compile_features(TextAdventureEngineTest PRIVATE cxx_std_17)
target_compile_options(TextAdventureEngineTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME TextAdventureEngineSyntheticTest COMMAND TextAdventureEngineTest)
# The optional real story is deliberately not embedded in firmware/test executable.
if(DEFINED ENV{TEXTADV_STORY_PATH})
  add_test(NAME TextAdventureEngineTest COMMAND TextAdventureEngineTest "$ENV{TEXTADV_STORY_PATH}")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
  add_test(NAME TextAdventureEngineTest COMMAND TextAdventureEngineTest
    "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
endif()

target_compile_definitions(TextAdventureEngineTest PRIVATE PAPERIO_TEXTADV_HOST=1)

find_path(TEXTADV_MAP_ARDUINOJSON_INCLUDE ArduinoJson.h PATHS
  "${CMAKE_CURRENT_SOURCE_DIR}/../../.pio/libdeps/x4c_game_store_test/ArduinoJson/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../.pio/libdeps/x4c_release/ArduinoJson/src"
  NO_DEFAULT_PATH)
if(TEXTADV_MAP_ARDUINOJSON_INCLUDE AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
  add_executable(ZorkMapTest ZorkMapTest.cpp ../../src/activities/games/textadv/engine/ZMachine.cpp)
  target_include_directories(ZorkMapTest PRIVATE ../../src ${TEXTADV_MAP_ARDUINOJSON_INCLUDE})
  target_compile_features(ZorkMapTest PRIVATE cxx_std_17)
  target_compile_options(ZorkMapTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_compile_definitions(ZorkMapTest PRIVATE PAPERIO_TEXTADV_HOST=1
    TEXTADV_MAP_STORY_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3"
    TEXTADV_MAP_LOCALE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/locales/zork1-ru/locale.json")
  add_test(NAME ZorkMapTest COMMAND ZorkMapTest)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
  add_executable(ZorkDescriptionModeTest ZorkDescriptionModeTest.cpp ../../src/activities/games/textadv/engine/ZMachine.cpp)
  target_include_directories(ZorkDescriptionModeTest PRIVATE ../../src)
  target_compile_features(ZorkDescriptionModeTest PRIVATE cxx_std_17)
  target_compile_options(ZorkDescriptionModeTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_compile_definitions(ZorkDescriptionModeTest PRIVATE PAPERIO_TEXTADV_HOST=1)
  add_test(NAME ZorkDescriptionModeTest COMMAND ZorkDescriptionModeTest
    "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork2.z3")
  add_test(NAME Zork2DescriptionModeTest COMMAND ZorkDescriptionModeTest
    "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork2.z3" zork2)
endif()

if(TEXTADV_MAP_ARDUINOJSON_INCLUDE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork2.z3")
  add_executable(Zork2PlaythroughTest Zork2PlaythroughTest.cpp ../../src/activities/games/textadv/engine/ZMachine.cpp)
  target_include_directories(Zork2PlaythroughTest PRIVATE ../../src ${TEXTADV_MAP_ARDUINOJSON_INCLUDE})
  target_compile_features(Zork2PlaythroughTest PRIVATE cxx_std_17)
  target_compile_options(Zork2PlaythroughTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_compile_definitions(Zork2PlaythroughTest PRIVATE PAPERIO_TEXTADV_HOST=1)
  add_test(NAME Zork2NativePlaythroughTest COMMAND Zork2PlaythroughTest
    "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork2.z3")
  add_test(NAME Zork2RussianPlaythroughTest COMMAND Zork2PlaythroughTest
    "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork2.z3"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/locales/zork2-ru/locale.json")
endif()
