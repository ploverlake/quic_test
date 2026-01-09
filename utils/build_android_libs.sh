#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"
BUILD_ROOT_DIR="$PROJECT_ROOT_DIR/build/android"
BUILD_INTERMEDIATES_DIR="$BUILD_ROOT_DIR/intermediates"
BUILD_OUT_DIR="$BUILD_ROOT_DIR/output"
BUILD_OUT_INC_ROOT="$BUILD_OUT_DIR/include"

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }
yellow_echo() { printf "\033[33m%s\033[0m\n" "$1"; }
red_echo() { printf "\033[31m%s\033[0m\n" "$1"; }

if [[ ! -d "${ANDROID_NDK_HOME:-}" ]]; then
  red_echo "Error: ANDROID_NDK_HOME is not set."
  red_echo "Please set ANDROID_NDK_HOME to your Android NDK installation."
  exit 1
fi

# Default to android-31, can be overridden by the first argument
MIN_ANDROID_API_LEVEL=31
input_platform=${1:-android-${MIN_ANDROID_API_LEVEL}}

# Validate format (android-XX) and minimum version
if [[ "$input_platform" =~ ^android-([0-9]+)$ ]]; then
  version="${BASH_REMATCH[1]}"
  if [[ "$version" -lt "$MIN_ANDROID_API_LEVEL" ]]; then
    yellow_echo "Warning: Android platform version '$version' is lower than ${MIN_ANDROID_API_LEVEL}. Defaulting to android-${MIN_ANDROID_API_LEVEL}."
    CUSTOM_ANDROID_PLATFORM="android-${MIN_ANDROID_API_LEVEL}"
  else
    CUSTOM_ANDROID_PLATFORM="$input_platform"
  fi
else
  yellow_echo "Warning: Invalid Android platform format '$input_platform'. Expected 'android-XX'. Defaulting to android-${MIN_ANDROID_API_LEVEL}."
  CUSTOM_ANDROID_PLATFORM="android-${MIN_ANDROID_API_LEVEL}"
fi

# Detect llvm-strip
HOST_TAG="linux-x86_64"
if [[ "$(uname -s)" == "Darwin" ]]; then
  HOST_TAG="darwin-x86_64"
fi
STRIP_TOOL="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/$HOST_TAG/bin/llvm-strip"
if [[ ! -x "$STRIP_TOOL" ]]; then
  STRIP_TOOL=$(find "$ANDROID_NDK_HOME/toolchains/llvm/prebuilt" -name llvm-strip -type f 2>/dev/null | head -n 1)
fi

# Check if CMake version is 4.0 or greater
is_cmake_v4_or_greater=0
cmake_version_output=$(cmake --version | head -n1)
if [[ "$cmake_version_output" =~ version\ ([0-9]+)\. ]]; then
  cmake_major_version="${BASH_REMATCH[1]}"
  if [[ "$cmake_major_version" -ge 4 ]]; then
    is_cmake_v4_or_greater=1
  fi
fi

green_echo "Build Android Libs ..."
green_echo "PROJECT_ROOT_DIR: $PROJECT_ROOT_DIR"
green_echo "ANDROID_NDK_HOME: $ANDROID_NDK_HOME"
green_echo "ANDROID_PLATFORM: $CUSTOM_ANDROID_PLATFORM"
green_echo "BUILD_OUT_DIR: $BUILD_OUT_DIR"
if [[ -x "$STRIP_TOOL" ]]; then
  green_echo "STRIP_TOOL: $STRIP_TOOL"
fi

rm -rf "$BUILD_ROOT_DIR"
mkdir -p "$BUILD_INTERMEDIATES_DIR" "$BUILD_OUT_DIR" "$BUILD_OUT_INC_ROOT"

