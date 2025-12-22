#!/bin/bash
set -euo pipefail
PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"
BUILD_DIR="$PROJECT_ROOT_DIR/build/example"

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }

clean=0
no_prefix=0
while getopts ":cn" opt; do
  case "$opt" in
    c) clean=1 ;;
    n) no_prefix=1 ;;
    *) ;;
  esac
done

green_echo "Build example ..."
green_echo "PROJECT_ROOT_DIR: $PROJECT_ROOT_DIR"
green_echo "BUILD_DIR: $BUILD_DIR"

cd "$PROJECT_ROOT_DIR"

if [ "$clean" -eq 1 ]; then
  green_echo "Clean Build Dir ..."
  rm -rf "$BUILD_DIR"
fi

mkdir -p "$BUILD_DIR"
CMAKE_ARGS=(
  -G Ninja
  -S "$PROJECT_ROOT_DIR"
  -B "$BUILD_DIR"
  -Wno-dev
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5
  -DCMAKE_BUILD_TYPE=Debug
  -DCUSTOM_CONFIG_ROOT="$PROJECT_ROOT_DIR/config"
)

if [ "$no_prefix" -eq 0 ]; then
  CMAKE_ARGS+=(
    -DCUSTOM_BORINGSSL_PREFIX=P2P_TEST
    -DCUSTOM_BORINGSSL_PREFIX_SYMBOLS="$PROG_DIR/boringssl_symbols.txt"
  )
fi

cmake "${CMAKE_ARGS[@]}"
echo ""

cmake --build "$BUILD_DIR"

green_echo "Done. Artifacts in $BUILD_DIR"
