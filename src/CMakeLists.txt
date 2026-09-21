find_package(Threads REQUIRED)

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

add_executable(juice_lsquic_test juice_lsquic_test.cc)
target_include_directories(
  juice_lsquic_test
  PRIVATE ${CURRENT_SSL_INCLUDES}
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/libuv/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/libjuice/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/lsquic/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/cxxopts/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/rapidyaml/src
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

add_executable(juice_lsquic_virtual_addr juice_lsquic_virtual_addr.cc)
target_include_directories(
  juice_lsquic_virtual_addr
  PRIVATE ${CURRENT_SSL_INCLUDES}
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/libuv/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/libjuice/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/lsquic/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/cxxopts/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/rapidyaml/src
)
target_link_libraries(
  juice_lsquic_virtual_addr
  PRIVATE ryml::ryml
          juice
          lsquic
          ${CURRENT_SSL_LIB_ssl}
          ${CURRENT_SSL_LIB_crypto}
          uv_a
          z
          Threads::Threads
)

add_executable(wss_echo_server wss_echo_server.cc)
target_include_directories(
  wss_echo_server
  PRIVATE ${CURRENT_SSL_INCLUDES}
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/cxxopts/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/asio/asio/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/websocketpp
)
target_link_libraries(
  wss_echo_server PRIVATE ${CURRENT_SSL_LIB_ssl} ${CURRENT_SSL_LIB_crypto}
                          Threads::Threads
)

add_executable(wss_echo_client wss_echo_client.cc)
target_include_directories(
  wss_echo_client
  PRIVATE ${CURRENT_SSL_INCLUDES}
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/cxxopts/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/asio/asio/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/websocketpp
)
target_link_libraries(
  wss_echo_client PRIVATE ${CURRENT_SSL_LIB_ssl} ${CURRENT_SSL_LIB_crypto}
                          Threads::Threads
)

add_executable(ws_echo_server ws_echo_server.cc)
target_include_directories(
  ws_echo_server
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/cxxopts/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/asio/asio/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/websocketpp
)
target_link_libraries(ws_echo_server PRIVATE Threads::Threads)

add_executable(ws_echo_client ws_echo_client.cc)
target_include_directories(
  ws_echo_client
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/cxxopts/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/asio/asio/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/websocketpp
)
target_link_libraries(ws_echo_client PRIVATE Threads::Threads)

add_executable(pjnath_demo pjnath_demo.cc)
target_include_directories(
  pjnath_demo
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/pjsip/pjlib/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/pjsip/pjlib-util/include
          ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/pjsip/pjnath/include
)
target_link_libraries(pjnath_demo PRIVATE pjnath pjlib-util)
