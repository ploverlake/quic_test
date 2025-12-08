#!/bin/bash
set -euo pipefail
PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"
BUILD_DIR="$PROJECT_ROOT_DIR/build/example"

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }

clean=0
while getopts ":c" opt; do
  case "$opt" in
    c) clean=1 ;;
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
cmake -G Ninja -S "$PROJECT_ROOT_DIR" -B "$BUILD_DIR" \
  -Wno-dev \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DBUILD_IOS_LIBS=OFF \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCUSTOM_BORINGSSL_PREFIX=P2P_TEST \
  -DCUSTOM_BORINGSSL_PREFIX_SYMBOLS="${PROG_DIR}/boringssl_symbols.txt"
echo ""

cmake --build "$BUILD_DIR"

green_echo "Done. Artifacts in $BUILD_DIR"
