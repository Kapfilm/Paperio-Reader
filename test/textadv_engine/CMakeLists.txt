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
