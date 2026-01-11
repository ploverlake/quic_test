#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"

BUILD_ROOT="$PROJECT_ROOT_DIR/build/android"
BUILD_OUT="$BUILD_ROOT/output"
BUILD_INTERMEDIATES="$BUILD_ROOT/intermediates"
BUILD_OUT_INCLUDE="$BUILD_OUT/include"
BUILD_OUT_LIBS="$BUILD_OUT/libs"

# Default to android-31, can be overridden by the first argument
MIN_ANDROID_API_LEVEL=31

# List of ABIs to build
BUILD_ABIS=(
  "arm64-v8a"
  "armeabi-v7a"
  "x86_64"
  "x86"
)

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }
yellow_echo() { printf "\033[33m%s\033[0m\n" "$1"; }
red_echo() { printf "\033[31m%s\033[0m\n" "$1"; }

if [[ ! -d "${ANDROID_NDK_HOME:-}" ]]; then
  red_echo "Error: ANDROID_NDK_HOME is not set."
  red_echo "Please set ANDROID_NDK_HOME to your Android NDK installation."
  exit 1
fi

# Validate format (android-XX) and minimum version
input_platform=${1:-android-${MIN_ANDROID_API_LEVEL}}
if [[ "$input_platform" =~ ^android-([0-9]+)$ ]]; then
  version="${BASH_REMATCH[1]}"
  if [[ "$version" -lt "$MIN_ANDROID_API_LEVEL" ]]; then
    msg="Warning: Android platform version '$version' is lower than"
    msg="$msg ${MIN_ANDROID_API_LEVEL}."
    msg="$msg Defaulting to android-${MIN_ANDROID_API_LEVEL}."
    yellow_echo "$msg"
    CUSTOM_ANDROID_PLATFORM="android-${MIN_ANDROID_API_LEVEL}"
  else
    CUSTOM_ANDROID_PLATFORM="$input_platform"
  fi
else
  msg="Warning: Invalid Android platform format '$input_platform'."
  msg="$msg Expected 'android-XX'."
  msg="$msg Defaulting to android-${MIN_ANDROID_API_LEVEL}."
  yellow_echo "$msg"
  CUSTOM_ANDROID_PLATFORM="android-${MIN_ANDROID_API_LEVEL}"
fi

# Detect llvm-strip
HOST_TAG="linux-x86_64"
if [[ "$(uname -s)" == "Darwin" ]]; then
  HOST_TAG="darwin-x86_64"
fi
LLVM_PREBUILT="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt"
STRIP_TOOL="$LLVM_PREBUILT/$HOST_TAG/bin/llvm-strip"

if [[ ! -x "$STRIP_TOOL" ]]; then
  STRIP_TOOL=$(find "$LLVM_PREBUILT" -name llvm-strip 2>/dev/null | head -n 1)
fi

# Check if CMake version is 4.0 or greater
is_cmake_v4_or_greater=0
cmake_version_output=$(cmake --version | head -n 1)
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
green_echo "BUILD_OUT: $BUILD_OUT"

rm -rf "$BUILD_ROOT"
mkdir -p "$BUILD_OUT"

