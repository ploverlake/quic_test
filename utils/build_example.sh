#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"
BUILD_DIR="$PROJECT_ROOT_DIR/build/example"

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }

clean=0
no_prefix=0
build_type="Debug"
while getopts ":cnr" opt; do
  case "$opt" in
    c) clean=1 ;;
    n) no_prefix=1 ;;
    r) build_type="Release" ;;
    *) ;;
  esac
done

green_echo "Build example ..."
green_echo "PROJECT_ROOT_DIR: $PROJECT_ROOT_DIR"
green_echo "BUILD_DIR: $BUILD_DIR"

cd "$PROJECT_ROOT_DIR"

if [[ "$clean" -eq 1 ]]; then
  green_echo "Clean Build Dir ..."
  rm -rf "$BUILD_DIR"
fi
mkdir -p "$BUILD_DIR"

is_cmake_v4_or_greater=0
cmake_version_output=$(cmake --version | head -n1)
if [[ "$cmake_version_output" =~ version\ ([0-9]+)\. ]]; then
  cmake_major_version="${BASH_REMATCH[1]}"
  if [[ "$cmake_major_version" -ge 4 ]]; then
    is_cmake_v4_or_greater=1
  fi
fi

cmake_args=(
  -G Ninja
  -S "$PROJECT_ROOT_DIR"
  -B "$BUILD_DIR"
  -Wno-dev
  -DCMAKE_BUILD_TYPE="$build_type"
  -DCUSTOM_CONFIG_ROOT="$PROJECT_ROOT_DIR/config"
)

if [[ "$is_cmake_v4_or_greater" -eq 1 ]]; then
  cmake_args+=(
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5
  )
fi

if [[ "$no_prefix" -eq 0 ]]; then
  cmake_args+=(
    -DCUSTOM_BORINGSSL_PREFIX=P2P_TEST
    -DCUSTOM_BORINGSSL_PREFIX_SYMBOLS="$PROG_DIR/boringssl_symbols.txt"
  )
fi

echo ""
cmake "${cmake_args[@]}"
echo ""

targets=(
  all
  echo_server
  echo_client
  http_server
  http_client
)
cmake --build "$BUILD_DIR" --target "${targets[@]}"

echo ""
green_echo "Done. Artifacts in $BUILD_DIR"
