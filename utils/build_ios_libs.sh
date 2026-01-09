#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"
BUILD_ROOT_DIR="$PROJECT_ROOT_DIR/build/ios"
BUILD_INTERMEDIATES_DIR="$BUILD_ROOT_DIR/intermediates"
BUILD_OUT_DIR="$BUILD_ROOT_DIR/xcframework"
IPHONESIMULATOR_UNIVERSAL_DIR="$BUILD_INTERMEDIATES_DIR/iphonesimulator-universal"

# Set these to false (or comment them out) to skip specific architectures
ENABLE_IPHONEOS_ARM64=true
ENABLE_SIMULATOR_ARM64=true
ENABLE_SIMULATOR_X86_64=true

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }
yellow_echo() { printf "\033[33m%s\033[0m\n" "$1"; }
red_echo() { printf "\033[31m%s\033[0m\n" "$1"; }

if [[ "$(uname -s)" != "Darwin" ]]; then
  red_echo "Error: iOS build is only supported on macOS."
  exit 1
fi

# Validate format (xx.x or xx) and minimum version
MIN_DEPLOYMENT_TARGET="11.0"

# Parse MIN_DEPLOYMENT_TARGET into major/minor
if [[ "$MIN_DEPLOYMENT_TARGET" =~ ^([0-9]+)\.([0-9]+)$ ]]; then
  MIN_MAJOR="${BASH_REMATCH[1]}"
  MIN_MINOR="${BASH_REMATCH[2]}"
else
  # Fallback logic if needed, though MIN_DEPLOYMENT_TARGET is hardcoded above
  MIN_MAJOR=11
  MIN_MINOR=0
fi

# Default to MIN_DEPLOYMENT_TARGET, can be overridden by the first argument
input_target=${1:-$MIN_DEPLOYMENT_TARGET}
if [[ "$input_target" =~ ^([0-9]+)(\.([0-9]+))?$ ]]; then
  input_major="${BASH_REMATCH[1]}"
  input_minor="${BASH_REMATCH[3]}" # BASH_REMATCH[3] because of the nested group (\.([0-9]+))?

  # Default minor to 0 if not provided
  if [[ -z "$input_minor" ]]; then
    check_minor=0
  else
    check_minor="$input_minor"
  fi

  # Version comparison logic
  is_valid_version=1
  if [[ "$input_major" -lt "$MIN_MAJOR" ]]; then
    is_valid_version=0
  elif [[ "$input_major" -eq "$MIN_MAJOR" ]] && [[ "$check_minor" -lt "$MIN_MINOR" ]]; then
    is_valid_version=0
  fi

  if [[ "$is_valid_version" -eq 0 ]]; then
    yellow_echo "Warning: Deployment target '$input_target' is lower than ${MIN_DEPLOYMENT_TARGET}. Defaulting to ${MIN_DEPLOYMENT_TARGET}."
    CUSTOM_DEPLOYMENT_TARGET="$MIN_DEPLOYMENT_TARGET"
  else
    if [[ -z "$input_minor" ]]; then
      CUSTOM_DEPLOYMENT_TARGET="${input_major}.0"
    else
      CUSTOM_DEPLOYMENT_TARGET="$input_target"
    fi
  fi
else
  yellow_echo "Warning: Invalid deployment target format '$input_target'. Expected 'xx.x' or 'xx'. Defaulting to ${MIN_DEPLOYMENT_TARGET}."
  CUSTOM_DEPLOYMENT_TARGET="$MIN_DEPLOYMENT_TARGET"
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

green_echo "Build iOS XCFramework ..."
green_echo "PROJECT_ROOT_DIR: $PROJECT_ROOT_DIR"
green_echo "DEPLOYMENT_TARGET: $CUSTOM_DEPLOYMENT_TARGET"
green_echo "BUILD_OUT_DIR: $BUILD_OUT_DIR"
echo ""

cd "$PROJECT_ROOT_DIR"
rm -rf "$BUILD_ROOT_DIR"
mkdir -p "$BUILD_INTERMEDIATES_DIR" "$BUILD_OUT_DIR" "$IPHONESIMULATOR_UNIVERSAL_DIR"

build_arch() {
  local name="$1"
  local sdk="$2"
  local arch="$3"

  local cmake_args=(
    -G Ninja
    -S "$PROJECT_ROOT_DIR"
    -B "$BUILD_INTERMEDIATES_DIR/$name"
    -Wno-dev
    -DBUILD_IOS_LIBS=ON
    -DCMAKE_OSX_SYSROOT="$sdk"
    -DCMAKE_OSX_ARCHITECTURES="$arch"
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$CUSTOM_DEPLOYMENT_TARGET"
    -DCMAKE_BUILD_TYPE=Release
  )

  if [[ "$is_cmake_v4_or_greater" -eq 1 ]]; then
    cmake_args+=(
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5
    )
  fi

  green_echo "Configure $name ..."
  cmake "${cmake_args[@]}"
  echo ""

  green_echo "Build $name ..."
  local targets=(
    ssl crypto
    event_core_static event_extra_static event_pthreads_static
    uv_a
    juice
    lsquic
  )
  cmake --build "$BUILD_INTERMEDIATES_DIR/$name" --target "${targets[@]}"
  echo ""
}

