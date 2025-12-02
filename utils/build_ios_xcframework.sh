#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"
BUILD_ROOT_DIR="$PROJECT_ROOT_DIR/build/ios"
BUILD_INTERMEDIATES_DIR="$BUILD_ROOT_DIR/intermediates"
BUILD_OUT_DIR="$BUILD_ROOT_DIR/xcframework"
IPHONESIMULATOR_UNIVERSAL_DIR="$BUILD_INTERMEDIATES_DIR/iphonesimulator-universal"

green() { printf "\033[32m%s\033[0m\n" "$1"; }

green "Build iOS XCFramework"
green "PROJECT_ROOT_DIR: $PROJECT_ROOT_DIR"
green "BUILD_ROOT_DIR: $BUILD_ROOT_DIR"
green "BUILD_INTERMEDIATES_DIR: $BUILD_INTERMEDIATES_DIR"
green "BUILD_OUT_DIR: $BUILD_OUT_DIR"
echo ""

cd "$PROJECT_ROOT_DIR"
rm -rf "$BUILD_ROOT_DIR"
mkdir -p "$BUILD_INTERMEDIATES_DIR" "$BUILD_OUT_DIR" "$IPHONESIMULATOR_UNIVERSAL_DIR"

build_arch() {
  local name="$1"
  local sdk="$2"
  local arch="$3"

  green "Configure $name ..."
  cmake -G Ninja -S "$PROJECT_ROOT_DIR" -B "$BUILD_INTERMEDIATES_DIR/$name" \
    -DBUILD_IOS_STATIC=ON \
    -DCMAKE_OSX_SYSROOT="$sdk" \
    -DCMAKE_OSX_ARCHITECTURES="$arch" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="11.0" \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_BUILD_TYPE=Release
  echo ""

  green "Build $name ..."
  cmake --build "$BUILD_INTERMEDIATES_DIR/$name" -j 8 --target ssl crypto juice uv_a lsquic
  echo ""
}

merge_static_libs() {
  local out="$1"
  shift
  libtool -static -o "$out" "$@"
}

make_universal() {
  local out="$1"
  shift
  lipo -output "$out" -create "$@"
}

create_xcframework() {
  local out="$1"
  local ios_lib="$2"
  local sim_lib="$3"
  local headers="$4"
  xcodebuild -create-xcframework \
    -library "$ios_lib" -headers "$headers" \
    -library "$sim_lib" -headers "$headers" \
    -output "$out"
}

strip_static_lib() {
  local lib="$1"
  if [ -f "$lib" ]; then
    green "Strip $lib"
    xcrun strip -S -x "$lib" >/dev/null 2>&1 || true
  fi
}

LIBSSL_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/boringssl/libssl.a"
LIBSSL_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/boringssl/libssl.a"
LIBSSL_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/boringssl/libssl.a"

LIBCRYPTO_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/boringssl/libcrypto.a"
LIBCRYPTO_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/boringssl/libcrypto.a"
LIBCRYPTO_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/boringssl/libcrypto.a"

LIBBORINGSSL_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/boringssl/libboringssl.a"
LIBBORINGSSL_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/boringssl/libboringssl.a"
LIBBORINGSSL_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/boringssl/libboringssl.a"

LIBJUICE_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/libjuice/libjuice.a"
LIBJUICE_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/libjuice/libjuice.a"
LIBJUICE_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/libjuice/libjuice.a"

LIBUV_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/libuv/libuv.a"
LIBUV_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/libuv/libuv.a"
LIBUV_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/libuv/libuv.a"

LIBLSQUIC_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/lsquic/src/liblsquic/liblsquic.a"
LIBLSQUIC_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/lsquic/src/liblsquic/liblsquic.a"
LIBLSQUIC_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/lsquic/src/liblsquic/liblsquic.a"

LIBBORINGSSL_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/libboringssl.a"
LIBJUICE_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/libjuice.a"
LIBUV_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/libuv.a"
LIBLSQUIC_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/liblsquic.a"

build_arch "iphoneos-arm64" "iphoneos" "arm64"
build_arch "iphonesimulator-arm64" "iphonesimulator" "arm64"
build_arch "iphonesimulator-x86_64" "iphonesimulator" "x86_64"

merge_static_libs "$LIBBORINGSSL_IPHONEOS" "$LIBSSL_IPHONEOS" "$LIBCRYPTO_IPHONEOS"
merge_static_libs "$LIBBORINGSSL_IPHONESIMULATOR_ARM64" "$LIBSSL_IPHONESIMULATOR_ARM64" "$LIBCRYPTO_IPHONESIMULATOR_ARM64"
merge_static_libs "$LIBBORINGSSL_IPHONESIMULATOR_X86_64" "$LIBSSL_IPHONESIMULATOR_X86_64" "$LIBCRYPTO_IPHONESIMULATOR_X86_64"

make_universal "$LIBBORINGSSL_IPHONESIMULATOR_UNIVERSAL" "$LIBBORINGSSL_IPHONESIMULATOR_ARM64" "$LIBBORINGSSL_IPHONESIMULATOR_X86_64"
make_universal "$LIBJUICE_IPHONESIMULATOR_UNIVERSAL" "$LIBJUICE_IPHONESIMULATOR_ARM64" "$LIBJUICE_IPHONESIMULATOR_X86_64"
make_universal "$LIBUV_IPHONESIMULATOR_UNIVERSAL" "$LIBUV_IPHONESIMULATOR_ARM64" "$LIBUV_IPHONESIMULATOR_X86_64"
make_universal "$LIBLSQUIC_IPHONESIMULATOR_UNIVERSAL" "$LIBLSQUIC_IPHONESIMULATOR_ARM64" "$LIBLSQUIC_IPHONESIMULATOR_X86_64"

# Strip final libs before packaging
echo ""
strip_static_lib "$LIBBORINGSSL_IPHONEOS"
strip_static_lib "$LIBBORINGSSL_IPHONESIMULATOR_UNIVERSAL"
strip_static_lib "$LIBJUICE_IPHONEOS"
strip_static_lib "$LIBJUICE_IPHONESIMULATOR_UNIVERSAL"
strip_static_lib "$LIBUV_IPHONEOS"
strip_static_lib "$LIBUV_IPHONESIMULATOR_UNIVERSAL"
strip_static_lib "$LIBLSQUIC_IPHONEOS"
strip_static_lib "$LIBLSQUIC_IPHONESIMULATOR_UNIVERSAL"

echo ""
green "Create iOS xcframework ..."
create_xcframework "$BUILD_OUT_DIR/BoringSSL.xcframework" "$LIBBORINGSSL_IPHONEOS" "$LIBBORINGSSL_IPHONESIMULATOR_UNIVERSAL" "$PROJECT_ROOT_DIR/third_party/boringssl/include"
create_xcframework "$BUILD_OUT_DIR/libjuice.xcframework" "$LIBJUICE_IPHONEOS" "$LIBJUICE_IPHONESIMULATOR_UNIVERSAL" "$PROJECT_ROOT_DIR/third_party/libjuice/include"
create_xcframework "$BUILD_OUT_DIR/libuv.xcframework" "$LIBUV_IPHONEOS" "$LIBUV_IPHONESIMULATOR_UNIVERSAL" "$PROJECT_ROOT_DIR/third_party/libuv/include"
create_xcframework "$BUILD_OUT_DIR/lsquic.xcframework" "$LIBLSQUIC_IPHONEOS" "$LIBLSQUIC_IPHONESIMULATOR_UNIVERSAL" "$PROJECT_ROOT_DIR/third_party/lsquic/include"