build_arch() {
  local abi="$1"
  local build_dir="$BUILD_INTERMEDIATES_DIR/$abi"

  local cmake_args=(
    -G Ninja
    -S "$PROJECT_ROOT_DIR"
    -B "$build_dir"
    -Wno-dev
    -DBUILD_ANDROID_LIBS=ON
    -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake"
    -DANDROID_ABI="$abi"
    -DANDROID_PLATFORM="$CUSTOM_ANDROID_PLATFORM"
    -DCMAKE_BUILD_TYPE=Release
  )

  if [[ "$is_cmake_v4_or_greater" -eq 1 ]]; then
    cmake_args+=(
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5
    )
  fi

  echo ""
  green_echo "Configure $abi (API $CUSTOM_ANDROID_PLATFORM) ..."
  cmake "${cmake_args[@]}"

  echo ""
  green_echo "Build $abi ..."
  local targets=(
    ssl crypto
    event_core_static event_extra_static event_pthreads_static
    uv_a
    juice
    lsquic
  )
  cmake --build "$build_dir" --target "${targets[@]}"

  # Copy libs
  local out_lib_dir="$BUILD_OUT_DIR/libs/$abi"
  mkdir -p "$out_lib_dir"

  # BoringSSL
  cp "$build_dir/third_party/boringssl/libssl.a" "$out_lib_dir/"
  cp "$build_dir/third_party/boringssl/libcrypto.a" "$out_lib_dir/"

  # Libevent
  cp "$build_dir/third_party/libevent/lib/libevent_core.a" "$out_lib_dir/"
  cp "$build_dir/third_party/libevent/lib/libevent_extra.a" "$out_lib_dir/"
  cp "$build_dir/third_party/libevent/lib/libevent_pthreads.a" "$out_lib_dir/"

  # Libuv
  cp "$build_dir/third_party/libuv/libuv.a" "$out_lib_dir/"

  # Libjuice
  cp "$build_dir/third_party/libjuice/libjuice.a" "$out_lib_dir/"

  # Lsquic
  cp "$build_dir/third_party/lsquic/src/liblsquic/liblsquic.a" "$out_lib_dir/"

  # Strip libs
  # if [[ -x "$STRIP_TOOL" ]]; then
  #   # Use -g (same as --strip-debug) to keep symbols needed for linking
  #   for lib in "$out_lib_dir"/*.a; do
  #     green_echo "Stripping $lib"
  #     "$STRIP_TOOL" -g "$lib"
  #   done
  # fi

  # Copy Libevent generated headers (event-config.h) which are arch-specific
  # Scheme A: Separate directories per ABI under include/libevent
  local libevent_abi_inc="$BUILD_OUT_INC_ROOT/libevent/$abi/event2"
  mkdir -p "$libevent_abi_inc"
  if [[ -f "$build_dir/third_party/libevent/include/event2/event-config.h" ]]; then
    cp "$build_dir/third_party/libevent/include/event2/event-config.h" "$libevent_abi_inc/"
  fi
}

BUILD_ABIS=(
  "arm64-v8a"
  "armeabi-v7a"
  "x86_64"
  # "x86"
)
for abi in "${BUILD_ABIS[@]}"; do
  build_arch "$abi"
done

echo ""
green_echo "Copy headers ..."

# BoringSSL
mkdir -p "$BUILD_OUT_INC_ROOT/boringssl"
cp -r "$PROJECT_ROOT_DIR/third_party/boringssl/include/"* "$BUILD_OUT_INC_ROOT/boringssl/"

# Libevent
# Note: event-config.h is NOT copied here, it's in include/libevent/<abi>/event2/
mkdir -p "$BUILD_OUT_INC_ROOT/libevent"
cp -r "$PROJECT_ROOT_DIR/third_party/libevent/include/"* "$BUILD_OUT_INC_ROOT/libevent/"
# Remove non-header files (e.g., include.am)
find "$BUILD_OUT_INC_ROOT/libevent" -type f ! -name "*.h" -delete

# Libuv
mkdir -p "$BUILD_OUT_INC_ROOT/libuv"
cp -r "$PROJECT_ROOT_DIR/third_party/libuv/include/"* "$BUILD_OUT_INC_ROOT/libuv/"

# Libjuice
mkdir -p "$BUILD_OUT_INC_ROOT/libjuice"
cp -r "$PROJECT_ROOT_DIR/third_party/libjuice/include/"* "$BUILD_OUT_INC_ROOT/libjuice/"

# Lsquic
mkdir -p "$BUILD_OUT_INC_ROOT/lsquic"
cp -r "$PROJECT_ROOT_DIR/third_party/lsquic/include/"* "$BUILD_OUT_INC_ROOT/lsquic/"

green_echo "Done. Artifacts in $BUILD_OUT_DIR"
