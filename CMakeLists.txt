cmake_minimum_required(VERSION 3.22)
project(quic_test C CXX)

# Fix CMake warning for third-party libraries (e.g. libevent)
set(CMAKE_POLICY_DEFAULT_CMP0063 NEW)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/utils.cmake)

# Set project root directory
get_filename_component(PROJECT_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}" ABSOLUTE)
string(REGEX REPLACE "/+$" "" PROJECT_ROOT_DIR "${PROJECT_ROOT_DIR}")

option(BUILD_IOS_LIBS "Build static libraries for iOS" OFF)
option(BUILD_ANDROID_LIBS "Build static libraries for Android" OFF)

if(BUILD_IOS_LIBS AND BUILD_ANDROID_LIBS)
  message(FATAL_ERROR "BUILD_IOS_LIBS and BUILD_ANDROID_LIBS cannot be both ON")
endif()

if(BUILD_IOS_LIBS AND NOT APPLE)
  message(FATAL_ERROR "BUILD_IOS_LIBS cannot be ON on non-Darwin platform")
endif()

# Check Android NDK minimum version (require at least NDK r27d)
if(ANDROID)
  check_min_ndk_version(27.3)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(BUILD_ANDROID_LIBS OR CMAKE_SYSTEM_NAME MATCHES "Linux")
  set(CMAKE_C_EXTENSIONS ON)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(BUILD_ANDROID_LIBS OR CMAKE_SYSTEM_NAME MATCHES "Linux")
  set(CMAKE_CXX_EXTENSIONS ON)
endif()

set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_compile_options($<$<CONFIG:Debug>:-O0> $<$<CONFIG:Release>:-Os>)
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions> $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>)
add_compile_options(-g -Wall)

if(BUILD_IOS_LIBS OR BUILD_ANDROID_LIBS)
  # Remap absolute paths to relative paths for debug symbols
  # to protect privacy and support cross-machine debugging
  add_compile_options("-fdebug-compilation-dir=." "-fdebug-prefix-map=${PROJECT_ROOT_DIR}/=")
endif()

# Prefer -pthread flag for threads support (Standard for Unix-like systems)
if(UNIX)
  set(THREADS_PREFER_PTHREAD_FLAG ON)
endif()

if(ANDROID)
  # Android libc includes pthread, no explicit link needed.
  set(CMAKE_THREAD_LIBS_INIT "")
  set(CMAKE_HAVE_LIBC_PTHREAD 1)
  set(CMAKE_USE_PTHREADS_INIT 1)
  set(Threads_FOUND TRUE)
endif()

set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build static libs" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "Disable tests" FORCE)

if(CUSTOM_BORINGSSL_PREFIX)
  message(STATUS "Use custom boringssl prefix: ${CUSTOM_BORINGSSL_PREFIX}")
  set(BORINGSSL_PREFIX ${CUSTOM_BORINGSSL_PREFIX})
  add_compile_definitions(BORINGSSL_PREFIX=${BORINGSSL_PREFIX})
endif()

add_subdirectory(third_party)
if(NOT BUILD_IOS_LIBS AND NOT BUILD_ANDROID_LIBS)
  add_subdirectory(src)
endif()
