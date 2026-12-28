cmake_minimum_required(VERSION 3.24)
project(GGSTReplayTakeover VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
option(TAKEOVER_BUILD_NATIVE "Build the Windows x64 ASI plugin" ${WIN32})
include(CTest)

add_library(takeover_core STATIC src/session.cpp src/pattern.cpp)
target_include_directories(takeover_core PUBLIC include)
if(MSVC)
  target_compile_options(takeover_core PRIVATE /W4 /permissive-)
else()
  target_compile_options(takeover_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)
  foreach(suite session pattern profile)
    add_executable(${suite}_tests tests/${suite}_tests.cpp)
    target_link_libraries(${suite}_tests PRIVATE takeover_core)
    add_test(NAME ${suite} COMMAND ${suite}_tests)
  endforeach()
endif()

if(TAKEOVER_BUILD_NATIVE)
  if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The native plugin requires a Windows x64 toolchain")
  endif()
  include(FetchContent)
  # MinHook v1.3.4. Pin the source rather than a moving branch.
  FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG c3fcafdc10146beb5919319d0683e44e3c30d537)
  FetchContent_MakeAvailable(minhook)
  add_library(GGSTReplayTakeover SHARED native/plugin.cpp)
  target_compile_definitions(GGSTReplayTakeover PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(GGSTReplayTakeover PRIVATE takeover_core minhook user32)
  set_target_properties(GGSTReplayTakeover PROPERTIES PREFIX "" SUFFIX ".asi")
  if(MSVC)
    target_compile_options(GGSTReplayTakeover PRIVATE /W4 /permissive-)
  endif()
  # Include every MinHook/HDE license notice with binary distributions.
  configure_file(${minhook_SOURCE_DIR}/LICENSE.txt
    ${CMAKE_BINARY_DIR}/MINHOOK-LICENSE.txt COPYONLY)
endif()
