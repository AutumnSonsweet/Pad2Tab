cmake_minimum_required(VERSION 3.20)
project(Pad2Tab VERSION 1.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
                        WINVER=0x0A00 _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A00000C)

if(MSVC)
  add_compile_options(/utf-8 /W4 /permissive- /EHsc)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_link_options(/MANIFEST:NO)
else()
  add_compile_options(-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
  # Self-contained executables: no libc++/libunwind/winpthread DLLs next to the exe; release builds
  # drop the symbol table.
  add_link_options(-static $<$<CONFIG:Release,MinSizeRel>:-s>)
endif()

# ---- core: pure logic, no Win32 calls (unit-tested) ----
add_library(p2t_core STATIC
  src/core/mapping.cpp
  src/core/frame_assembler.cpp
  src/core/engine.cpp
  src/core/hotkey_rules.cpp
  src/core/config.cpp
  src/core/rect_edit.cpp
  src/core/stats.cpp
  src/core/i18n.cpp
  src/core/window_fit.cpp
)
target_include_directories(p2t_core PUBLIC src)

# ---- platform: Win32 Raw Input / HID / output / hooks ----
add_library(p2t_platform STATIC
  src/platform/hid_touchpad.cpp
  src/platform/monitors.cpp
  src/platform/output.cpp
  src/platform/hooks.cpp
  src/platform/input_service.cpp
  src/platform/config_store.cpp
  src/platform/win_util.cpp
  src/platform/touchpad_settings.cpp
  src/platform/gesture_guard.cpp
  src/platform/shell_settings.cpp
  src/platform/crash_guard.cpp
)
target_link_libraries(p2t_platform PUBLIC p2t_core hid user32 gdi32 shcore advapi32 ole32 uuid)

# ---- app ----
add_executable(Pad2Tab WIN32
  src/app/main.cpp
  src/app/main_window.cpp
  src/app/widgets.cpp
  src/app/gfx.cpp
  src/app/logo.cpp
  src/app/app.rc
)
target_link_libraries(Pad2Tab PRIVATE p2t_platform d2d1 dwrite dwmapi imm32 ole32 windowscodecs shell32 comctl32)
# windres does not report the files a .rc includes: rebuild the resources when the icon changes.
set_source_files_properties(src/app/app.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/app/pad2tab.ico)
if(NOT MSVC)
  target_link_options(Pad2Tab PRIVATE -municode -mwindows)
endif()

# ---- probe: device dump / recording / injection self-tests ----
add_executable(pad2tab_probe tools/probe.cpp)
target_link_libraries(pad2tab_probe PRIVATE p2t_platform)
if(NOT MSVC)
  target_link_options(pad2tab_probe PRIVATE -municode)
endif()

# ---- make_icon: renders src/app/logo.cpp into src/app/pad2tab.ico ----
add_executable(make_icon tools/make_icon.cpp src/app/logo.cpp)
target_include_directories(make_icon PRIVATE src)
target_link_libraries(make_icon PRIVATE d2d1 windowscodecs ole32 uuid)
if(NOT MSVC)
  target_link_options(make_icon PRIVATE -municode)
endif()

# ---- tests ----
add_executable(pad2tab_tests
  tests/test_main.cpp
  tests/test_mapping.cpp
  tests/test_assembler.cpp
  tests/test_engine.cpp
  tests/test_misc.cpp
  tests/test_hid_replay.cpp
)
target_link_libraries(pad2tab_tests PRIVATE p2t_platform)
target_compile_definitions(pad2tab_tests PRIVATE P2T_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")

enable_testing()
add_test(NAME pad2tab_tests COMMAND pad2tab_tests)
