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

if(BUILD_ANDROID_LIBS)
  # Android libc includes pthread, no explicit link needed.
  set(CMAKE_THREAD_LIBS_INIT "")
  set(CMAKE_HAVE_LIBC_PTHREAD 1)
  set(CMAKE_USE_PTHREADS_INIT 1)
  set(Threads_FOUND TRUE)
endif()

# To optimize binary size of BoringSSL
# add_compile_definitions(OPENSSL_SMALL=1)

# Options: general
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build static libs" FORCE)
set(NO_TESTS ON CACHE BOOL "Disable libjuice tests" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "Disable tests" FORCE)

# Options: lsquic
set(LSQUIC_SHARED_LIB OFF CACHE BOOL "Build lsquic static library" FORCE)
set(LSQUIC_TESTS OFF CACHE BOOL "Disable lsquic unit tests" FORCE)

if(NOT BUILD_IOS_LIBS AND NOT BUILD_ANDROID_LIBS)
  # Build example binaries of lsquic only for non-iOS/Android platforms
  set(LSQUIC_BIN ON CACHE BOOL "Build example binaries of lsquic" FORCE)
else()
  set(LSQUIC_BIN OFF CACHE BOOL "Do not build example binaries of lsquic" FORCE)
endif()

# Options: libuv
set(LIBUV_BUILD_SHARED OFF CACHE BOOL "Build libuv static library" FORCE)

# Options: libevent
set(EVENT__FORCE_KQUEUE_CHECK ON CACHE BOOL "Force kqueue check" FORCE)
set(EVENT__DISABLE_SAMPLES ON CACHE BOOL "Disable libevent samples" FORCE)
set(EVENT__DISABLE_TESTS ON CACHE BOOL "Disable libevent tests" FORCE)
set(EVENT__DISABLE_BENCHMARK ON CACHE BOOL "Disable libevent benchmarks" FORCE)
set(EVENT__DISABLE_REGRESS ON CACHE BOOL "Disable libevent regress tests" FORCE)
set(EVENT__LIBRARY_TYPE STATIC CACHE STRING "Build libevent static library" FORCE)
set(EVENT__DISABLE_OPENSSL ON CACHE BOOL "Disable libevent OpenSSL support" FORCE)
set(EVENT__DISABLE_MBEDTLS ON CACHE BOOL "Disable libevent mbedTLS support" FORCE)
set(EVENT__HAVE_PIPE2 OFF CACHE BOOL "Disable pipe2()" FORCE)

# Options: pjproject
set(PJ_SKIP_EXPERIMENTAL_NOTICE ON CACHE BOOL "Disable pjproject experimental notice" FORCE)

# Options: pjproject/pjlib
set(PJLIB_WITH_LIBUUID OFF CACHE BOOL "Disable libuuid" FORCE)
set(PJLIB_WITH_SSL "" CACHE STRING "Disable pjlib SSL" FORCE)

# Options: pjproject/pjnath
set(PJNATH_WITH_UPNP OFF CACHE BOOL "Disable UPnP support" FORCE)

# Options: pjproject/pjmedia/general
set(PJMEDIA_WITH_RESAMPLE none CACHE STRING "Disable resampling" FORCE)
set(PJMEDIA_WITH_SPEEX_AEC OFF CACHE BOOL "Disable Speex AEC" FORCE)
set(PJMEDIA_WITH_SRTP OFF CACHE BOOL "Disable SRTP" FORCE)
set(PJMEDIA_WITH_WEBRTC_AEC OFF CACHE BOOL "Disable WebRTC AEC" FORCE)
set(PJMEDIA_WITH_WEBRTC_AEC3 OFF CACHE BOOL "Disable WebRTC AEC3" FORCE)

# Options: pjproject/pjmedia/video
set(PJMEDIA_WITH_FFMPEG OFF CACHE BOOL "Disable FFmpeg" FORCE)
set(PJMEDIA_WITH_FFMPEG_AVCODEC OFF CACHE BOOL "Disable FFmpeg avcodec" FORCE)
set(PJMEDIA_WITH_FFMPEG_AVDEVICE OFF CACHE BOOL "Disable FFmpeg avdevice" FORCE)
set(PJMEDIA_WITH_FFMPEG_AVFORMAT OFF CACHE BOOL "Disable FFmpeg avformat" FORCE)
set(PJMEDIA_WITH_FFMPEG_AVUTIL OFF CACHE BOOL "Disable FFmpeg avutil" FORCE)
set(PJMEDIA_WITH_FFMPEG_SWSCALE OFF CACHE BOOL "Disable FFmpeg swscale" FORCE)
set(PJMEDIA_WITH_LIBYUV OFF CACHE BOOL "Disable libyuv" FORCE)
set(PJMEDIA_WITH_OPEN_H264_CODEC OFF CACHE BOOL "Disable OpenH264 codec" FORCE)
set(PJMEDIA_WITH_VIDEO OFF CACHE BOOL "Disable video" FORCE)
set(PJMEDIA_WITH_VPX_CODEC OFF CACHE BOOL "Disable VPX codec" FORCE)

