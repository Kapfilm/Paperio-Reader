add_executable(GameStoreModelTest GameStoreModelTest.cpp)
target_include_directories(GameStoreModelTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src)
target_link_libraries(GameStoreModelTest PRIVATE gtest_main)
target_compile_options(GameStoreModelTest PRIVATE -Wall -Wextra -Werror)
include(GoogleTest)
gtest_discover_tests(GameStoreModelTest)

add_executable(GameStorePresentationTest GameStorePresentationTest.cpp)
target_include_directories(GameStorePresentationTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src)
target_link_libraries(GameStorePresentationTest PRIVATE gtest_main)
target_compile_options(GameStorePresentationTest PRIVATE -Wall -Wextra -Werror)
gtest_discover_tests(GameStorePresentationTest)

find_path(GAME_STORE_ARDUINOJSON_INCLUDE ArduinoJson.h PATHS
  "${CMAKE_CURRENT_SOURCE_DIR}/../../.pio/libdeps/x4c_game_store_test/ArduinoJson/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../.pio/libdeps/x4c_release/ArduinoJson/src"
  NO_DEFAULT_PATH)
if(GAME_STORE_ARDUINOJSON_INCLUDE)
  add_executable(GameStoreBackendTest GameStoreBackendTest.cpp
    ../../src/activities/games/store/GameStoreBackend.cpp)
  target_include_directories(GameStoreBackendTest BEFORE PRIVATE shims
    ../../src ${GAME_STORE_ARDUINOJSON_INCLUDE})
  target_compile_definitions(GameStoreBackendTest PRIVATE FREEINK_DEVICE_X4CLASSIC=1)
  target_compile_options(GameStoreBackendTest PRIVATE -Wall -Wextra -Werror -Wno-deprecated-declarations)
  target_link_libraries(GameStoreBackendTest PRIVATE gtest_main)
  if(NOT APPLE)
    find_package(OpenSSL REQUIRED)
    target_link_libraries(GameStoreBackendTest PRIVATE OpenSSL::Crypto)
  endif()
  gtest_discover_tests(GameStoreBackendTest)
endif()
