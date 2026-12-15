add_executable(TextAdventureCommandsTest TextAdventureCommandsTest.cpp)
target_compile_features(TextAdventureCommandsTest PRIVATE cxx_std_17)
target_compile_options(TextAdventureCommandsTest PRIVATE -Wall -Wextra -Werror)
add_test(NAME TextAdventureCommandsTest COMMAND TextAdventureCommandsTest)

add_executable(ReplyPaginationTest ReplyPaginationTest.cpp)
target_include_directories(ReplyPaginationTest PRIVATE ../../src)
target_compile_features(ReplyPaginationTest PRIVATE cxx_std_17)
target_compile_options(ReplyPaginationTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_libraries(ReplyPaginationTest PRIVATE gtest_main)
gtest_discover_tests(ReplyPaginationTest)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
  add_executable(TextAdventureSaveFilesTest TextAdventureSaveFilesTest.cpp
    ../../src/activities/games/textadv/engine/ZMachine.cpp)
  target_include_directories(TextAdventureSaveFilesTest BEFORE PRIVATE ../game_store/shims ../../src)
  target_compile_features(TextAdventureSaveFilesTest PRIVATE cxx_std_17)
  target_compile_definitions(TextAdventureSaveFilesTest PRIVATE PAPERIO_TEXTADV_HOST=1
    TEXTADV_SAVE_STORY_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
  target_link_libraries(TextAdventureSaveFilesTest PRIVATE crosspoint_test_common GTest::gtest_main)
  gtest_discover_tests(TextAdventureSaveFilesTest)
endif()

find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME ZorkStringExtractionTest COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/ZorkStringExtractionTest.py")

add_executable(CommandChipLayoutTest CommandChipLayoutTest.cpp ../../src/UiFonts.cpp
  ../../lib/EpdFont/EpdFont.cpp ../../lib/EpdFont/EpdFontFamily.cpp ../../lib/Utf8/Utf8.cpp)
target_include_directories(CommandChipLayoutTest BEFORE PRIVATE ../ui_text_size/shims ../../src
  ../../lib/EpdFont ../../lib/Utf8)
target_compile_features(CommandChipLayoutTest PRIVATE cxx_std_17)
target_compile_options(CommandChipLayoutTest PRIVATE -Wall -Wextra -Werror -UNDEBUG
  -Wno-missing-field-initializers)
add_test(NAME CommandChipLayoutTest COMMAND CommandChipLayoutTest)

find_path(TEXTADV_ARDUINOJSON_INCLUDE ArduinoJson.h PATHS
  "${CMAKE_CURRENT_SOURCE_DIR}/../../.pio/libdeps/x4c_game_store_test/ArduinoJson/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../.pio/libdeps/x4c_release/ArduinoJson/src"
  NO_DEFAULT_PATH)
if(TEXTADV_ARDUINOJSON_INCLUDE)
  add_executable(ZorkMapNavigationTest ZorkMapNavigationTest.cpp)
  target_include_directories(ZorkMapNavigationTest PRIVATE ../../src ${TEXTADV_ARDUINOJSON_INCLUDE})
  target_compile_features(ZorkMapNavigationTest PRIVATE cxx_std_17)
  target_compile_options(ZorkMapNavigationTest PRIVATE -Wall -Wextra -Werror)
  target_compile_definitions(ZorkMapNavigationTest PRIVATE PAPERIO_ZORK_EXTERNAL_DATA=1
    ZORK_MAP_NAV_DATA_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/apps/zork1-ru/data.json")
  target_link_libraries(ZorkMapNavigationTest PRIVATE gtest_main)
  gtest_discover_tests(ZorkMapNavigationTest)

  add_executable(FastTranslationTableReaderTest FastTranslationTableReaderTest.cpp
    ../../src/activities/games/textadv/engine/ZMachine.cpp)
  target_include_directories(FastTranslationTableReaderTest PRIVATE ../../src ${TEXTADV_ARDUINOJSON_INCLUDE})
  target_compile_features(FastTranslationTableReaderTest PRIVATE cxx_std_17)
  target_compile_options(FastTranslationTableReaderTest PRIVATE -Wall -Wextra -Werror)
  target_compile_definitions(FastTranslationTableReaderTest PRIVATE
    PAPERIO_TEXTADV_HOST=1
    ZORK_FAST_TRANSLATION_PACKAGE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1-ru-1.0.2.pgt")
  target_link_libraries(FastTranslationTableReaderTest PRIVATE crosspoint_test_common GTest::gtest_main)
  gtest_discover_tests(FastTranslationTableReaderTest)

  add_executable(BoundedBufferedReaderTest BoundedBufferedReaderTest.cpp)
  target_include_directories(BoundedBufferedReaderTest PRIVATE ../../src ${TEXTADV_ARDUINOJSON_INCLUDE})
  target_compile_features(BoundedBufferedReaderTest PRIVATE cxx_std_17)
  target_compile_options(BoundedBufferedReaderTest PRIVATE -Wall -Wextra -Werror)
  target_compile_definitions(BoundedBufferedReaderTest PRIVATE
    ZORK_BUFFERED_PACKAGE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1-ru-1.0.2.pgt")
  target_link_libraries(BoundedBufferedReaderTest PRIVATE crosspoint_test_common GTest::gtest_main)
  gtest_discover_tests(BoundedBufferedReaderTest)

  add_executable(TextAdventureLocaleTest TextAdventureLocaleTest.cpp)
  target_include_directories(TextAdventureLocaleTest PRIVATE ../../src ${TEXTADV_ARDUINOJSON_INCLUDE})
  target_compile_features(TextAdventureLocaleTest PRIVATE cxx_std_17)
  target_compile_options(TextAdventureLocaleTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_compile_definitions(TextAdventureLocaleTest PRIVATE
    TEXTADV_LOCALE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/locales/zork1-ru/locale.json")
  add_test(NAME TextAdventureLocaleTest COMMAND TextAdventureLocaleTest)
endif()

add_executable(ExplorationMapTest ExplorationMapTest.cpp)
target_compile_features(ExplorationMapTest PRIVATE cxx_std_17)
target_compile_options(ExplorationMapTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME ExplorationMapTest COMMAND ExplorationMapTest)

add_executable(Zork1AtlasTest Zork1AtlasTest.cpp)
target_compile_features(Zork1AtlasTest PRIVATE cxx_std_17)
target_compile_options(Zork1AtlasTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME Zork1AtlasTest COMMAND Zork1AtlasTest)

add_executable(AtlasViewportTest AtlasViewportTest.cpp)
target_compile_features(AtlasViewportTest PRIVATE cxx_std_17)
target_compile_options(AtlasViewportTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME AtlasViewportTest COMMAND AtlasViewportTest)

add_executable(ZorkMapVisualTest ZorkMapVisualTest.cpp ../../lib/EpdFont/EpdFont.cpp ../../lib/Utf8/Utf8.cpp)
target_include_directories(ZorkMapVisualTest PRIVATE ../../src ../../lib/EpdFont ../../lib/Utf8)
target_compile_features(ZorkMapVisualTest PRIVATE cxx_std_17)
target_compile_options(ZorkMapVisualTest PRIVATE -Wall -Wextra -Werror -UNDEBUG -Wno-missing-field-initializers)
add_test(NAME ZorkMapVisualTest COMMAND ZorkMapVisualTest)

if(TEXTADV_ARDUINOJSON_INCLUDE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
  add_executable(TextAdventureVocabularyTest TextAdventureVocabularyTest.cpp
    ../../src/activities/games/textadv/engine/ZMachine.cpp)
  target_include_directories(TextAdventureVocabularyTest PRIVATE ../../src ${TEXTADV_ARDUINOJSON_INCLUDE})
  target_compile_features(TextAdventureVocabularyTest PRIVATE cxx_std_17)
  target_compile_options(TextAdventureVocabularyTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_compile_definitions(TextAdventureVocabularyTest PRIVATE PAPERIO_TEXTADV_HOST=1
    TEXTADV_VOCAB_STORY_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3"
    TEXTADV_VOCAB_LOCALE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/locales/zork1-ru/locale.json")
  add_test(NAME TextAdventureVocabularyTest COMMAND TextAdventureVocabularyTest)
endif()

if(TEXTADV_ARDUINOJSON_INCLUDE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
  add_executable(ZorkCommandScopeTest ZorkCommandScopeTest.cpp ../../src/activities/games/textadv/engine/ZMachine.cpp)
  target_include_directories(ZorkCommandScopeTest PRIVATE ../../src ${TEXTADV_ARDUINOJSON_INCLUDE})
  target_compile_features(ZorkCommandScopeTest PRIVATE cxx_std_17)
  target_compile_options(ZorkCommandScopeTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_compile_definitions(ZorkCommandScopeTest PRIVATE PAPERIO_TEXTADV_HOST=1
    TEXTADV_VOCAB_STORY_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3"
    TEXTADV_VOCAB_LOCALE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/locales/zork1-ru/locale.json")
  add_test(NAME ZorkCommandScopeTest COMMAND ZorkCommandScopeTest)
endif()

if(TEXTADV_ARDUINOJSON_INCLUDE)
  add_executable(ZorkPackageDataTest ZorkPackageDataTest.cpp ../../src/activities/games/textadv/engine/ZMachine.cpp)
  target_include_directories(ZorkPackageDataTest PRIVATE ../../src ${TEXTADV_ARDUINOJSON_INCLUDE})
  target_compile_features(ZorkPackageDataTest PRIVATE cxx_std_17)
  target_compile_options(ZorkPackageDataTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_compile_definitions(ZorkPackageDataTest PRIVATE PAPERIO_ZORK_EXTERNAL_DATA=1 PAPERIO_TEXTADV_HOST=1
    ZORK_APP_DATA_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/apps/zork1-ru/data.json"
    ZORK_APP_STORY_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
  target_link_libraries(ZorkPackageDataTest PRIVATE gtest_main)
  gtest_discover_tests(ZorkPackageDataTest)
endif()

if(TEXTADV_ARDUINOJSON_INCLUDE)
 add_executable(ZorkVerbCoverageTest ZorkVerbCoverageTest.cpp ../../src/activities/games/textadv/engine/ZMachine.cpp)
 target_include_directories(ZorkVerbCoverageTest PRIVATE ../../src ${TEXTADV_ARDUINOJSON_INCLUDE})
 target_compile_features(ZorkVerbCoverageTest PRIVATE cxx_std_17)
 target_compile_options(ZorkVerbCoverageTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
 target_compile_definitions(ZorkVerbCoverageTest PRIVATE PAPERIO_ZORK_EXTERNAL_DATA=1 PAPERIO_TEXTADV_HOST=1
  ZORK_APP_DATA_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/apps/zork1-ru/data.json"
  ZORK_APP_LOCALE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/locales/zork1-ru/locale.json"
  ZORK_APP_STORY_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
 target_link_libraries(ZorkVerbCoverageTest PRIVATE gtest_main)
 gtest_discover_tests(ZorkVerbCoverageTest)
endif()

if(TEXTADV_ARDUINOJSON_INCLUDE)
 add_executable(ZorkSchematicVisualTest ZorkSchematicVisualTest.cpp ../../lib/EpdFont/EpdFont.cpp ../../lib/Utf8/Utf8.cpp)
 target_include_directories(ZorkSchematicVisualTest PRIVATE ../../src ../../lib/EpdFont ../../lib/Utf8 ${TEXTADV_ARDUINOJSON_INCLUDE})
 target_compile_features(ZorkSchematicVisualTest PRIVATE cxx_std_17)
 target_compile_options(ZorkSchematicVisualTest PRIVATE -Wall -Wextra -Werror -UNDEBUG -Wno-missing-field-initializers)
 target_compile_definitions(ZorkSchematicVisualTest PRIVATE PAPERIO_ZORK_EXTERNAL_DATA=1
  ZORK_SCHEMATIC_DATA_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/apps/zork1-ru/data.json")
 add_test(NAME ZorkSchematicVisualTest COMMAND ZorkSchematicVisualTest)
endif()

if(TEXTADV_ARDUINOJSON_INCLUDE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
  add_executable(TextAdventureChoiceOrderTest TextAdventureChoiceOrderTest.cpp
    ../../src/activities/games/textadv/engine/ZMachine.cpp)
  target_include_directories(TextAdventureChoiceOrderTest PRIVATE ../../src ${TEXTADV_ARDUINOJSON_INCLUDE})
  target_compile_features(TextAdventureChoiceOrderTest PRIVATE cxx_std_17)
  target_compile_options(TextAdventureChoiceOrderTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_compile_definitions(TextAdventureChoiceOrderTest PRIVATE PAPERIO_TEXTADV_HOST=1 PAPERIO_ZORK_EXTERNAL_DATA=1
    ZORK_ORDER_DATA_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/apps/zork1-ru/data.json"
    ZORK_ORDER_STORY_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/packages/zork1.z3")
  target_link_libraries(TextAdventureChoiceOrderTest PRIVATE gtest_main)
  gtest_discover_tests(TextAdventureChoiceOrderTest)
endif()

if(TEXTADV_ARDUINOJSON_INCLUDE)
 add_executable(Zork2PackageDataTest Zork2PackageDataTest.cpp ../../src/activities/games/textadv/engine/ZMachine.cpp)
 target_include_directories(Zork2PackageDataTest PRIVATE ../../src ${TEXTADV_ARDUINOJSON_INCLUDE})
 target_compile_features(Zork2PackageDataTest PRIVATE cxx_std_17)
 target_compile_options(Zork2PackageDataTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
 target_compile_definitions(Zork2PackageDataTest PRIVATE PAPERIO_TEXTADV_HOST=1 PAPERIO_ZORK_EXTERNAL_DATA=1 ZORK2_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/../..")
 target_link_libraries(Zork2PackageDataTest PRIVATE gtest_main)
 gtest_discover_tests(Zork2PackageDataTest)
endif()

add_executable(Zork2RoomShapeTest Zork2RoomShapeTest.cpp)
target_include_directories(Zork2RoomShapeTest PRIVATE ../../src)
target_compile_features(Zork2RoomShapeTest PRIVATE cxx_std_17)
target_compile_options(Zork2RoomShapeTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME Zork2RoomShapeTest COMMAND Zork2RoomShapeTest)

add_executable(Zork2MapRoutesTest Zork2MapRoutesTest.cpp)
target_include_directories(Zork2MapRoutesTest PRIVATE ../../src)
target_compile_features(Zork2MapRoutesTest PRIVATE cxx_std_17)
target_compile_options(Zork2MapRoutesTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME Zork2MapRoutesTest COMMAND Zork2MapRoutesTest)

add_executable(Zork2MapRenderTest Zork2MapRenderTest.cpp ../../lib/EpdFont/EpdFont.cpp ../../lib/Utf8/Utf8.cpp)
target_include_directories(Zork2MapRenderTest PRIVATE ../../src ../../lib/EpdFont ../../lib/Utf8)
target_compile_features(Zork2MapRenderTest PRIVATE cxx_std_17)
target_compile_options(Zork2MapRenderTest PRIVATE -Wall -Wextra -Werror -UNDEBUG -Wno-missing-field-initializers)
add_test(NAME Zork2MapRenderTest COMMAND Zork2MapRenderTest)

add_executable(Zork2TravelPolicyTest Zork2TravelPolicyTest.cpp)
target_compile_features(Zork2TravelPolicyTest PRIVATE cxx_std_17)
target_compile_options(Zork2TravelPolicyTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME Zork2TravelPolicyTest COMMAND Zork2TravelPolicyTest)
add_test(NAME Zork2ReferenceMapTest COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/Zork2ReferenceMapTest.py")
