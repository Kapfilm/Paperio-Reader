cmake_minimum_required(VERSION 3.16)
project(crosspoint_reader_tests C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)

FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.17.0
)

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

add_library(crosspoint_test_common INTERFACE)
target_include_directories(crosspoint_test_common INTERFACE
  ${REPO_ROOT}
  ${REPO_ROOT}/lib
)
target_compile_options(crosspoint_test_common INTERFACE
  -Wall
  -Wextra
  -pedantic
)

# On MinGW/MSYS2, statically link the C++/GCC runtimes into each test exe.
# Otherwise the binary resolves libstdc++-6.dll / libgcc_s_seh-1.dll from PATH
# at runtime, and an unrelated copy (e.g. Git-for-Windows' mingw64, or the
# MINGW64/MSVCRT build when the exe was compiled with the UCRT64 toolchain)
# gets loaded. The std::string / iostream ABI mismatch then corrupts memory
# and segfaults deep inside libstdc++ on the file/string-heavy tests
# (hyphenation_eval, epub_benchmark). Static linkage removes the ambiguity.
if(MINGW)
  target_link_options(crosspoint_test_common INTERFACE
    -static-libstdc++
    -static-libgcc
    -static
  )
endif()

enable_testing()
include(GoogleTest)

add_subdirectory(${REPO_ROOT}/lib/SaxParser ${CMAKE_CURRENT_BINARY_DIR}/SaxParser)

add_subdirectory(buffered_io)
add_subdirectory(natural_sort)
add_subdirectory(differential_rounding)
add_subdirectory(hyphenation_eval)
add_subdirectory(url_utils)
add_subdirectory(sax_parser)
add_subdirectory(opds_parser)
add_subdirectory(opds_format_label)
add_subdirectory(md_parser)
add_subdirectory(epub_benchmark)
add_subdirectory(css_gaps)
add_subdirectory(epub_css)
add_subdirectory(epub_opf)
add_subdirectory(layout_quality)
add_subdirectory(memory_model)
add_subdirectory(float_layout)
add_subdirectory(word_size_layout)
add_subdirectory(zip_entry_reader)
add_subdirectory(uzlib_lzcopy)
add_subdirectory(gif_decoder)
add_subdirectory(jpeg_decoder)
add_subdirectory(serial_transfer)
add_subdirectory(opds_filename)
add_subdirectory(epub_pipeline)
add_subdirectory(memory_arena)
add_subdirectory(content_bin)
add_subdirectory(preview_block_locator)
add_subdirectory(native_fb2_zip)

add_subdirectory(clipping_store)

add_subdirectory(book_progress_pages)

add_subdirectory(boot_health)

add_subdirectory(firmware_image)

add_subdirectory(reader_font_size)

add_subdirectory(sd_font_size)

add_subdirectory(x4_battery)
add_subdirectory(x3_battery)
add_subdirectory(battery_calibration_log)
add_subdirectory(settings_display_layout)
add_subdirectory(quick_wake)

add_subdirectory(sd_font_cache)

add_subdirectory(sd_font_metadata)

add_subdirectory(tab_bar_layout)

add_subdirectory(reader_refresh_cycle)

add_subdirectory(ui_text_size)
add_subdirectory(tilt_gesture)
add_subdirectory(koreader_document_id)
add_subdirectory(koreader_progress_mapper)

add_subdirectory(kosync_progress_reply)

add_subdirectory(fb2_sync_position)
add_subdirectory(power_buttons)

add_subdirectory(dropbox)

add_subdirectory(hal_file_lifecycle)
add_subdirectory(panic_snapshot)

add_subdirectory(status_bar_layout)

add_subdirectory(peg_solitaire)
add_subdirectory(delve)
add_subdirectory(i18n_offsets)

add_subdirectory(lamplighter)

add_subdirectory(casefiles)

add_subdirectory(word_clock)

add_subdirectory(kakuro)

add_subdirectory(opds_flow)

add_subdirectory(game_store)
add_subdirectory(textadv_engine)
add_subdirectory(textadv_ui)

add_subdirectory(game_sleep)

add_subdirectory(lua_apps)
