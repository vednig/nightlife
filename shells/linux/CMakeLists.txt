cmake_minimum_required(VERSION 3.20)
project(nightword_linux C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

include(GNUInstallDirs)

option(NIGHTLIFE_USE_FAKE "Build against testsupport/nl_FAKE_core.c (forbidden in Release)" OFF)
option(NIGHTLIFE_ENABLE_TEST_HOOKS "Enable --test-* CLI hooks (automatically disabled in Release)" ON)
set(NIGHTLIFE_BRIDGE_OUT "" CACHE PATH "Path to bridge/out containing real Blood staticlib")
set(NIGHTLIFE_BRIDGE_INCLUDE "" CACHE PATH "Path to directory containing nightlife.h")
set(NIGHTLIFE_CORE_LIB "" CACHE FILEPATH "Explicit path to real Blood core static library")

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4>=4.14)
pkg_check_modules(ADW REQUIRED IMPORTED_TARGET libadwaita-1>=1.5)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)
pkg_check_modules(PANGOCAIRO REQUIRED IMPORTED_TARGET pangocairo)
find_package(ZLIB REQUIRED)

find_program(GLIB_COMPILE_RESOURCES NAMES glib-compile-resources REQUIRED)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
if(NOT NIGHTLIFE_BRIDGE_OUT AND EXISTS "${REPO_ROOT}/bridge/out")
  set(NIGHTLIFE_BRIDGE_OUT "${REPO_ROOT}/bridge/out")
endif()

# Locate authoritative bridge/include/nightlife.h (explicit include, ${NIGHTLIFE_BRIDGE_OUT}/../include, or in-repo)
set(BRIDGE_INCLUDE_DIR "")
if(NIGHTLIFE_BRIDGE_INCLUDE AND EXISTS "${NIGHTLIFE_BRIDGE_INCLUDE}/nightlife.h")
  set(BRIDGE_INCLUDE_DIR "${NIGHTLIFE_BRIDGE_INCLUDE}")
elseif(NIGHTLIFE_BRIDGE_OUT AND EXISTS "${NIGHTLIFE_BRIDGE_OUT}/../include/nightlife.h")
  get_filename_component(BRIDGE_INCLUDE_DIR "${NIGHTLIFE_BRIDGE_OUT}/../include" ABSOLUTE)
elseif(EXISTS "${REPO_ROOT}/bridge/include/nightlife.h")
  set(BRIDGE_INCLUDE_DIR "${REPO_ROOT}/bridge/include")
endif()

# Locate real Blood static library if not explicitly provided
if(NOT NIGHTLIFE_CORE_LIB AND NIGHTLIFE_BRIDGE_OUT)
  if(APPLE)
    set(_candidates
      "${NIGHTLIFE_BRIDGE_OUT}/macos-arm64/libnightlife_core.a"
      "${NIGHTLIFE_BRIDGE_OUT}/libnightlife_core.a"
    )
  else()
    set(_candidates
      "${NIGHTLIFE_BRIDGE_OUT}/linux-x64/libnightlife_core.a"
      "${NIGHTLIFE_BRIDGE_OUT}/libnightlife_core.a"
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
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  if(NIGHTLIFE_USE_FAKE)
    message(FATAL_ERROR "NIGHTLIFE_USE_FAKE=ON is forbidden in Release builds (test-only double).")
  endif()
  set(NIGHTLIFE_ENABLE_TEST_HOOKS OFF)
endif()

if(NIGHTLIFE_CORE_LIB AND NOT NIGHTLIFE_USE_FAKE)
  if(NOT BRIDGE_INCLUDE_DIR)
    message(FATAL_ERROR
      "Found staticlib ${NIGHTLIFE_CORE_LIB} but bridge/include/nightlife.h is missing. "
      "Pass -DNIGHTLIFE_BRIDGE_INCLUDE=/path/to/include.")
  endif()
  message(STATUS "Linking real Nightlife Blood core staticlib: ${NIGHTLIFE_CORE_LIB}")
  set(NL_USING_FAKE FALSE)
elseif(NIGHTLIFE_USE_FAKE)
  message(STATUS "Building with TEST-ONLY fake core: testsupport/nl_FAKE_core.c")
  set(NL_USING_FAKE TRUE)
else()
  message(FATAL_ERROR
    "Real core staticlib not found in bridge/out (${NIGHTLIFE_BRIDGE_OUT}). "
    "Pass -DNIGHTLIFE_BRIDGE_OUT=/path/to/bridge/out or -DNIGHTLIFE_CORE_LIB=/path/to/libnightlife_core.a, "
    "or -DNIGHTLIFE_USE_FAKE=ON for non-Release dev/testing.")
endif()

# Compile GResource bundle (CSS + icons)
set(GRESOURCE_XML "${CMAKE_CURRENT_SOURCE_DIR}/assets/nightword.gresource.xml")
set(GRESOURCE_C "${CMAKE_CURRENT_BINARY_DIR}/nightword_resources.c")
add_custom_command(
  OUTPUT "${GRESOURCE_C}"
  COMMAND "${GLIB_COMPILE_RESOURCES}"
    --sourcedir "${CMAKE_CURRENT_SOURCE_DIR}/assets"
    --c-name nightword
    --manual-register
    --target "${GRESOURCE_C}"
    --generate-source
    "${GRESOURCE_XML}"
  DEPENDS
    "${GRESOURCE_XML}"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/style.css"
  VERBATIM
)
set_source_files_properties("${GRESOURCE_C}" PROPERTIES COMPILE_OPTIONS "-Wno-overlength-strings")

add_library(nightword_shell_lib STATIC
  src/nl_json.c
  src/nl_bridge.c
  src/nl_file_io.c
  src/nl_canvas.c
  src/nl_window.c
  "${GRESOURCE_C}"
)

if(BRIDGE_INCLUDE_DIR)
  target_include_directories(nightword_shell_lib PUBLIC "${BRIDGE_INCLUDE_DIR}")
else()
  target_include_directories(nightword_shell_lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/testsupport")
endif()

target_include_directories(nightword_shell_lib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(nightword_shell_lib PUBLIC
  NIGHTWORD_INSTALL_FONT_DIR="${CMAKE_INSTALL_FULL_DATADIR}/nightword/fonts"
)
if(NIGHTLIFE_ENABLE_TEST_HOOKS)
  target_compile_definitions(nightword_shell_lib PUBLIC NIGHTLIFE_ENABLE_TEST_HOOKS=1)
endif()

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

# Copy bundled Carlito fonts next to the build output so direct runs from build dir resolve them
add_custom_command(TARGET nightword POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts"
    "$<TARGET_FILE_DIR:nightword>/assets/fonts"
)

install(TARGETS nightword RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/nightword/fonts"
)

enable_testing()
add_executable(test_nightword_canvas tests/test_canvas.c)
target_compile_options(test_nightword_canvas PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(test_nightword_canvas PRIVATE nightword_shell_lib ${NL_CORE_TARGET})
add_test(NAME nightword_canvas_headless COMMAND test_nightword_canvas)

add_executable(test_bridge_traps tests/test_bridge_traps.c)
target_compile_options(test_bridge_traps PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(test_bridge_traps PRIVATE nightword_shell_lib)
add_test(NAME nightword_bridge_stub_tests COMMAND test_bridge_traps)
