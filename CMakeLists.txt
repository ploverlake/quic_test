cmake_minimum_required(VERSION 3.18)
project(quic_test C CXX)

# Build iOS static third_party libs only
option(BUILD_IOS_LIBS "Build iOS static third_party libs only" OFF)
option(BUILD_ANDROID_LIBS "Build Android libs" OFF)

if (BUILD_IOS_LIBS AND CMAKE_SYSTEM_NAME MATCHES "Linux")
  message(FATAL_ERROR "BUILD_IOS_LIBS cannot be ON on Linux platform")
endif ()

if (BUILD_IOS_LIBS AND BUILD_ANDROID_LIBS)
  message(FATAL_ERROR "BUILD_IOS_LIBS and BUILD_ANDROID_LIBS cannot be both ON")
endif ()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if (BUILD_ANDROID_LIBS OR CMAKE_SYSTEM_NAME MATCHES "Linux")
  set(CMAKE_C_EXTENSIONS ON)
endif ()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if (BUILD_ANDROID_LIBS OR CMAKE_SYSTEM_NAME MATCHES "Linux")
  set(CMAKE_CXX_EXTENSIONS ON)
endif ()

set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -O0")
set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -Os")
set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -O0")
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -Os")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fno-exceptions -fno-rtti")

set(BUILD_SHARED_LIBS
    OFF
    CACHE BOOL "Build static libs" FORCE
)
set(NO_TESTS
    ON
    CACHE BOOL "Disable libjuice tests" FORCE
)
set(BUILD_TESTING
    OFF
    CACHE BOOL "Disable tests" FORCE
)
set(LSQUIC_SHARED_LIB
    OFF
    CACHE BOOL "Build lsquic static library" FORCE
)
set(LSQUIC_TESTS
    OFF
    CACHE BOOL "Disable lsquic unit tests" FORCE
)
set(LIBUV_BUILD_SHARED
    OFF
    CACHE BOOL "Build libuv shared library" FORCE
)
set(EVENT__FORCE_KQUEUE_CHECK
    ON
    CACHE BOOL "Force kqueue check" FORCE
)
set(EVENT__DISABLE_SAMPLES
    ON
    CACHE BOOL "Disable libevent samples" FORCE
)
set(EVENT__DISABLE_TESTS
    ON
    CACHE BOOL "Disable libevent tests" FORCE
)
set(EVENT__DISABLE_BENCHMARK
    ON
    CACHE BOOL "Disable libevent benchmarks" FORCE
)
set(EVENT__DISABLE_REGRESS
    ON
    CACHE BOOL "Disable libevent regress tests" FORCE
)
set(EVENT__LIBRARY_TYPE
    STATIC
    CACHE STRING "Build libevent static only" FORCE
)
set(EVENT__DISABLE_OPENSSL
    ON
    CACHE BOOL "Disable libevent OpenSSL support" FORCE
)
set(EVENT__DISABLE_MBEDTLS
    ON
    CACHE BOOL "Disable libevent mbedTLS support" FORCE
)

# pipe2() is available in Android API >= 9, but some older NDK/Device
# combinations might have issues or libevent detection might fail.
# Forcing it OFF is a safe bet for compatibility.
set(EVENT__HAVE_PIPE2
    OFF
    CACHE BOOL "Disable pipe2()" FORCE
)

# Use bundled BoringSSL, variables for lsquic
set(LSQUIC_LIBSSL "BORINGSSL")
set(BORINGSSL_INCLUDE ${CMAKE_SOURCE_DIR}/third_party/boringssl/include)
set(BORINGSSL_LIB_ssl ssl)
set(BORINGSSL_LIB_crypto crypto)

set(EVENT_INCLUDE_DIR ${CMAKE_SOURCE_DIR}/third_party/libevent/include
                      ${CMAKE_BINARY_DIR}/third_party/libevent/include
)
set(EVENT_LIB event)

if (BUILD_ANDROID_LIBS)
  # Android libc includes pthread, no explicit link needed.
  set(CMAKE_THREAD_LIBS_INIT "")
  set(CMAKE_HAVE_LIBC_PTHREAD 1)
  set(CMAKE_USE_PTHREADS_INIT 1)
  set(Threads_FOUND TRUE) # cmake-lint: disable=C0103
endif ()

if (BUILD_IOS_LIBS OR BUILD_ANDROID_LIBS)
  set(LSQUIC_BIN
      OFF
      CACHE BOOL "Build example binaries of lsquic" FORCE
  )

  set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -g")
  set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -g0")
  set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -g")
  set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -g0")

  # To optimize binary size of BoringSSL
  # add_compile_definitions(OPENSSL_SMALL=1)

  add_subdirectory(third_party/boringssl EXCLUDE_FROM_ALL)
  add_subdirectory(third_party/libevent EXCLUDE_FROM_ALL)
  add_subdirectory(third_party/libuv EXCLUDE_FROM_ALL)
  add_subdirectory(third_party/libjuice EXCLUDE_FROM_ALL)
  add_subdirectory(third_party/lsquic EXCLUDE_FROM_ALL)
