#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"
BUILD_DIR="$PROJECT_ROOT_DIR/build/ios"
OUT_DIR="$PROJECT_ROOT_DIR/build/xcframework"
IPHONESIMULATOR_UNIVERSAL_DIR="$BUILD_DIR/iphonesimulator-universal"

green() { printf "\033[32m%s\033[0m\n" "$1"; }

green "Build iOS XCFramework"
green "PROJECT_ROOT_DIR: $PROJECT_ROOT_DIR"
green "BUILD_DIR: $BUILD_DIR"
green "OUT_DIR: $OUT_DIR"
echo ""

cd "$PROJECT_ROOT_DIR"
rm -rf "$BUILD_DIR" "$OUT_DIR" "$IPHONESIMULATOR_UNIVERSAL_DIR"
mkdir -p "$BUILD_DIR" "$OUT_DIR" "$IPHONESIMULATOR_UNIVERSAL_DIR"

cmake -G Ninja -S "$PROJECT_ROOT_DIR" -B "$BUILD_DIR/iphoneos-arm64" \
  -DBUILD_IOS_STATIC=ON \
  -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
  -DCMAKE_BUILD_TYPE=Release
echo ""

cmake -G Ninja -S "$PROJECT_ROOT_DIR" -B "$BUILD_DIR/iphonesimulator-arm64" \
  -DBUILD_IOS_STATIC=ON \
  -DCMAKE_OSX_SYSROOT=iphonesimulator \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
  -DCMAKE_BUILD_TYPE=Release
echo ""

cmake -G Ninja -S "$PROJECT_ROOT_DIR" -B "$BUILD_DIR/iphonesimulator-x86_64" \
  -DBUILD_IOS_STATIC=ON \
  -DCMAKE_OSX_SYSROOT=iphonesimulator \
  -DCMAKE_OSX_ARCHITECTURES=x86_64 \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
  -DCMAKE_BUILD_TYPE=Release
echo ""

green "Build iphoneos-arm64"
cmake --build "$BUILD_DIR/iphoneos-arm64" -j 8 --target ssl crypto juice uv_a lsquic
echo ""

green "Build iphonesimulator-arm64"
cmake --build "$BUILD_DIR/iphonesimulator-arm64" -j 8 --target ssl crypto juice uv_a lsquic
echo ""

green "Build iphonesimulator-x86_64"
cmake --build "$BUILD_DIR/iphonesimulator-x86_64" -j 8 --target ssl crypto juice uv_a lsquic
echo ""

LIBSSL_IPHONEOS="$BUILD_DIR/iphoneos-arm64/third_party/boringssl/libssl.a"
LIBSSL_IPHONESIMULATOR_ARM64="$BUILD_DIR/iphonesimulator-arm64/third_party/boringssl/libssl.a"
LIBSSL_IPHONESIMULATOR_X86_64="$BUILD_DIR/iphonesimulator-x86_64/third_party/boringssl/libssl.a"

LIBCRYPTO_IPHONEOS="$BUILD_DIR/iphoneos-arm64/third_party/boringssl/libcrypto.a"
LIBCRYPTO_IPHONESIMULATOR_ARM64="$BUILD_DIR/iphonesimulator-arm64/third_party/boringssl/libcrypto.a"
LIBCRYPTO_IPHONESIMULATOR_X86_64="$BUILD_DIR/iphonesimulator-x86_64/third_party/boringssl/libcrypto.a"

LIBJUICE_IPHONEOS="$BUILD_DIR/iphoneos-arm64/third_party/libjuice/libjuice.a"
LIBJUICE_IPHONESIMULATOR_ARM64="$BUILD_DIR/iphonesimulator-arm64/third_party/libjuice/libjuice.a"
LIBJUICE_IPHONESIMULATOR_X86_64="$BUILD_DIR/iphonesimulator-x86_64/third_party/libjuice/libjuice.a"

LIBUV_IPHONEOS="$BUILD_DIR/iphoneos-arm64/third_party/libuv/libuv.a"
LIBUV_IPHONESIMULATOR_ARM64="$BUILD_DIR/iphonesimulator-arm64/third_party/libuv/libuv.a"
LIBUV_IPHONESIMULATOR_X86_64="$BUILD_DIR/iphonesimulator-x86_64/third_party/libuv/libuv.a"

