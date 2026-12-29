cmake_minimum_required(VERSION 3.20)
project(nightword_linux C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(NIGHTLIFE_USE_FAKE "Build against testsupport/nl_FAKE_core.c (forbidden in Release)" OFF)
set(NIGHTLIFE_BRIDGE_OUT "" CACHE PATH "Path to bridge/out containing real Blood staticlib")
set(NIGHTLIFE_CORE_LIB "" CACHE FILEPATH "Explicit path to real Blood core static library")

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4>=4.14)
pkg_check_modules(ADW REQUIRED IMPORTED_TARGET libadwaita-1>=1.5)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)
pkg_check_modules(PANGOCAIRO REQUIRED IMPORTED_TARGET pangocairo)
find_package(ZLIB REQUIRED)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
if(NOT NIGHTLIFE_BRIDGE_OUT)
  if(EXISTS "${REPO_ROOT}/bridge/out")
    set(NIGHTLIFE_BRIDGE_OUT "${REPO_ROOT}/bridge/out")
  elseif(EXISTS "/Users/ved/nightlife/bridge/out")
    set(NIGHTLIFE_BRIDGE_OUT "/Users/ved/nightlife/bridge/out")
  endif()
endif()

# Locate authoritative bridge/include/nightlife.h if present
set(BRIDGE_INCLUDE_DIR "")
if(EXISTS "${REPO_ROOT}/bridge/include/nightlife.h")
  set(BRIDGE_INCLUDE_DIR "${REPO_ROOT}/bridge/include")
elseif(EXISTS "/Users/ved/nightlife/bridge/include/nightlife.h")
  set(BRIDGE_INCLUDE_DIR "/Users/ved/nightlife/bridge/include")
endif()

# Locate real Blood static library if not explicitly provided
if(NOT NIGHTLIFE_CORE_LIB AND NIGHTLIFE_BRIDGE_OUT)
  if(APPLE)
    set(_candidates
      "${NIGHTLIFE_BRIDGE_OUT}/macos-arm64/libnightlife_core.a"
      "${NIGHTLIFE_BRIDGE_OUT}/libnightlife_core.a"
      "${NIGHTLIFE_BRIDGE_OUT}/libnightlife_macos_arm64.a"
      "${NIGHTLIFE_BRIDGE_OUT}/libnightlife.a"
    )
  else()
    set(_candidates
      "${NIGHTLIFE_BRIDGE_OUT}/linux-x64/libnightlife_core.a"
      "${NIGHTLIFE_BRIDGE_OUT}/libnightlife_core.a"
      "${NIGHTLIFE_BRIDGE_OUT}/libnightlife_linux_x64.a"
      "${NIGHTLIFE_BRIDGE_OUT}/libnightlife.a"
    )
  endif()
  foreach(_c IN LISTS _candidates)
    if(EXISTS "${_c}")
      set(NIGHTLIFE_CORE_LIB "${_c}")
      break()
    endif()
  endforeach()
endif()

# Enforce SHELL_BRIEF rule: fake core MUST be excluded from Release builds
if(CMAKE_BUILD_TYPE STREQUAL "Release" AND NIGHTLIFE_USE_FAKE)
  message(FATAL_ERROR "NIGHTLIFE_USE_FAKE=ON is forbidden in Release builds (test-only double).")
endif()

if(NIGHTLIFE_CORE_LIB AND NOT NIGHTLIFE_USE_FAKE)
  message(STATUS "Linking real Nightlife Blood core staticlib: ${NIGHTLIFE_CORE_LIB}")
  set(NL_USING_FAKE FALSE)
elseif(NIGHTLIFE_USE_FAKE)
  if(CMAKE_BUILD_TYPE STREQUAL "Release")
    message(FATAL_ERROR "Cannot use fake core in Release builds.")
  endif()
  message(STATUS "Building with TEST-ONLY fake core: testsupport/nl_FAKE_core.c")
  set(NL_USING_FAKE TRUE)
else()
  message(FATAL_ERROR
    "Real core staticlib not found in bridge/out (${NIGHTLIFE_BRIDGE_OUT}). "
    "Pass -DNIGHTLIFE_CORE_LIB=/path/to/libnightlife.a or -DNIGHTLIFE_USE_FAKE=ON for non-Release dev/testing.")
endif()

add_library(nightword_shell_lib STATIC
  src/nl_json.c
  src/nl_bridge.c
  src/nl_canvas.c
  src/nl_window.c
)

if(BRIDGE_INCLUDE_DIR)
  target_include_directories(nightword_shell_lib PUBLIC "${BRIDGE_INCLUDE_DIR}")
else()
  target_include_directories(nightword_shell_lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/testsupport")
endif()

target_include_directories(nightword_shell_lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(nightword_shell_lib PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(nightword_shell_lib PUBLIC
  PkgConfig::GTK4
  PkgConfig::ADW
  PkgConfig::FONTCONFIG
  PkgConfig::PANGOCAIRO
)

if(NL_USING_FAKE)
  add_library(nightlife_FAKE_core STATIC testsupport/nl_FAKE_core.c)
  target_include_directories(nightlife_FAKE_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/testsupport")
  target_compile_options(nightlife_FAKE_core PRIVATE -Wall -Wextra)
  target_link_libraries(nightlife_FAKE_core PUBLIC ZLIB::ZLIB)
  target_compile_definitions(nightword_shell_lib PUBLIC NIGHTLIFE_FAKE_CORE=1)
  set(NL_CORE_TARGET nightlife_FAKE_core)
else()
  set(NL_CORE_TARGET "${NIGHTLIFE_CORE_LIB}")
  if(UNIX AND NOT APPLE)
    list(APPEND NL_CORE_TARGET m pthread dl)
  endif()
endif()

add_executable(nightword src/main.c)
target_compile_options(nightword PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(nightword PRIVATE nightword_shell_lib ${NL_CORE_TARGET})

# Copy assets next to build output for direct execution from build dir
add_custom_command(TARGET nightword POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/assets"
    "$<TARGET_FILE_DIR:nightword>/assets"
)

enable_testing()
add_executable(test_nightword_canvas tests/test_canvas.c)
target_compile_options(test_nightword_canvas PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(test_nightword_canvas PRIVATE nightword_shell_lib ${NL_CORE_TARGET})
add_test(NAME nightword_canvas_headless COMMAND test_nightword_canvas)
