#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROG_NAME="$(basename "$0")"

PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"
BUILD_DIR="$PROJECT_ROOT_DIR/build/example"

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }
yellow_echo() { printf "\033[33m%s\033[0m\n" "$1"; }
red_echo() { printf "\033[31m%s\033[0m\n" "$1"; }

usage() {
  echo "Usage: $PROG_NAME [options]"
  echo "Options:"
  echo "  -c, --clean        Clean build directory before building"
  echo "  -n, --no-prefix    Do not use custom BoringSSL prefix"
  echo "  -r, --release      Build in Release mode (default is Debug)"
  echo "  -v, --verbose      Enable verbose output"
  echo "  -h, --help         Show this help message"
}

clean=0
no_prefix=0
verbose=0
build_type="Debug"
while [[ $# -gt 0 ]]; do
  case "$1" in
    -h | --help)
      usage
      exit 0
      ;;
    -c | --clean)
      clean=1
      ;;
    -n | --no-prefix)
      no_prefix=1
      ;;
    -r | --release)
      build_type="Release"
      ;;
    -v | --verbose)
      verbose=1
      ;;
    *)
      yellow_echo "Warning: Ignoring unknown option: $1"
      ;;
  esac
  shift
done

if ! command -v cmake >/dev/null 2>&1; then
  red_echo "Error: cmake not found, please install it first"
  exit 1
fi

green_echo "Build example ..."
green_echo "PROJECT_ROOT_DIR: $PROJECT_ROOT_DIR"
green_echo "BUILD_DIR: $BUILD_DIR"

cd "$PROJECT_ROOT_DIR"

if [[ "$clean" -eq 1 ]]; then
  green_echo "Clean Build Dir ..."
  rm -rf "$BUILD_DIR"
fi
mkdir -p "$BUILD_DIR"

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

cmake_config_args=()
if [[ "$is_cmake_v4_or_greater" -eq 1 ]]; then
  cmake_config_args+=(
    "${cmake_warning_suppression_arg[@]}"
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5
  )
fi

if command -v ninja >/dev/null 2>&1; then
  cmake_config_args+=(-G Ninja)
fi

cmake_config_args+=(
  -S "$PROJECT_ROOT_DIR"
  -B "$BUILD_DIR"
  -DCMAKE_BUILD_TYPE="$build_type"
  -DCUSTOM_CONFIG_ROOT="$PROJECT_ROOT_DIR/config"
)

if [[ "$no_prefix" -eq 0 ]]; then
  prefix_symbols_file="$PROG_DIR/boringssl_symbols.txt"
  if [[ -f "$prefix_symbols_file" ]]; then
    cmake_config_args+=(
      -DCUSTOM_BORINGSSL_PREFIX=P2P_TEST
      -DCUSTOM_BORINGSSL_PREFIX_SYMBOLS="$prefix_symbols_file"
    )
  else
    yellow_echo "Warning: symbol file not found: '$prefix_symbols_file'"
    yellow_echo "Warning: building without custom BoringSSL prefix"
    cmake_config_args+=(
      -UCUSTOM_BORINGSSL_PREFIX
      -UCUSTOM_BORINGSSL_PREFIX_SYMBOLS
    )
  fi
else
  cmake_config_args+=(
    -UCUSTOM_BORINGSSL_PREFIX
    -UCUSTOM_BORINGSSL_PREFIX_SYMBOLS
  )
fi

echo ""
green_echo "cmake ${cmake_config_args[*]}"
cmake "${cmake_config_args[@]}"
echo ""

targets=(
  all
  echo_server
  echo_client
  http_server
  http_client
)

cmake_build_args=(--parallel 8)
if [[ "$verbose" -eq 1 ]]; then
  cmake_build_args+=(--verbose)
fi
cmake --build "$BUILD_DIR" "${cmake_build_args[@]}" --target "${targets[@]}"

echo ""
green_echo "Done. Artifacts in $BUILD_DIR"