merge_static_libs() {
  local out="$1"
  shift

  local inputs=()
  for f in "$@"; do
    if [[ -f "$f" ]]; then inputs+=("$f"); fi
  done

  if [[ ${#inputs[@]} -gt 0 ]]; then
    libtool -static -o "$out" "${inputs[@]}"
  else
    return 0
  fi
}

make_universal_smart() {
  local out="$1"
  shift

  local inputs=()
  for f in "$@"; do
    if [[ -f "$f" ]]; then inputs+=("$f"); fi
  done

  if [[ ${#inputs[@]} -eq 0 ]]; then
    return 0
  elif [[ ${#inputs[@]} -eq 1 ]]; then
    cp "${inputs[0]}" "$out"
  else
    lipo -output "$out" -create "${inputs[@]}"
  fi
}

create_xcframework_smart() {
  local out="$1"
  local headers="$2"
  shift 2

  local inputs=("$@")
  local args=(-create-xcframework -output "$out")
  local count=0

  for lib in "${inputs[@]}"; do
    if [[ -f "$lib" ]]; then
      args+=(-library "$lib" -headers "$headers")
      count=$((count + 1))
    fi
  done

  if [[ $count -gt 0 ]]; then
    xcodebuild "${args[@]}"

    # Inject Git info into Info.plist if available
    if [[ -d "$out" && -f "$out/Info.plist" ]]; then
      # Infer source directory from headers path (assuming headers are inside source dir)
      # e.g. .../third_party/boringssl/include -> .../third_party/boringssl
      # If headers path ends with include, go up one level.
      local src_dir=""
      if [[ "$headers" == */include ]]; then
        src_dir="$(dirname "$headers")"
      else
        src_dir="$headers"
      fi

      if [[ -d "$src_dir" ]]; then
        local commit=""
        local tag=""

        # Check if it's a git repo
        if git -C "$src_dir" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
          commit=$(git -C "$src_dir" rev-parse HEAD 2>/dev/null || true)
          tag=$(git -C "$src_dir" describe --tags --exact-match 2>/dev/null || true)
        fi

        if [[ -n "$commit" ]]; then
          green_echo "  Adding GitCommit: $commit"
          /usr/libexec/PlistBuddy -c "Add :GitCommit string '$commit'" "$out/Info.plist" 2>/dev/null || true
          /usr/libexec/PlistBuddy -c "Set :GitCommit '$commit'" "$out/Info.plist" >/dev/null 2>&1 || true
        fi
        if [[ -n "$tag" ]]; then
          green_echo "  Adding GitTag: $tag"
          /usr/libexec/PlistBuddy -c "Add :GitTag string '$tag'" "$out/Info.plist" 2>/dev/null || true
          /usr/libexec/PlistBuddy -c "Set :GitTag '$tag'" "$out/Info.plist" >/dev/null 2>&1 || true
        fi
      fi
    fi
  else
    yellow_echo "Skipping $out (no input libraries)"
  fi
}

strip_static_lib() {
  local lib="$1"
  if [[ -f "$lib" ]]; then
    green_echo "Strip $lib"
    xcrun strip -S -x "$lib" >/dev/null 2>&1 || true
  fi
}

# BoringSSL
LIBSSL_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/boringssl/libssl.a"
LIBSSL_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/boringssl/libssl.a"
LIBSSL_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/boringssl/libssl.a"

LIBCRYPTO_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/boringssl/libcrypto.a"
LIBCRYPTO_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/boringssl/libcrypto.a"
LIBCRYPTO_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/boringssl/libcrypto.a"

LIBBORINGSSL_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/boringssl/libboringssl.a"
LIBBORINGSSL_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/boringssl/libboringssl.a"
LIBBORINGSSL_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/boringssl/libboringssl.a"

# libjuice
LIBJUICE_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/libjuice/libjuice.a"
LIBJUICE_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/libjuice/libjuice.a"
LIBJUICE_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/libjuice/libjuice.a"

# liblsquic
LIBLSQUIC_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/lsquic/src/liblsquic/liblsquic.a"
LIBLSQUIC_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/lsquic/src/liblsquic/liblsquic.a"
LIBLSQUIC_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/lsquic/src/liblsquic/liblsquic.a"

# libuv
LIBUV_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/libuv/libuv.a"
LIBUV_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/libuv/libuv.a"
LIBUV_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/libuv/libuv.a"

# libevent
LIBEVENT_CORE_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/libevent/lib/libevent_core.a"
LIBEVENT_CORE_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/libevent/lib/libevent_core.a"
LIBEVENT_CORE_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/libevent/lib/libevent_core.a"

LIBEVENT_EXTRA_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/libevent/lib/libevent_extra.a"
LIBEVENT_EXTRA_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/libevent/lib/libevent_extra.a"
LIBEVENT_EXTRA_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/libevent/lib/libevent_extra.a"

LIBEVENT_PTHREADS_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/libevent/lib/libevent_pthreads.a"
LIBEVENT_PTHREADS_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/libevent/lib/libevent_pthreads.a"
LIBEVENT_PTHREADS_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/libevent/lib/libevent_pthreads.a"

LIBEVENT_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/libevent/lib/libevent.a"
LIBEVENT_IPHONESIMULATOR_ARM64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/libevent/lib/libevent.a"
LIBEVENT_IPHONESIMULATOR_X86_64="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/libevent/lib/libevent.a"

# iphonesimulator universal
LIBBORINGSSL_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/libboringssl.a"
LIBJUICE_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/libjuice.a"
LIBLSQUIC_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/liblsquic.a"
LIBUV_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/libuv.a"
LIBEVENT_IPHONESIMULATOR_UNIVERSAL="$IPHONESIMULATOR_UNIVERSAL_DIR/libevent.a"

# Build
if [[ "${ENABLE_IPHONEOS_ARM64:-false}" == "true" ]]; then
  build_arch "iphoneos-arm64" "iphoneos" "arm64"
fi
if [[ "${ENABLE_SIMULATOR_ARM64:-false}" == "true" ]]; then
  build_arch "iphonesimulator-arm64" "iphonesimulator" "arm64"
fi
if [[ "${ENABLE_SIMULATOR_X86_64:-false}" == "true" ]]; then
  build_arch "iphonesimulator-x86_64" "iphonesimulator" "x86_64"
fi

# Merge static libs (internal components)
if [[ "${ENABLE_IPHONEOS_ARM64:-false}" == "true" ]]; then
  merge_static_libs "$LIBBORINGSSL_IPHONEOS" "$LIBSSL_IPHONEOS" "$LIBCRYPTO_IPHONEOS"
  merge_static_libs "$LIBEVENT_IPHONEOS" "$LIBEVENT_CORE_IPHONEOS" "$LIBEVENT_EXTRA_IPHONEOS" "$LIBEVENT_PTHREADS_IPHONEOS"
fi
if [[ "${ENABLE_SIMULATOR_ARM64:-false}" == "true" ]]; then
  merge_static_libs "$LIBBORINGSSL_IPHONESIMULATOR_ARM64" "$LIBSSL_IPHONESIMULATOR_ARM64" "$LIBCRYPTO_IPHONESIMULATOR_ARM64"
  merge_static_libs "$LIBEVENT_IPHONESIMULATOR_ARM64" "$LIBEVENT_CORE_IPHONESIMULATOR_ARM64" "$LIBEVENT_EXTRA_IPHONESIMULATOR_ARM64" "$LIBEVENT_PTHREADS_IPHONESIMULATOR_ARM64"
fi
if [[ "${ENABLE_SIMULATOR_X86_64:-false}" == "true" ]]; then
  merge_static_libs "$LIBBORINGSSL_IPHONESIMULATOR_X86_64" "$LIBSSL_IPHONESIMULATOR_X86_64" "$LIBCRYPTO_IPHONESIMULATOR_X86_64"
  merge_static_libs "$LIBEVENT_IPHONESIMULATOR_X86_64" "$LIBEVENT_CORE_IPHONESIMULATOR_X86_64" "$LIBEVENT_EXTRA_IPHONESIMULATOR_X86_64" "$LIBEVENT_PTHREADS_IPHONESIMULATOR_X86_64"
fi

# Make Universal (Simulator)
# This step needs to handle 1 or 2 simulator architectures
make_universal_smart "$LIBBORINGSSL_IPHONESIMULATOR_UNIVERSAL" "$LIBBORINGSSL_IPHONESIMULATOR_ARM64" "$LIBBORINGSSL_IPHONESIMULATOR_X86_64"
make_universal_smart "$LIBJUICE_IPHONESIMULATOR_UNIVERSAL" "$LIBJUICE_IPHONESIMULATOR_ARM64" "$LIBJUICE_IPHONESIMULATOR_X86_64"
make_universal_smart "$LIBUV_IPHONESIMULATOR_UNIVERSAL" "$LIBUV_IPHONESIMULATOR_ARM64" "$LIBUV_IPHONESIMULATOR_X86_64"
make_universal_smart "$LIBLSQUIC_IPHONESIMULATOR_UNIVERSAL" "$LIBLSQUIC_IPHONESIMULATOR_ARM64" "$LIBLSQUIC_IPHONESIMULATOR_X86_64"
make_universal_smart "$LIBEVENT_IPHONESIMULATOR_UNIVERSAL" "$LIBEVENT_IPHONESIMULATOR_ARM64" "$LIBEVENT_IPHONESIMULATOR_X86_64"

# Strip final libs
# green_echo "Strip final libs ..."
# strip_static_lib "$LIBBORINGSSL_IPHONEOS"
# strip_static_lib "$LIBBORINGSSL_IPHONESIMULATOR_UNIVERSAL"
# strip_static_lib "$LIBJUICE_IPHONEOS"
# strip_static_lib "$LIBJUICE_IPHONESIMULATOR_UNIVERSAL"
# strip_static_lib "$LIBUV_IPHONEOS"
# strip_static_lib "$LIBUV_IPHONESIMULATOR_UNIVERSAL"
# strip_static_lib "$LIBLSQUIC_IPHONEOS"
# strip_static_lib "$LIBLSQUIC_IPHONESIMULATOR_UNIVERSAL"
# strip_static_lib "$LIBEVENT_IPHONEOS"
# strip_static_lib "$LIBEVENT_IPHONESIMULATOR_UNIVERSAL"

echo ""
green_echo "Create iOS xcframework ..."
# Note: create_xcframework_smart will automatically skip inputs that don't exist.
# It expects: output_path header_path [lib1 lib2 ...]

create_xcframework_smart "$BUILD_OUT_DIR/BoringSSL.xcframework" "$PROJECT_ROOT_DIR/third_party/boringssl/include" \
  "$LIBBORINGSSL_IPHONEOS" "$LIBBORINGSSL_IPHONESIMULATOR_UNIVERSAL"

create_xcframework_smart "$BUILD_OUT_DIR/libjuice.xcframework" "$PROJECT_ROOT_DIR/third_party/libjuice/include" \
  "$LIBJUICE_IPHONEOS" "$LIBJUICE_IPHONESIMULATOR_UNIVERSAL"

create_xcframework_smart "$BUILD_OUT_DIR/libuv.xcframework" "$PROJECT_ROOT_DIR/third_party/libuv/include" \
  "$LIBUV_IPHONEOS" "$LIBUV_IPHONESIMULATOR_UNIVERSAL"

create_xcframework_smart "$BUILD_OUT_DIR/lsquic.xcframework" "$PROJECT_ROOT_DIR/third_party/lsquic/include" \
  "$LIBLSQUIC_IPHONEOS" "$LIBLSQUIC_IPHONESIMULATOR_UNIVERSAL"

create_xcframework_smart "$BUILD_OUT_DIR/libevent.xcframework" "$PROJECT_ROOT_DIR/third_party/libevent/include" \
  "$LIBEVENT_IPHONEOS" "$LIBEVENT_IPHONESIMULATOR_UNIVERSAL"

# Patch libevent event-config.h
EVENT_CONFIG_IPHONEOS="$BUILD_INTERMEDIATES_DIR/iphoneos-arm64/third_party/libevent/include/event2/event-config.h"

EVENT_CONFIG_IPHONESIMULATOR=""
if [[ -f "$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/libevent/include/event2/event-config.h" ]]; then
  EVENT_CONFIG_IPHONESIMULATOR="$BUILD_INTERMEDIATES_DIR/iphonesimulator-arm64/third_party/libevent/include/event2/event-config.h"
elif [[ -f "$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/libevent/include/event2/event-config.h" ]]; then
  EVENT_CONFIG_IPHONESIMULATOR="$BUILD_INTERMEDIATES_DIR/iphonesimulator-x86_64/third_party/libevent/include/event2/event-config.h"
fi

if [[ -f "$EVENT_CONFIG_IPHONEOS" ]] &&
  [[ -d "$BUILD_OUT_DIR/libevent.xcframework/ios-arm64/Headers/event2/" ]]; then
  cp -f "$EVENT_CONFIG_IPHONEOS" "$BUILD_OUT_DIR/libevent.xcframework/ios-arm64/Headers/event2/"
fi

# Find simulator header dir dynamically
if [[ -d "$BUILD_OUT_DIR/libevent.xcframework" ]]; then
  SIM_HEADER_DIR=$(find "$BUILD_OUT_DIR/libevent.xcframework" -name "event2" -type d | grep "simulator" | head -n 1 || true)

  if [[ -n "$EVENT_CONFIG_IPHONESIMULATOR" ]] && [[ -n "$SIM_HEADER_DIR" ]]; then
    cp -f "$EVENT_CONFIG_IPHONESIMULATOR" "$SIM_HEADER_DIR/"
  fi
fi

green_echo "Done. Artifacts in $BUILD_OUT_DIR"