else ()
  set(LSQUIC_BIN
      ON
      CACHE BOOL "Build example binaries of lsquic" FORCE
  )
  set(PJNATH_WITH_UPNP
      OFF
      CACHE BOOL "Enable UPnP support" FORCE
  )
  set(PJLIB_WITH_SSL
      ""
      CACHE STRING "Disable pjlib SSL" FORCE
  )

  set(RYML_INSTALL
      OFF
      CACHE BOOL "Disable ryml install" FORCE
  )
  set(RYML_USE_ASSERT
      OFF
      CACHE BOOL "Disable ryml assertions" FORCE
  )

  # Canonical variables for examples
  set(CURRENT_SSL_INCLUDES ${BORINGSSL_INCLUDE})
  set(CURRENT_SSL_LIB_ssl ${BORINGSSL_LIB_ssl})
  set(CURRENT_SSL_LIB_crypto ${BORINGSSL_LIB_crypto})

  # Prefer -pthread flag for threads support (Standard for Linux/macOS)
  set(THREADS_PREFER_PTHREAD_FLAG ON)

  find_package(Threads REQUIRED)

  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -g")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -g")

  add_compile_definitions(
    ASIO_STANDALONE
    ASIO_NO_EXCEPTIONS
    ASIO_NO_TYPEID
    CXXOPTS_NO_EXCEPTIONS
    CXXOPTS_NO_RTTI
    _WEBSOCKETPP_NO_EXCEPTIONS_
    RYML_USE_ASSERT=0
  )

  if (CUSTOM_CONFIG_ROOT)
    add_compile_definitions(CONFIG_ROOT="${CUSTOM_CONFIG_ROOT}")
  endif ()

  if (CUSTOM_BORINGSSL_PREFIX AND CUSTOM_BORINGSSL_PREFIX_SYMBOLS)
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
  endif ()

  add_subdirectory(third_party/boringssl EXCLUDE_FROM_ALL)
  add_subdirectory(third_party/libevent EXCLUDE_FROM_ALL)
  add_subdirectory(third_party/libuv EXCLUDE_FROM_ALL)
  add_subdirectory(third_party/libjuice EXCLUDE_FROM_ALL)
  add_subdirectory(third_party/lsquic EXCLUDE_FROM_ALL)
  add_subdirectory(third_party/rapidyaml EXCLUDE_FROM_ALL)

  if (CUSTOM_BORINGSSL_PREFIX_ENABLED)
    add_dependencies(lsquic boringssl_prefix_symbols)
    target_include_directories(
      lsquic
      PRIVATE ${CMAKE_BINARY_DIR}/third_party/boringssl/symbol_prefix_include
    )
    list(APPEND CURRENT_SSL_INCLUDES
         ${CMAKE_BINARY_DIR}/third_party/boringssl/symbol_prefix_include
    )
  endif ()

  if (NOT CMAKE_SYSTEM_NAME MATCHES "Linux")
    # Add pjsip cmake module path
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/third_party/pjsip/cmake")

    add_subdirectory(third_party/pjsip/pjlib EXCLUDE_FROM_ALL)
    add_subdirectory(third_party/pjsip/pjlib-util EXCLUDE_FROM_ALL)
    add_subdirectory(third_party/pjsip/pjnath EXCLUDE_FROM_ALL)
  endif ()

  add_executable(juice_lsquic_test src/juice_lsquic_test.cc)
  target_include_directories(
    juice_lsquic_test
    PRIVATE ${CURRENT_SSL_INCLUDES} third_party/libuv/include
            third_party/libjuice/include third_party/lsquic/include
            third_party/cxxopts/include third_party/rapidyaml/src
  )
  target_link_libraries(
    juice_lsquic_test
    PRIVATE ryml::ryml
            juice
            lsquic
            ${CURRENT_SSL_LIB_ssl}
            ${CURRENT_SSL_LIB_crypto}
            uv_a
            z
            Threads::Threads
  )

  add_executable(wss_echo_server src/wss_echo_server.cc)
  target_include_directories(
    wss_echo_server
    PRIVATE ${CURRENT_SSL_INCLUDES} third_party/cxxopts/include
            third_party/asio/asio/include third_party/websocketpp
  )
  target_link_libraries(
    wss_echo_server PRIVATE ${CURRENT_SSL_LIB_ssl} ${CURRENT_SSL_LIB_crypto}
                            Threads::Threads
  )

  add_executable(wss_echo_client src/wss_echo_client.cc)
  target_include_directories(
    wss_echo_client
    PRIVATE ${CURRENT_SSL_INCLUDES} third_party/cxxopts/include
            third_party/asio/asio/include third_party/websocketpp
  )
  target_link_libraries(
    wss_echo_client PRIVATE ${CURRENT_SSL_LIB_ssl} ${CURRENT_SSL_LIB_crypto}
                            Threads::Threads
  )

  if (CUSTOM_BORINGSSL_PREFIX_ENABLED)
    add_dependencies(juice_lsquic_test boringssl_prefix_symbols)
    add_dependencies(wss_echo_server boringssl_prefix_symbols)
    add_dependencies(wss_echo_client boringssl_prefix_symbols)
  endif ()

  add_executable(ws_echo_server src/ws_echo_server.cc)
  target_include_directories(
    ws_echo_server
    PRIVATE third_party/cxxopts/include third_party/asio/asio/include
            third_party/websocketpp
  )
  target_link_libraries(ws_echo_server PRIVATE Threads::Threads)

  add_executable(ws_echo_client src/ws_echo_client.cc)
  target_include_directories(
    ws_echo_client
    PRIVATE third_party/cxxopts/include third_party/asio/asio/include
            third_party/websocketpp
  )
  target_link_libraries(ws_echo_client PRIVATE Threads::Threads)

  if (NOT CMAKE_SYSTEM_NAME MATCHES "Linux")
    add_executable(pjnath_demo src/pjnath_demo.cc)
    target_include_directories(
      pjnath_demo
      PRIVATE third_party/pjsip/pjlib/include
              third_party/pjsip/pjlib-util/include
              third_party/pjsip/pjnath/include
    )
    target_link_libraries(pjnath_demo PRIVATE pjnath pjlib-util)
  endif ()
endif ()