# Options: pjproject/pjmedia/codecs
set(PJMEDIA_WITH_ANDROID_MEDIACODEC_CODEC OFF CACHE BOOL "Disable Android MediaCodec codec" FORCE)
set(PJMEDIA_WITH_BCG729_CODEC OFF CACHE BOOL "Disable BCG729 codec" FORCE)
set(PJMEDIA_WITH_G711_CODEC OFF CACHE BOOL "Disable G.711 codec" FORCE)
set(PJMEDIA_WITH_G722_CODEC OFF CACHE BOOL "Disable G.722 codec" FORCE)
set(PJMEDIA_WITH_G7221_CODEC OFF CACHE BOOL "Disable G.722.1 codec" FORCE)
set(PJMEDIA_WITH_GSM_CODEC OFF CACHE BOOL "Disable GSM codec" FORCE)
set(PJMEDIA_WITH_ILBC_CODEC OFF CACHE BOOL "Disable iLBC codec" FORCE)
set(PJMEDIA_WITH_L16_CODEC OFF CACHE BOOL "Disable L16 codec" FORCE)
set(PJMEDIA_WITH_LYRA_CODEC OFF CACHE BOOL "Disable Lyra codec" FORCE)
set(PJMEDIA_WITH_OPENCORE_AMRNB_CODEC OFF CACHE BOOL "Disable OpenCore AMR-NB codec" FORCE)
set(PJMEDIA_WITH_OPENCORE_AMRWB_CODEC OFF CACHE BOOL "Disable OpenCore AMR-WB codec" FORCE)
set(PJMEDIA_WITH_OPUS_CODEC OFF CACHE BOOL "Disable OPUS codec" FORCE)
set(PJMEDIA_WITH_SILK_CODEC OFF CACHE BOOL "Disable SILK codec" FORCE)
set(PJMEDIA_WITH_SPEEX_CODEC OFF CACHE BOOL "Disable Speex codec" FORCE)

# Options: pjproject/pjmedia/audio device
set(PJMEDIA_WITH_AUDIODEV OFF CACHE BOOL "Disable audio device" FORCE)
set(PJMEDIA_WITH_AUDIODEV_ALSA OFF CACHE BOOL "Disable ALSA audio device" FORCE)
set(PJMEDIA_WITH_AUDIODEV_COREAUDIO OFF CACHE BOOL "Disable CoreAudio" FORCE)
set(PJMEDIA_WITH_AUDIODEV_JNI OFF CACHE BOOL "Disable JNI audio device" FORCE)
set(PJMEDIA_WITH_AUDIODEV_NULL OFF CACHE BOOL "Disable null audio device" FORCE)
set(PJMEDIA_WITH_AUDIODEV_OBOE OFF CACHE BOOL "Disable Oboe audio device" FORCE)
set(PJMEDIA_WITH_AUDIODEV_WASAPI OFF CACHE BOOL "Disable WASAPI audio device" FORCE)
set(PJMEDIA_WITH_AUDIODEV_WMME OFF CACHE BOOL "Disable WMME audio device" FORCE)

# Options: pjproject/pjmedia/video device
set(PJMEDIA_WITH_VIDEODEV OFF CACHE BOOL "Disable video device" FORCE)
set(PJMEDIA_WITH_VIDEODEV_AVI OFF CACHE BOOL "Disable AVI video device" FORCE)
set(PJMEDIA_WITH_VIDEODEV_DSHOW OFF CACHE BOOL "Disable DirectShow video device" FORCE)
set(PJMEDIA_WITH_VIDEODEV_FFMPEG OFF CACHE BOOL "Disable FFmpeg video device" FORCE)
set(PJMEDIA_WITH_VIDEODEV_METAL OFF CACHE BOOL "Disable Metal video device" FORCE)
set(PJMEDIA_WITH_VIDEODEV_OPENGL OFF CACHE BOOL "Disable OpenGL video device" FORCE)
set(PJMEDIA_WITH_VIDEODEV_QT OFF CACHE BOOL "Disable Qt video device" FORCE)
set(PJMEDIA_WITH_VIDEODEV_SDL OFF CACHE BOOL "Disable SDL video device" FORCE)
set(PJMEDIA_WITH_VIDEODEV_V4L2 OFF CACHE BOOL "Disable V4L2 video device" FORCE)

