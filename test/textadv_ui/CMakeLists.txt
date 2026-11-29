add_executable(TextAdventureCommandsTest TextAdventureCommandsTest.cpp)
target_compile_features(TextAdventureCommandsTest PRIVATE cxx_std_17)
target_compile_options(TextAdventureCommandsTest PRIVATE -Wall -Wextra -Werror)
add_test(NAME TextAdventureCommandsTest COMMAND TextAdventureCommandsTest)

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
  add_executable(TextAdventureLocaleTest TextAdventureLocaleTest.cpp)
  target_include_directories(TextAdventureLocaleTest PRIVATE ../../src ${TEXTADV_ARDUINOJSON_INCLUDE})
  target_compile_features(TextAdventureLocaleTest PRIVATE cxx_std_17)
  target_compile_options(TextAdventureLocaleTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_compile_definitions(TextAdventureLocaleTest PRIVATE
    TEXTADV_LOCALE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../../game-store/locales/zork1-ru/locale.json")
  add_test(NAME TextAdventureLocaleTest COMMAND TextAdventureLocaleTest)
endif()
