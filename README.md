# nat_quic_test

A local NAT traversal and QUIC test workspace. It builds a simple test app that performs UDP hole punching and then exchanges data over QUIC.

## Prerequisites

- macOS with CMake ≥ 3.18 and Clang
- Submodules initialized for LSQUIC (ls-qpack, lshpack):
  - `git submodule update --init --recursive`

## Layout

- `third_party/libjuice/` ICE library (UDP hole punching)
- `third_party/lsquic/` QUIC library + demo apps
- `third_party/libevent/` event loop for LSQUIC demos
- `third_party/boringssl/` TLS for LSQUIC IETF mode
- `src/nat_quic_test.cc` Combined hole-punch + QUIC test

## Configure & Build

```bash
$ cmake -S . -B build
$ cmake --build build -j 8
```

## LSQUIC Demos

Build enables LSQUIC demo binaries (require libevent):

- Echo server (TLS):

```bash
./build/third_party/lsquic/bin/echo_server \
  -s 127.0.0.1:10086 \
  -c www.example.com,/path/cert.pem,/path/privkey.pem -L info
```

- Echo client:

```bash
./build/third_party/lsquic/bin/echo_client \
  -s 127.0.0.1:10086 -H www.example.com -L info
```

Type a line and press Enter to see echo.

## Common Build Toggles

- `LSQUIC_BIN=ON` build demo binaries
- `LSQUIC_TESTS=OFF` disable LSQUIC unit tests
- `EVENT__LIBRARY_TYPE=STATIC` build libevent static only
- `EVENT_INCLUDE_DIR` includes both source headers and generated headers:
  - `${CMAKE_SOURCE_DIR}/third_party/libevent/include`
  - `${CMAKE_BINARY_DIR}/third_party/libevent/include`
