# quic_test

A local NAT traversal and QUIC test workspace. It builds a simple test app that performs UDP hole punching and then exchanges data over QUIC.

## Prerequisites

- g++/clang++ (g++ ≥ 12 or clang++ ≥ 15, must support C++20)
  - Debian/Ubuntu: `sudo apt install build-essential`
  - macOS: `Xcode` (latest)
- CMake (≥ 3.22)
  - Debian/Ubuntu: `sudo apt install cmake`
  - macOS: `brew install cmake`
- Ninja
  - Debian/Ubuntu: `sudo apt install ninja-build`
  - macOS: `brew install ninja`
- Go (Required for BoringSSL symbol prefixing)
  - Debian/Ubuntu: `sudo apt install golang`
  - macOS: `brew install go`
- Perl (Required for BoringSSL)
  - Debian/Ubuntu: `sudo apt install perl`
  - macOS: Pre-installed or `brew install perl`
- zlib
  - Debian/Ubuntu: `sudo apt install zlib1g-dev`
  - macOS: Pre-installed
- Android NDK (≥ r27d, required for Android build)
  - Set the `ANDROID_NDK_HOME` environment variable to the NDK directory

## Layout

### Dependencies

- `third_party/asio/` [Asio](https://github.com/chriskohlhoff/asio) (header-only) for WebSocketpp — asio-1-32-0
- `third_party/boringssl/` [BoringSSL](https://github.com/google/boringssl) TLS for LSQUIC IETF mode — 0.20251110.0
- `third_party/cxxopts/` [cxxopts](https://github.com/jarro2783/cxxopts) (header-only) — v3.3.1
- `third_party/libevent/` [libevent](https://github.com/libevent/libevent) event loop for LSQUIC demos — release-2.1.12-stable
- `third_party/libjuice/` [libjuice](https://github.com/paullouisageneau/libjuice) ICE library (UDP hole punching) — v1.7.0
- `third_party/libuv/` [libuv](https://github.com/libuv/libuv) cross‑platform event loop — v1.51.0
- `third_party/lsquic/` [LSQUIC](https://github.com/litespeedtech/lsquic) QUIC library + demo apps — v4.3.2
- `third_party/pjsip/` [PJSIP](https://github.com/pjsip/pjproject) only `pjlib`, `pjlib-util`, `pjnath` are used for STUN/NAT - master
- `third_party/rapidyaml/` [rapidyaml](https://github.com/biojppm/rapidyaml) YAML library — v0.10.0
- `third_party/websocketpp/` [WebSocket++](https://github.com/zaphoyd/websocketpp) WebSocket library (header-only) — develop(b9aeec6)

### Targets

- `src/juice_lsquic_test.cc` NAT hole‑punch (libjuice) + QUIC over libuv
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
$ ./build/example/src/ws_echo_server -p 10086
$ ./build/example/src/ws_echo_client -p 10086
$ ./build/example/src/ws_echo_client -u ws://127.0.0.1:10086

$ ./build/example/src/ws_echo_server --help
$ ./build/example/src/ws_echo_client --help
```

#### Run TLS echo (wss)

```bash
$ ./build/example/src/wss_echo_server -c /path/to/cert.crt -k /path/to/privkey.key -p 10086
$ ./build/example/src/wss_echo_client -p 10086 -m "hello tls"
$ ./build/example/src/wss_echo_client -u wss://127.0.0.1:10086 -m "hello tls"

$ ./build/example/src/wss_echo_server --help
$ ./build/example/src/wss_echo_client --help
```

## LSQUIC Demos

Build enables LSQUIC demo binaries (require libevent):

- Echo server (TLS):

```bash
$ ./build/example/src/third_party/lsquic/bin/echo_server \
    -s 127.0.0.1:10086 \
    -c localhost,/path/cert.crt,/path/privkey.key -L info
```

- Echo client:

```bash
$ ./build/example/src/third_party/lsquic/bin/echo_client \
    -s 127.0.0.1:10086 -H localhost -L info
```

Type a line and press Enter to see echo.

## PJNATH Demo

- Minimal standalone `pjnath` demo performs STUN binding and simulates two peers in one process to attempt local hairpin punching.
- Usage:

  ```bash
  $ ./build/example/src/pjnath_demo
  ```

The demo creates two UDP transports bound to different local ports, and each gets its `mapped=` address via STUN. Then each sends a `ping` to the other's mapped address. If the LAN/NAT supports hairpin, both sides receive packets and print them.

## BoringSSL Symbol Prefixing

Purpose:

Add a custom prefix to BoringSSL symbols to avoid conflicts when linking with other OpenSSL/BoringSSL.

Requirements:

- Recent Go toolchain
- Use BoringSSL’s `util/read_symbols.go` to generate the symbol list

Steps:

1. Build BoringSSL once without prefixing to produce `.a` files

   ```bash
   $ cmake -G Ninja -S . -B build -DCMAKE_BUILD_TYPE=Release
   $ ninja -C build ssl crypto
   ```

2. Generate the symbol list from the static libraries

   ```bash
   $ cd third_party/boringssl
   $ go run util/read_symbols.go -out build/boringssl_symbols.txt \
       /path/to/libcrypto.a /path/to/libssl.a
   ```

3. Reconfigure with prefixing enabled and rebuild

   ```bash
   $ cmake -G Ninja -S . -B build \
       -DCMAKE_BUILD_TYPE=Release \
       -DCUSTOM_BORINGSSL_PREFIX=MYBSSL \
       -DCUSTOM_BORINGSSL_PREFIX_SYMBOLS="/path/to/boringssl_symbols.txt"
   $ ninja -C build ssl crypto
   ```

Notes:

- The symbols file is one symbol per line; lines starting with `#` are ignored.
- You can include multiple `.a` paths (e.g., different architectures); the tool de‑duplicates symbols.
- Prefixing is experimental in BoringSSL and may change across versions.

## Utils Scripts

Helper scripts are located in `utils/`.

### `utils/build_example.sh`

Builds the example project

- **Usage**: `./utils/build_example.sh [options]`
- **Tip**: Run with `--help` to see all available options.

### `utils/build_ios_libs.sh`

Builds iOS static libraries for project dependencies.

- **Usage**: `./utils/build_ios_libs.sh [options] [deployment-target]`
- **Tip**: Run with `--help` to see all available options.
- **Features**:
  - Builds `iphoneos` (arm64) and `iphonesimulator` (arm64, x86_64) architectures.
  - Default deployment target: `11.0`.
  - Components built: `boringssl`, `libevent`, `libuv`, `libjuice`, `lsquic`.

> [!IMPORTANT]
> **BoringSSL symbol prefixing is opt-in for this script.** Enable it with
> `-p <name>`, `--prefix <name>`, or `--prefix=<name>`; the name must be a C
> identifier such as `P2P` or `MYBSSL`. Without `--prefix`, BoringSSL keeps its
> default symbol names and no prefix headers are generated. Background:
> [BoringSSL Symbol Prefixing](#boringssl-symbol-prefixing).

```bash
$ ./utils/build_ios_libs.sh -p MYBSSL        # prefix BoringSSL symbols with MYBSSL
$ ./utils/build_ios_libs.sh -p P2P 12.0      # ... and target iOS 12.0
```

### `utils/build_android_libs.sh`

Builds Android static libraries for project dependencies.

- **Usage**: `./utils/build_android_libs.sh [options] [android-platform]`
- **Tip**: Run with `--help` to see all available options.
- **Features**:
  - Builds for multiple ABIs: `arm64-v8a`, `armeabi-v7a`, `x86_64`.
  - Default API Level: `31` (Android 12).
  - Requires Android NDK ≥ r27d, located via `ANDROID_NDK_HOME`.
  - Components built: `boringssl`, `libevent`, `libuv`, `libjuice`, `lsquic`.

### `utils/gen_boringssl_symbols.py`

Generates the BoringSSL exported-symbol list from one or more BoringSSL static libraries, using BoringSSL's `util/read_symbols.go`.

- **Usage**: `./utils/gen_boringssl_symbols.py -o <output_file> <archive_file> [archive_file ...]`
- **Tip**: Run with `--help` to see all available options.

Before generating the symbol list:

- Build first so that `libcrypto.a` and `libssl.a` exist. The build scripts in `utils/` can be used (see above).
- The build must be in **Release** mode.
- The build must not add a prefix to BoringSSL symbols:
  - `build_example.sh` applies a prefix by default; pass `--no-prefix` to disable it.

    ```bash
    $ cd /path/to/quic_test

    # Disable prefixing and enable release mode
    $ ./utils/build_example.sh --no-prefix --release
    ```

  - `build_ios_libs.sh` does not add a prefix unless `--prefix` is given.

    ```bash
    $ cd /path/to/quic_test

    # Default release mode and no prefixing
    $ ./utils/build_ios_libs.sh
    ```

Examples:

```bash
$ cd /path/to/quic_test

# Generate symbols for example project
$ ./utils/gen_boringssl_symbols.py -o utils/boringssl_symbols.txt \
    build/example/third_party/boringssl/libcrypto.a \
    build/example/third_party/boringssl/libssl.a

# Generate symbols for iOS arm64
$ ./utils/gen_boringssl_symbols.py -o utils/boringssl_symbols_ios/boringssl_symbols_ios_arm64.txt \
    build/ios/intermediates/iphoneos-arm64/third_party/boringssl/libcrypto.a \
    build/ios/intermediates/iphoneos-arm64/third_party/boringssl/libssl.a

# Generate symbols for iOS simulator arm64
$ ./utils/gen_boringssl_symbols.py -o utils/boringssl_symbols_ios/boringssl_symbols_simulator_arm64.txt \
    build/ios/intermediates/iphonesimulator-arm64/third_party/boringssl/libcrypto.a \
    build/ios/intermediates/iphonesimulator-arm64/third_party/boringssl/libssl.a

# Generate symbols for iOS simulator x86_64
$ ./utils/gen_boringssl_symbols.py -o utils/boringssl_symbols_ios/boringssl_symbols_simulator_x86_64.txt \
    build/ios/intermediates/iphonesimulator-x86_64/third_party/boringssl/libcrypto.a \
    build/ios/intermediates/iphonesimulator-x86_64/third_party/boringssl/libssl.a
```

### `utils/merge_symbols.py`

Merges one or more exported-symbol files into a single file. Duplicate lines are removed, and the output is sorted.

- **Usage**: `./utils/merge_symbols.py -o <output_file> <input_file> [input_file ...]`
- **Tip**: Run with `--help` to see all available options.

Example:

```bash
$ cd /path/to/quic_test

# Merge simulator symbols
$ ./utils/merge_symbols.py -o utils/boringssl_symbols_ios/boringssl_symbols_simulator_universal.txt \
    utils/boringssl_symbols_ios/boringssl_symbols_simulator_arm64.txt \
    utils/boringssl_symbols_ios/boringssl_symbols_simulator_x86_64.txt
```
