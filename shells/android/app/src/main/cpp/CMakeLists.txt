cmake_minimum_required(VERSION 3.22)
project(nightlife_jni C)

set(CMAKE_C_STANDARD 11)
set(SHELL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../../..)
set(REPO_DIR ${SHELL_DIR}/../..)
set(CORE_SO ${SHELL_DIR}/app/src/main/jniLibs/${ANDROID_ABI}/libnightlife_core.so)

option(NL_ALLOW_FAKE "Allow the test-double core when the real library is absent (debug only)" OFF)

# -PnlHeaderDir=<dir> builds against a normative header that is not yet merged into this checkout.
set(NL_HEADER_DIR "" CACHE PATH "Directory holding the normative nightlife.h")

if(NL_ALLOW_FAKE AND NOT EXISTS ${CORE_SO})
  # The test double has its own header, which also declares what it models ahead of the core.
  set(NL_INCLUDE ${SHELL_DIR}/testsupport/contract)
elseif(NL_HEADER_DIR AND EXISTS ${NL_HEADER_DIR}/nightlife.h)
  set(NL_INCLUDE ${NL_HEADER_DIR})
elseif(EXISTS ${REPO_DIR}/bridge/include/nightlife.h)
  set(NL_INCLUDE ${REPO_DIR}/bridge/include)
else()
  message(FATAL_ERROR "bridge/include/nightlife.h is missing; a build with the real core requires the normative header.")
endif()

add_library(nightlife_jni SHARED nightlife_jni.c)
target_include_directories(nightlife_jni PRIVATE ${NL_INCLUDE})
target_compile_options(nightlife_jni PRIVATE -Wall -Wextra -Werror -Wno-unused-parameter)

if(EXISTS ${CORE_SO})
  message(STATUS "NightWord: linking the REAL core ${CORE_SO}")
  add_library(nightlife_core SHARED IMPORTED)
  set_target_properties(nightlife_core PROPERTIES IMPORTED_LOCATION ${CORE_SO} IMPORTED_NO_SONAME TRUE)
  target_link_libraries(nightlife_jni nightlife_core)
elseif(NL_ALLOW_FAKE)
  message(WARNING "NightWord: real core absent, linking the FAKE test double. Debug builds only.")
  add_library(nightlife_FAKE_core SHARED ${SHELL_DIR}/testsupport/nightlife_FAKE_core.c)
  target_include_directories(nightlife_FAKE_core PRIVATE ${NL_INCLUDE} ${SHELL_DIR}/testsupport)
  target_compile_options(nightlife_FAKE_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
  target_link_libraries(nightlife_FAKE_core z)
  target_link_options(nightlife_FAKE_core PRIVATE -Wl,-z,max-page-size=16384)
  target_link_libraries(nightlife_jni nightlife_FAKE_core)
else()
  message(FATAL_ERROR "libnightlife_core.so is missing in jniLibs/${ANDROID_ABI}; release builds never use the fake.")
endif()

target_link_options(nightlife_jni PRIVATE -Wl,-z,max-page-size=16384)
