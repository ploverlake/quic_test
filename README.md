# quic_test

A local NAT traversal and QUIC test workspace. Perform UDP hole punching and then exchanges data over QUIC.

## Prerequisites

- CMake (≥ 3.22)
  - Debian/Ubuntu: `sudo apt install cmake`
  - macOS: `brew install cmake`
- g++/clang++ (g++ ≥ 12 or clang++ ≥ 15, must support C++20)
  - Debian/Ubuntu: `sudo apt install build-essential`
  - macOS: `Xcode` (latest)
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

### Examples

All examples are under `src/`.

- `juice_lsquic_test.cc` NAT hole‑punch (libjuice) + QUIC (LSQUIC) over libuv; client and server run in one process
- `juice_lsquic_virtual_addr.cc` Same flow as `juice_lsquic_test`, but each endpoint is assigned a virtual address (`make_virtual_address`) for its local and peer address
- `pjnath_demo.cc` ICE (host/srflx candidates via a public STUN server) negotiation between two peers in one process with libpjnath
- `ws_echo_server.cc` WebSocket echo server (ws, CLI-configured port, required)
- `ws_echo_client.cc` WebSocket echo client (ws)
- `wss_echo_server.cc` WebSocket echo server (wss, CLI-configured port, required)
- `wss_echo_client.cc` WebSocket echo client (wss)

## Configure & Build

```bash
$ cmake -S . -B build/example -DCUSTOM_CONFIG_ROOT="$PWD/config"
$ cmake --build build/example -j 8
```

`CUSTOM_CONFIG_ROOT` points to the directory holding `config.yaml`. `juice_lsquic_test` and `juice_lsquic_virtual_addr` read `stun_server.host` and `stun_server.port` from it.

Alternatively, `./utils/build_example.sh` configures and builds the same directory. See [Utils Scripts](#utils-scripts).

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

## BoringSSL Symbol Prefixing

Add a custom prefix to BoringSSL symbols to avoid conflicts when linking with other OpenSSL/BoringSSL.

Pass the prefix through the `CUSTOM_BORINGSSL_PREFIX` CMake variable; it is forwarded to BoringSSL's own `BORINGSSL_PREFIX` variable and defined for every target in this project.

```bash
$ cmake -G Ninja -S . -B build -DCUSTOM_BORINGSSL_PREFIX=MYBSSL
$ ninja -C build ssl crypto
```

Notes:

- The prefix must be a C identifier, e.g. `MYBSSL`.
- All BoringSSL symbols are prefixed, and the prefix mapping headers are shipped with BoringSSL.

## Utils Scripts

Helper scripts are located in `utils/`.

### `build_example.sh`

Builds the example project

- **Usage**: `build_example.sh [options]`
- **Tip**: Run with `--help` to see all available options.

### `build_ios_libs.sh`

Builds iOS static libraries for project dependencies.

- **Usage**: `build_ios_libs.sh [options] [deployment-target]`
- **Tip**: Run with `--help` to see all available options.
- **Features**:
  - Builds `iphoneos` (arm64) and `iphonesimulator` (arm64, x86_64) architectures.
  - Default deployment target: `11.0` with Xcode earlier than 27.0, `15.0` with Xcode 27.0 and later.
  - Components built: `boringssl`, `libevent`, `libuv`, `libjuice`, `lsquic`.

> [!IMPORTANT]
> **BoringSSL symbol prefixing is opt-in for this script.** Enable it with
> `-p <name>`, `--prefix <name>`, or `--prefix=<name>`; the name must be a C
> identifier such as `P2P` or `MYBSSL`. Without `--prefix`, BoringSSL keeps its
> default symbol names. Background:
> [BoringSSL Symbol Prefixing](#boringssl-symbol-prefixing).

```bash
$ ./utils/build_ios_libs.sh -p MYBSSL        # prefix BoringSSL symbols with MYBSSL
$ ./utils/build_ios_libs.sh -p P2P 12.0      # ... and target iOS 12.0
```

### `build_android_libs.sh`

Builds Android static libraries for project dependencies.

- **Usage**: `build_android_libs.sh [options] [android-platform]`
- **Tip**: Run with `--help` to see all available options.
- **Features**:
  - Builds for multiple ABIs: `arm64-v8a`, `armeabi-v7a`, `x86_64`.
  - Default API Level: `31` (Android 12).
  - Requires Android NDK ≥ r27d, located via `ANDROID_NDK_HOME`.
  - Components built: `boringssl`, `libevent`, `libuv`, `libjuice`, `lsquic`.

### `update_deps.py`

Updates all dependencies under `third_party/` to the latest release tag, then syncs the recorded versions in [third_party/README.md](third_party/README.md). `websocketpp` follows the `develop` branch instead.

- **Usage**: `update_deps.py [options]`
- **Tip**: Run with `--help` to see all available options. Use `--dry-run` to list the targets without changing anything.
