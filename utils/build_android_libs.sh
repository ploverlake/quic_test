#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROG_NAME="$(basename "$0")"

PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"
BUILD_ROOT="$PROJECT_ROOT_DIR/build/android"
BUILD_OUT="$BUILD_ROOT/output"
BUILD_INTERMEDIATES="$BUILD_ROOT/intermediates"
BUILD_OUT_INCLUDE="$BUILD_OUT/include"
BUILD_OUT_LIBS="$BUILD_OUT/libs"

MIN_ANDROID_API_LEVEL=31
BUILD_ABIS=(
  "arm64-v8a"
  "armeabi-v7a"
  "x86_64"
)

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }
yellow_echo() { printf "\033[33m%s\033[0m\n" "$1"; }
red_echo() { printf "\033[31m%s\033[0m\n" "$1"; }

usage() {
  echo "Usage: $PROG_NAME [options] [android-platform]"
  echo "Options:"
  echo "  -v, --verbose    Enable verbose output"
  echo "  -s, --strip      Strip output libraries"
  echo "  -d, --debug      Build in Debug mode (default is Release)"
  echo "  -h, --help       Show this help message"
  echo ""
  echo "Arguments:"
  echo -n "  android-platform Optional. "
  echo "e.g., android-31 (default: android-${MIN_ANDROID_API_LEVEL})"
}

verbose=0
strip_libs=0
build_type="Release"
custom_android_platform="android-${MIN_ANDROID_API_LEVEL}"
while [[ $# -gt 0 ]]; do
  case "$1" in
    -h | --help)
      usage
      exit 0
      ;;
    -v | --verbose)
      verbose=1
      ;;
    -s | --strip)
      strip_libs=1
      ;;
    -d | --debug)
      build_type="Debug"
      ;;
    -*)
      yellow_echo "Warning: Ignoring unknown option: $1"
      ;;
    *)
      custom_android_platform="$1"
      ;;
  esac
  shift
done

if [[ ! -d "${ANDROID_NDK_HOME:-}" ]]; then
  red_echo "Error: ANDROID_NDK_HOME is not set."
  red_echo "Please set ANDROID_NDK_HOME to your Android NDK installation."
  exit 1
fi

android_cmake_toolchain="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake"
if [[ ! -f "$android_cmake_toolchain" ]]; then
  red_echo "Error: Android toolchain not found at '$android_cmake_toolchain'"
  exit 1
fi

if ! command -v cmake >/dev/null 2>&1; then
  red_echo "Error: cmake not found, please install it first"
  exit 1
fi

has_ninja="false"
if command -v ninja >/dev/null 2>&1; then
  has_ninja="true"
fi

if [[ "$build_type" == "Debug" ]] && [[ "$strip_libs" -eq 1 ]]; then
  yellow_echo "Warning: Strip disabled because Debug build is enabled."
  strip_libs=0
fi

# Validate format (android-XX) and minimum version
if [[ "$custom_android_platform" =~ ^android-([0-9]+)$ ]]; then
  version="${BASH_REMATCH[1]}"
  if [[ "$version" -lt "$MIN_ANDROID_API_LEVEL" ]]; then
    msg="Warning: Android platform version '$version' is lower than"
    msg="$msg ${MIN_ANDROID_API_LEVEL}."
    msg="$msg Defaulting to android-${MIN_ANDROID_API_LEVEL}."
    yellow_echo "$msg"
    custom_android_platform="android-${MIN_ANDROID_API_LEVEL}"
  fi
else
  msg="Warning: Invalid Android platform format '$custom_android_platform'."
  msg="$msg Expected 'android-XX'."
  msg="$msg Defaulting to android-${MIN_ANDROID_API_LEVEL}."
  yellow_echo "$msg"
  custom_android_platform="android-${MIN_ANDROID_API_LEVEL}"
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
if [[ ! -x "$STRIP_TOOL" ]]; then
  yellow_echo "Warning: llvm-strip not found at '$LLVM_PREBUILT'"
fi

# Check if CMake version is 4.0 or greater
is_cmake_v4_or_greater=0
cmake_warning_suppression_arg=()
cmake_version_output="$(cmake --version | head -n1)"
if [[ "$cmake_version_output" =~ version\ ([0-9]+)\.([0-9]+) ]]; then
  cmake_major_version="${BASH_REMATCH[1]}"
  cmake_minor_version="${BASH_REMATCH[2]}"
  if [[ "$cmake_major_version" -ge 4 ]]; then
    is_cmake_v4_or_greater=1
    if [[ "$cmake_major_version" -gt 4 || "$cmake_minor_version" -ge 4 ]]; then
      cmake_warning_suppression_arg=(-Wno-author)
    else
      cmake_warning_suppression_arg=(-Wno-dev)
    fi
  fi
fi

green_echo "Build Android Libs ..."
green_echo "PROJECT_ROOT_DIR: $PROJECT_ROOT_DIR"
green_echo "ANDROID_NDK_HOME: $ANDROID_NDK_HOME"
green_echo "ANDROID_PLATFORM: $custom_android_platform"
green_echo "BUILD_OUT: $BUILD_OUT"

