# nat_quic_test

A local NAT traversal and QUIC test workspace. It builds a simple test app that performs UDP hole punching and then exchanges data over QUIC.

## Prerequisites

- macOS with CMake ≥ 3.18 and Clang
- Submodules initialized for LSQUIC (ls-qpack, lshpack):
  - `git submodule update --init --recursive`

## Layout

### Dependencies

- `third_party/libjuice/` ICE library (UDP hole punching) — v1.7.0
- `third_party/lsquic/` QUIC library + demo apps — v4.3.2
- `third_party/libevent/` event loop for LSQUIC demos — master
- `third_party/boringssl/` TLS for LSQUIC IETF mode — v0.20251110.0
- `third_party/websocketpp/` WebSocket library (header-only); echo clients/servers use standalone Asio — v0.8.2
- `third_party/asio/` Asio (header-only) for WebSocketpp — v1.32.0; builds define `ASIO_STANDALONE`
- `third_party/cxxopts/` cxxopts (header-only) — v3.3.1

### Targets

- `src/nat_quic_test.cc` Combined hole-punch + QUIC test
- `src/ws_echo_server.cc` WebSocket echo server (ws, port 9002)
- `src/ws_echo_client.cc` WebSocket echo client (ws)
- `src/wss_echo_server.cc` WebSocket echo server (wss, CLI-configured port)
- `src/wss_echo_client.cc` WebSocket echo client (wss)

## Configure & Build

```bash
$ cmake -S . -B build
$ cmake --build build -j 8
```

### WebSocket Echo

#### Run non-TLS echo (ws)

```bash
./build/ws_echo_server --port 9002
./build/ws_echo_client --port 9002 --host localhost --message "hello"
./build/ws_echo_client --uri ws://127.0.0.1:9002 --message "hi"

./build/ws_echo_server --help
./build/ws_echo_client --help
```

#### Run TLS echo (wss)

```bash
./build/wss_echo_server -c /path/to/cert.crt -k /path/to/privkey.key -p 9003
./build/wss_echo_client --port 9003 --host localhost --message "hello tls"
./build/wss_echo_client --uri wss://127.0.0.1:9003 --message "secure hello"

./build/wss_echo_server --help
./build/wss_echo_client --help
```

## LSQUIC Demos

Build enables LSQUIC demo binaries (require libevent):

- Echo server (TLS):

```bash
./build/third_party/lsquic/bin/echo_server \
  -s 127.0.0.1:10086 \
  -c localhost,/path/cert.crt,/path/privkey.key -L info
```

- Echo client:

```bash
./build/third_party/lsquic/bin/echo_client \
  -s 127.0.0.1:10086 -H localhost -L info
```

Type a line and press Enter to see echo.

## Common Build Toggles

- `LSQUIC_BIN=ON` build demo binaries
- `LSQUIC_TESTS=OFF` disable LSQUIC unit tests
- `EVENT__LIBRARY_TYPE=STATIC` build libevent static only
- `EVENT_INCLUDE_DIR` includes both source headers and generated headers:
  - `${CMAKE_SOURCE_DIR}/third_party/libevent/include`
  - `${CMAKE_BINARY_DIR}/third_party/libevent/include`