build_arch() {
  local abi="$1"
  local build_dir="$BUILD_INTERMEDIATES/$abi"
  local toolchain="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake"

  local cmake_args=(
    -G Ninja
    -S "$PROJECT_ROOT_DIR"
    -B "$build_dir"
    -DBUILD_ANDROID_LIBS=ON
    -DCMAKE_TOOLCHAIN_FILE="$toolchain"
    -DANDROID_ABI="$abi"
    -DANDROID_PLATFORM="$CUSTOM_ANDROID_PLATFORM"
    -DCMAKE_BUILD_TYPE=Release
  )

  if [[ "$is_cmake_v4_or_greater" -eq 1 ]]; then
    cmake_args+=(
      -Wno-dev
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5
    )
  fi

  echo ""
  green_echo "Build arch '$abi' (API '$CUSTOM_ANDROID_PLATFORM') ..."
  cmake "${cmake_args[@]}"

  echo ""
  local targets=(
    crypto ssl
    event_core_static event_extra_static event_pthreads_static
    uv_a
    juice
    lsquic
  )
  cmake --build "$build_dir" --target "${targets[@]}"

  # Copy libs
  local out_lib_dir="$BUILD_OUT_LIBS/$abi"
  mkdir -p "$out_lib_dir"

  # Path aliases for readability
  local bssl_dir="$build_dir/third_party/boringssl"
  local event_dir="$build_dir/third_party/libevent"
  local uv_dir="$build_dir/third_party/libuv"
  local juice_dir="$build_dir/third_party/libjuice"
  local lsquic_dir="$build_dir/third_party/lsquic/src/liblsquic"

  # boringssl
  cp "$bssl_dir/libcrypto.a" "$out_lib_dir/"
  cp "$bssl_dir/libssl.a" "$out_lib_dir/"

  # libevent
  cp "$event_dir/lib/libevent_core.a" "$out_lib_dir/"
  cp "$event_dir/lib/libevent_extra.a" "$out_lib_dir/"
  cp "$event_dir/lib/libevent_pthreads.a" "$out_lib_dir/"

  # libuv
  cp "$uv_dir/libuv.a" "$out_lib_dir/"

  # libjuice
  cp "$juice_dir/libjuice.a" "$out_lib_dir/"

  # lsquic
  cp "$lsquic_dir/liblsquic.a" "$out_lib_dir/"

  # Strip libs
  # if [[ -x "$STRIP_TOOL" ]]; then
  #   # Use -g (same as --strip-debug) to keep symbols needed for linking
  #   for lib in "$out_lib_dir"/*.a; do
  #     green_echo "Stripping $lib"
  #     "$STRIP_TOOL" -g "$lib"
  #   done
  # fi

  # Copy libevent generated headers (event-config.h) which are arch-specific
  # Scheme A: Separate directories per ABI under include/libevent
  local libevent_abi_inc="$BUILD_OUT_INCLUDE/libevent/$abi/event2"
  mkdir -p "$libevent_abi_inc"
  local event_config="$event_dir/include/event2/event-config.h"
  if [[ -d "$libevent_abi_inc" ]] && [[ -f "$event_config" ]]; then
    cp "$event_config" "$libevent_abi_inc/"
  fi
}

for abi in "${BUILD_ABIS[@]}"; do
  build_arch "$abi"
done

echo ""
THIRD_PARTY_DIR="$PROJECT_ROOT_DIR/third_party"

# boringssl
green_echo "Copy boringssl headers ..."
mkdir -p "$BUILD_OUT_INCLUDE/boringssl"
cp -r "$THIRD_PARTY_DIR/boringssl/include/"* "$BUILD_OUT_INCLUDE/boringssl/"

# libevent
green_echo "Copy libevent headers ..."
mkdir -p "$BUILD_OUT_INCLUDE/libevent"
cp -r "$THIRD_PARTY_DIR/libevent/include/"* "$BUILD_OUT_INCLUDE/libevent/"
# Remove non-header files (e.g., include.am)
find "$BUILD_OUT_INCLUDE/libevent" -type f ! -name "*.h" -delete

# libuv
green_echo "Copy libuv headers ..."
mkdir -p "$BUILD_OUT_INCLUDE/libuv"
cp -r "$THIRD_PARTY_DIR/libuv/include/"* "$BUILD_OUT_INCLUDE/libuv/"

# libjuice
green_echo "Copy libjuice headers ..."
mkdir -p "$BUILD_OUT_INCLUDE/libjuice"
cp -r "$THIRD_PARTY_DIR/libjuice/include/"* "$BUILD_OUT_INCLUDE/libjuice/"

# lsquic
green_echo "Copy lsquic headers ..."
mkdir -p "$BUILD_OUT_INCLUDE/lsquic"
cp -r "$THIRD_PARTY_DIR/lsquic/include/"* "$BUILD_OUT_INCLUDE/lsquic/"

echo ""
green_echo "Done. Artifacts in $BUILD_OUT"
