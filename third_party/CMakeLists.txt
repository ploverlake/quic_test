cmake_minimum_required(VERSION 3.22)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/utils.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/DependenciesOptions.cmake)

if(NOT BUILD_IOS_LIBS AND NOT BUILD_ANDROID_LIBS)
  # Build example binaries of lsquic only for non-iOS/Android platforms
  set(LSQUIC_BIN ON CACHE BOOL "Build example binaries of lsquic" FORCE)
endif()

# Dependencies of lsquic: libevent
set(EVENT_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libevent/include
    ${CMAKE_CURRENT_BINARY_DIR}/libevent/include)
set(EVENT_LIB event)

# Dependencies of lsquic: BoringSSL, use bundled BoringSSL
set(LSQUIC_LIBSSL "BORINGSSL")
set(BORINGSSL_INCLUDE ${CMAKE_CURRENT_SOURCE_DIR}/boringssl/include)
set(BORINGSSL_LIB_ssl ssl)
set(BORINGSSL_LIB_crypto crypto)

add_subdirectory(boringssl EXCLUDE_FROM_ALL)
add_subdirectory(libevent EXCLUDE_FROM_ALL)
add_subdirectory(libuv EXCLUDE_FROM_ALL)
add_subdirectory(libjuice EXCLUDE_FROM_ALL)
add_subdirectory(lsquic EXCLUDE_FROM_ALL)

if(APPLE AND NOT BUILD_IOS_LIBS)
  # On macOS, clang implicitly adds -lc++ when linking C++ targets, while
  # lsquic also appends -lstdc++ explicitly (ld maps it to libc++ on Darwin),
  # which triggers "ignoring duplicate libraries: '-lc++'" warnings.
  # Remove the redundant -lstdc++ here.
  get_all_targets_recursive(LSQUIC_TARGETS lsquic)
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
  add_subdirectory(rapidyaml EXCLUDE_FROM_ALL)

  # pjlib, pjlib-util, pjnath
  add_subdirectory(pjsip EXCLUDE_FROM_ALL)
endif()