LIBLSQUIC_IPHONEOS="$BUILD_DIR/iphoneos-arm64/third_party/lsquic/src/liblsquic/liblsquic.a"
LIBLSQUIC_IPHONESIMULATOR_ARM64="$BUILD_DIR/iphonesimulator-arm64/third_party/lsquic/src/liblsquic/liblsquic.a"
LIBLSQUIC_IPHONESIMULATOR_X86_64="$BUILD_DIR/iphonesimulator-x86_64/third_party/lsquic/src/liblsquic/liblsquic.a"

LIBBORINGSSL_IPHONEOS="$BUILD_DIR/iphoneos-arm64/third_party/boringssl/libboringssl.a"
LIBBORINGSSL_IPHONESIMULATOR_ARM64="$BUILD_DIR/iphonesimulator-arm64/third_party/boringssl/libboringssl.a"
LIBBORINGSSL_IPHONESIMULATOR_X86_64="$BUILD_DIR/iphonesimulator-x86_64/third_party/boringssl/libboringssl.a"
libtool -static -o "$LIBBORINGSSL_IPHONEOS" "$LIBSSL_IPHONEOS" "$LIBCRYPTO_IPHONEOS"
libtool -static -o "$LIBBORINGSSL_IPHONESIMULATOR_ARM64" "$LIBSSL_IPHONESIMULATOR_ARM64" "$LIBCRYPTO_IPHONESIMULATOR_ARM64"
libtool -static -o "$LIBBORINGSSL_IPHONESIMULATOR_X86_64" "$LIBSSL_IPHONESIMULATOR_X86_64" "$LIBCRYPTO_IPHONESIMULATOR_X86_64"

LIBBORINGSSL_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/libboringssl.a"
LIBJUICE_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/libjuice.a"
LIBUV_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/libuv.a"
LIBLSQUIC_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/liblsquic.a"
lipo -create "$LIBBORINGSSL_IPHONESIMULATOR_ARM64" "$LIBBORINGSSL_IPHONESIMULATOR_X86_64" -output "$LIBBORINGSSL_IPHONESIMULATOR_UNIVERSAL"
lipo -create "$LIBJUICE_IPHONESIMULATOR_ARM64" "$LIBJUICE_IPHONESIMULATOR_X86_64" -output "$LIBJUICE_IPHONESIMULATOR_UNIVERSAL"
lipo -create "$LIBUV_IPHONESIMULATOR_ARM64" "$LIBUV_IPHONESIMULATOR_X86_64" -output "$LIBUV_IPHONESIMULATOR_UNIVERSAL"
lipo -create "$LIBLSQUIC_IPHONESIMULATOR_ARM64" "$LIBLSQUIC_IPHONESIMULATOR_X86_64" -output "$LIBLSQUIC_IPHONESIMULATOR_UNIVERSAL"

echo ""
green "Create iOS xcframework"

xcodebuild -create-xcframework \
  -library "$LIBBORINGSSL_IPHONEOS" -headers "$PROJECT_ROOT_DIR/third_party/boringssl/include" \
  -library "$LIBBORINGSSL_IPHONESIMULATOR_UNIVERSAL" -headers "$PROJECT_ROOT_DIR/third_party/boringssl/include" \
  -output "$OUT_DIR/BoringSSL.xcframework"

xcodebuild -create-xcframework \
  -library "$LIBJUICE_IPHONEOS" -headers "$PROJECT_ROOT_DIR/third_party/libjuice/include" \
  -library "$LIBJUICE_IPHONESIMULATOR_UNIVERSAL" -headers "$PROJECT_ROOT_DIR/third_party/libjuice/include" \
  -output "$OUT_DIR/libjuice.xcframework"

xcodebuild -create-xcframework \
  -library "$LIBUV_IPHONEOS" -headers "$PROJECT_ROOT_DIR/third_party/libuv/include" \
  -library "$LIBUV_IPHONESIMULATOR_UNIVERSAL" -headers "$PROJECT_ROOT_DIR/third_party/libuv/include" \
  -output "$OUT_DIR/libuv.xcframework"

xcodebuild -create-xcframework \
  -library "$LIBLSQUIC_IPHONEOS" -headers "$PROJECT_ROOT_DIR/third_party/lsquic/include" \
  -library "$LIBLSQUIC_IPHONESIMULATOR_UNIVERSAL" -headers "$PROJECT_ROOT_DIR/third_party/lsquic/include" \
  -output "$OUT_DIR/lsquic.xcframework"