# Options: pjproject/pjsip
set(PJSIP_WITH_TLS OFF CACHE BOOL "Disable TLS transport" FORCE)
set(SRTP_WITH_OPENSSL OFF CACHE BOOL "Disable OpenSSL support of bundled srtp" FORCE)

# Options: rapidyaml
set(RYML_INSTALL OFF CACHE BOOL "Disable rapidyaml install" FORCE)
set(RYML_USE_ASSERT OFF CACHE BOOL "Disable rapidyaml assertions" FORCE)

# Dependencies of lsquic: libevent
set(EVENT_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libevent/include
    ${CMAKE_BINARY_DIR}/third_party/libevent/include)
set(EVENT_LIB event)

# Dependencies of lsquic: BoringSSL, use bundled BoringSSL
set(LSQUIC_LIBSSL "BORINGSSL")
set(BORINGSSL_INCLUDE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/boringssl/include)
set(BORINGSSL_LIB_ssl ssl)
set(BORINGSSL_LIB_crypto crypto)

set(CURRENT_SSL_INCLUDES ${BORINGSSL_INCLUDE})
set(CURRENT_SSL_LIB_ssl ${BORINGSSL_LIB_ssl})
set(CURRENT_SSL_LIB_crypto ${BORINGSSL_LIB_crypto})

if(CUSTOM_BORINGSSL_PREFIX AND CUSTOM_BORINGSSL_PREFIX_SYMBOLS)
  message(STATUS "Use custom boringssl prefix: ${CUSTOM_BORINGSSL_PREFIX}")
  set(CUSTOM_BORINGSSL_PREFIX_ENABLED TRUE)
  set(BORINGSSL_PREFIX ${CUSTOM_BORINGSSL_PREFIX})
  set(BORINGSSL_PREFIX_SYMBOLS ${CUSTOM_BORINGSSL_PREFIX_SYMBOLS})
  add_compile_definitions(BORINGSSL_PREFIX=${BORINGSSL_PREFIX})

  # Do NOT include this directory globally because BoringSSL's internal
  # build will add it for its own targets (crypto/ssl), and we want to
  # avoid polluting the global include path unless necessary.
  # include_directories(
  #   ${CMAKE_BINARY_DIR}/third_party/boringssl/symbol_prefix_include
  # )
endif()

add_subdirectory(third_party/boringssl EXCLUDE_FROM_ALL)
add_subdirectory(third_party/libevent EXCLUDE_FROM_ALL)
add_subdirectory(third_party/libuv EXCLUDE_FROM_ALL)
add_subdirectory(third_party/libjuice EXCLUDE_FROM_ALL)
add_subdirectory(third_party/lsquic EXCLUDE_FROM_ALL)

if(CUSTOM_BORINGSSL_PREFIX_ENABLED)
  get_all_targets_recursive(LSQUIC_TARGETS third_party/lsquic)
  add_dependencies_to_targets(TARGETS ${LSQUIC_TARGETS} DEPENDS boringssl_prefix_symbols)
  add_include_directories_to_targets(
    TARGETS ${LSQUIC_TARGETS} INCLUDES
    ${CMAKE_BINARY_DIR}/third_party/boringssl/symbol_prefix_include)
  list(APPEND CURRENT_SSL_INCLUDES ${CMAKE_BINARY_DIR}/third_party/boringssl/symbol_prefix_include)
endif()

if(APPLE AND NOT BUILD_IOS_LIBS)
  # On macOS, clang implicitly adds -lc++ when linking C++ targets, while
  # lsquic also appends -lstdc++ explicitly (ld maps it to libc++ on Darwin),
  # which triggers "ignoring duplicate libraries: '-lc++'" warnings.
  # Remove the redundant -lstdc++ here.
  get_all_targets_recursive(LSQUIC_TARGETS third_party/lsquic)
  foreach(lsquic_target ${LSQUIC_TARGETS})
    get_property(has_link_libs TARGET ${lsquic_target} PROPERTY LINK_LIBRARIES SET)
    if(has_link_libs)
      get_target_property(lsquic_link_libs ${lsquic_target} LINK_LIBRARIES)
      if(lsquic_link_libs MATCHES "-lstdc\\+\\+")
        list(REMOVE_ITEM lsquic_link_libs "-lstdc++")
        set_target_properties(${lsquic_target} PROPERTIES LINK_LIBRARIES "${lsquic_link_libs}")
      endif()
    endif()
  endforeach()
endif()

if(NOT BUILD_IOS_LIBS AND NOT BUILD_ANDROID_LIBS)
  add_subdirectory(third_party/rapidyaml EXCLUDE_FROM_ALL)

  # pjlib, pjlib-util, pjnath
  add_subdirectory(third_party/pjsip EXCLUDE_FROM_ALL)

  add_subdirectory(src)
endif()