rm -rf "$BUILD_ROOT"
mkdir -p "$BUILD_OUT"

build_arch() {
  local abi="$1"
  local build_dir="$BUILD_INTERMEDIATES/$abi"

  local cmake_config_args=()
  if [[ "$is_cmake_v4_or_greater" -eq 1 ]]; then
    cmake_config_args+=(
      "${cmake_warning_suppression_arg[@]}"
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5
    )
  fi

  if [[ "$has_ninja" == "true" ]]; then
    cmake_config_args+=(-G Ninja)
  fi

  cmake_config_args+=(
    -S "$PROJECT_ROOT_DIR"
    -B "$build_dir"
    -DCMAKE_TOOLCHAIN_FILE="$android_cmake_toolchain"
    -DANDROID_PLATFORM="$custom_android_platform"
    -DANDROID_ABI="$abi"
    -DCMAKE_BUILD_TYPE="$build_type"
    -DBUILD_ANDROID_LIBS=ON
  )

  echo ""
  green_echo "Build arch '$abi' (API '$custom_android_platform') ..."
  green_echo "cmake ${cmake_config_args[*]}"
  cmake "${cmake_config_args[@]}"

  echo ""
  local targets=(
    crypto ssl
    juice
    lsquic
    event_core_static event_extra_static event_pthreads_static
    uv_a
  )

  local cmake_build_args=(--parallel 8)
  if [[ "$verbose" -eq 1 ]]; then
    cmake_build_args+=(--verbose)
  fi
  cmake --build "$build_dir" "${cmake_build_args[@]}" --target "${targets[@]}"

  # Copy libs
  local out_lib_dir="$BUILD_OUT_LIBS/$abi"
  mkdir -p "$out_lib_dir"

  # Path aliases for readability
  local boringssl_dir="$build_dir/third_party/boringssl"
  local juice_dir="$build_dir/third_party/libjuice"
  local lsquic_dir="$build_dir/third_party/lsquic/src/liblsquic"
  local event_dir="$build_dir/third_party/libevent"
  local uv_dir="$build_dir/third_party/libuv"

  # boringssl
  cp "$boringssl_dir/libcrypto.a" "$out_lib_dir/"
  cp "$boringssl_dir/libssl.a" "$out_lib_dir/"

  # libjuice
  cp "$juice_dir/libjuice.a" "$out_lib_dir/"

  # lsquic
  cp "$lsquic_dir/liblsquic.a" "$out_lib_dir/"

  # libevent
  cp "$event_dir/lib/libevent_core.a" "$out_lib_dir/"
  cp "$event_dir/lib/libevent_extra.a" "$out_lib_dir/"
  cp "$event_dir/lib/libevent_pthreads.a" "$out_lib_dir/"

  # libuv
  cp "$uv_dir/libuv.a" "$out_lib_dir/"

  # Strip libs
  if [[ "$strip_libs" -eq 1 ]] && [[ -x "$STRIP_TOOL" ]]; then
    # Use -g (same as --strip-debug) to keep symbols needed for linking
    for lib in "$out_lib_dir"/*.a; do
      green_echo "Stripping $lib ..."
      if ! "$STRIP_TOOL" -g "$lib"; then
        yellow_echo "Warning: strip failed for '$lib'"
      fi
    done
  fi

  # Copy libevent generated headers (event-config.h) which are arch-specific
  # Scheme A: Separate directories per ABI under include/libevent
  local libevent_abi_inc="$BUILD_OUT_INCLUDE/libevent/$abi/event2"
  mkdir -p "$libevent_abi_inc"
  local event_config="$event_dir/include/event2/event-config.h"
  if [[ -f "$event_config" ]]; then
    cp "$event_config" "$libevent_abi_inc/"
  else
    yellow_echo "Warning: event-config.h not found at '$event_config'"
  fi
}

for abi in "${BUILD_ABIS[@]+"${BUILD_ABIS[@]}"}"; do
  build_arch "$abi"
done

echo ""
THIRD_PARTY_DIR="$PROJECT_ROOT_DIR/third_party"

# boringssl
green_echo "Copy boringssl headers ..."
mkdir -p "$BUILD_OUT_INCLUDE/boringssl"
cp -r "$THIRD_PARTY_DIR/boringssl/include/"* "$BUILD_OUT_INCLUDE/boringssl/"

# libjuice
green_echo "Copy libjuice headers ..."
mkdir -p "$BUILD_OUT_INCLUDE/libjuice"
cp -r "$THIRD_PARTY_DIR/libjuice/include/"* "$BUILD_OUT_INCLUDE/libjuice/"

# lsquic
green_echo "Copy lsquic headers ..."
mkdir -p "$BUILD_OUT_INCLUDE/lsquic"
cp -r "$THIRD_PARTY_DIR/lsquic/include/"* "$BUILD_OUT_INCLUDE/lsquic/"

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

echo ""
green_echo "Done. Artifacts in $BUILD_OUT"
