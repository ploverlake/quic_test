cmake_minimum_required(VERSION 3.18)
project(quic_test C CXX)

# Language standard
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Set lsquic to use boringssl
set(LSQUIC_LIBSSL "BORINGSSL")
set(BORINGSSL_INCLUDE ${CMAKE_SOURCE_DIR}/third_party/boringssl/include)
set(BORINGSSL_LIB_ssl ssl)
set(BORINGSSL_LIB_crypto crypto)
set(EVENT_INCLUDE_DIR ${CMAKE_SOURCE_DIR}/third_party/libevent/include
                      ${CMAKE_BINARY_DIR}/third_party/libevent/include
)
set(EVENT_LIB event)

# cmake-format: off
# Not work
# add_definitions(-DLSQUIC_ENABLE_HANDSHAKE_DISABLE=1)
# cmake-format: on

# Add pjsip cmake module path
list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/third_party/pjsip/cmake")

set(BUILD_SHARED_LIBS
    OFF
    CACHE BOOL "Build static libs" FORCE
)
set(LSQUIC_BIN
    ON
    CACHE BOOL "Build example binaries of lsquic" FORCE
)
set(NO_TESTS
    ON
    CACHE BOOL "Disable libjuice tests" FORCE
)
set(BUILD_TESTING
    OFF
    CACHE BOOL "Disable boringssl tests" FORCE
)
set(LSQUIC_TESTS
    OFF
    CACHE BOOL "Disable lsquic unit tests" FORCE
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
set(PJNATH_WITH_UPNP
    OFF
    CACHE BOOL "Enable UPnP support" FORCE
)
set(PJLIB_WITH_SSL
    ""
    CACHE STRING "Disable pjlib SSL" FORCE
)
set(LIBUV_BUILD_SHARED
    OFF
    CACHE BOOL "Build libuv shared library" FORCE
)

# C++ compile definitions
add_compile_definitions(ASIO_STANDALONE CXXOPTS_NO_EXCEPTIONS)

add_subdirectory(third_party/libjuice)
add_subdirectory(third_party/libevent)
add_subdirectory(third_party/boringssl)
add_subdirectory(third_party/lsquic)
add_subdirectory(third_party/pjsip/pjlib)
add_subdirectory(third_party/pjsip/pjlib-util)
add_subdirectory(third_party/pjsip/pjnath)
add_subdirectory(third_party/libuv)

add_executable(juice_lsquic_test src/juice_lsquic_test.cc)
target_include_directories(
  juice_lsquic_test
  PRIVATE third_party/libjuice/include third_party/lsquic/include
          third_party/boringssl/include third_party/libuv/include
          third_party/cxxopts/include
)
target_link_libraries(
  juice_lsquic_test
  PRIVATE juice-static
          lsquic
          ssl
          crypto
          z
          uv_a
          pthread
)

add_executable(ws_echo_server src/ws_echo_server.cc)
target_include_directories(
  ws_echo_server PRIVATE third_party/websocketpp third_party/asio/asio/include
                         third_party/cxxopts/include
)
target_link_libraries(ws_echo_server PRIVATE pthread)

add_executable(ws_echo_client src/ws_echo_client.cc)
target_include_directories(
  ws_echo_client PRIVATE third_party/websocketpp third_party/asio/asio/include
                         third_party/cxxopts/include
)
target_link_libraries(ws_echo_client PRIVATE pthread)

add_executable(wss_echo_server src/wss_echo_server.cc)
target_include_directories(
  wss_echo_server
  PRIVATE third_party/websocketpp third_party/asio/asio/include
          third_party/boringssl/include third_party/cxxopts/include
)
target_link_libraries(wss_echo_server PRIVATE ssl crypto pthread)

add_executable(wss_echo_client src/wss_echo_client.cc)
target_include_directories(
  wss_echo_client
  PRIVATE third_party/websocketpp third_party/asio/asio/include
          third_party/boringssl/include third_party/cxxopts/include
)
target_link_libraries(wss_echo_client PRIVATE ssl crypto pthread)

add_executable(pjnath_demo src/pjnath_demo.cc)
target_include_directories(
  pjnath_demo
  PRIVATE third_party/pjsip/pjlib/include third_party/pjsip/pjlib-util/include
          third_party/pjsip/pjnath/include
)
target_link_libraries(pjnath_demo PRIVATE pjnath pjlib-util)

add_library(p2p_transport src/p2p_transport/p2p_transport.cc)
target_include_directories(
  p2p_transport
  PUBLIC ${CMAKE_SOURCE_DIR}/include
  PRIVATE third_party/libjuice/include third_party/lsquic/include
          third_party/boringssl/include
)
target_link_libraries(
  p2p_transport PRIVATE juice-static lsquic ssl crypto z pthread
)

add_executable(pt_send src/examples/pt_send.cc)
target_include_directories(pt_send PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(pt_send PRIVATE p2p_transport)

add_executable(pt_recv src/examples/pt_recv.cc)
target_include_directories(pt_recv PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(pt_recv PRIVATE p2p_transport)
