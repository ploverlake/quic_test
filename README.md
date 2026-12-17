# quic_test

A local NAT traversal and QUIC test workspace. It builds a simple test app that performs UDP hole punching and then exchanges data over QUIC.

## Prerequisites

- CMake (≥ 3.22)
  - Debian/Ubuntu: `sudo apt install cmake`
  - macOS: `brew install cmake`
- g++/clang++ (g++ ≥ 12 or clang++ ≥ 15, must support C++20)
  - Debian/Ubuntu: `sudo apt install build-essential`
  - macOS: `Xcode` (latest)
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
- Ninja (Optional; the build falls back to the CMake default generator when it is not installed)
  - Debian/Ubuntu: `sudo apt install ninja-build`
  - macOS: `brew install ninja`

## Layout

### Dependencies

All dependencies are under `third_party/`. See [third_party/README.md](third_party/README.md).

### Targets

- `src/juice_lsquic_test.cc` NAT hole‑punch (libjuice) + QUIC (LSQUIC) over libuv; client and server run in one process
- `src/juice_lsquic_virtual_addr.cc` Same flow as `juice_lsquic_test`, but each endpoint is assigned a virtual address (`make_virtual_address`) for its local and peer address
- `src/ws_echo_server.cc` WebSocket echo server (ws, CLI-configured port, required)
- `src/ws_echo_client.cc` WebSocket echo client (ws)
- `src/wss_echo_server.cc` WebSocket echo server (wss, CLI-configured port, required)
- `src/wss_echo_client.cc` WebSocket echo client (wss)

## Configure & Build

```bash
$ cmake -S . -B build/example -DCUSTOM_CONFIG_ROOT="$PWD/config"
$ cmake --build build/example -j 8
```

`CUSTOM_CONFIG_ROOT` points to the directory holding `config.yaml`. `juice_lsquic_test` and `juice_lsquic_virtual_addr` read `stun_server.host` and `stun_server.port` from it.

Alternatively, `./utils/build_example.sh` configures and builds the same directory (Debug by default, with the BoringSSL symbol prefix applied). See [Utils Scripts](#utils-scripts).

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

LSQUIC demo binaries (require libevent) are enabled by default but are not part of the default build target. Build them explicitly:

```bash
$ cmake --build build/example --target echo_server echo_client http_server http_client
```

`./utils/build_example.sh` builds them as well.

- Echo server (TLS):

```bash
$ ./build/example/third_party/lsquic/bin/echo_server \
    -s 127.0.0.1:10086 \
    -c localhost,/path/cert.crt,/path/privkey.key -L info
```

- Echo client:

```bash
$ ./build/example/third_party/lsquic/bin/echo_client \
    -s 127.0.0.1:10086 -H localhost -L info
```

Type a line and press Enter to see echo.

## PJNATH Demo

- Minimal standalone `pjnath` demo that simulates two peers in one process and runs ICE between them to attempt local hairpin punching.
- Usage:

  ```bash
  $ ./build/example/src/pjnath_demo
  ```

The demo creates two ICE transports bound to local ports `50000` and `50001`, each using the hard-coded STUN server `stun.l.google.com:19302`. Each peer prints its candidates (`local-cand`, `new-cand`), then the two peers exchange candidates and start ICE negotiation. After a peer's negotiation succeeds, it prints `nominated local=... remote=...` and sends a `ping` to the nominated remote address. If the LAN/NAT supports hairpin, both sides receive the packets and print `[rx] from=... data=ping`. The demo exits when either peer finishes negotiation or after 30 seconds.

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

- The symbols file is one symbol per line; everything from `#` to the end of a line is treated as a comment and ignored.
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
  - Default deployment target: `11.0` with Xcode earlier than 27.0, `15.0` with Xcode 27.0 and later.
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

### `utils/update_deps.py`

Updates every library under `third_party/` to the latest release tag, then syncs the recorded versions in [third_party/README.md](third_party/README.md). `websocketpp` follows the `develop` branch instead.

- **Usage**: `./utils/update_deps.py [options]`
- **Tip**: Run with `--help` to see all available options. Use `--dry-run` to list the targets without changing anything.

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
