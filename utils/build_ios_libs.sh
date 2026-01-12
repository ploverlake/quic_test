#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROG_NAME="$(basename "$0")"

PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"
BUILD_ROOT="$PROJECT_ROOT_DIR/build/ios"
BUILD_OUT="$BUILD_ROOT/xcframework"
BUILD_INTERMEDIATES="$BUILD_ROOT/intermediates"
BUILD_SIMULATOR_UNIVERSAL="$BUILD_INTERMEDIATES/iphonesimulator-universal"

MIN_DEPLOYMENT_TARGET="11.0"
BUILD_PLATFORMS=(
  "iphoneos-arm64"
  "iphonesimulator-arm64"
  "iphonesimulator-x86_64"
)

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }
yellow_echo() { printf "\033[33m%s\033[0m\n" "$1"; }
red_echo() { printf "\033[31m%s\033[0m\n" "$1"; }

if [[ "$(uname -s)" != "Darwin" ]]; then
  red_echo "Error: iOS build is only supported on macOS."
  exit 1
fi

if [[ ! "$MIN_DEPLOYMENT_TARGET" =~ ^[0-9]+\.[0-9]+$ ]]; then
  msg="Error: MIN_DEPLOYMENT_TARGET must be in 'xx.x' format (e.g., 11.0)."
  msg="$msg Current value: '$MIN_DEPLOYMENT_TARGET'"
  red_echo "$msg"
  exit 1
fi

MIN_DEPLOYMENT_TARGET_MAJOR="${MIN_DEPLOYMENT_TARGET%.*}"
MIN_DEPLOYMENT_TARGET_MINOR="${MIN_DEPLOYMENT_TARGET##*.}"

usage() {
  echo "Usage: $PROG_NAME [options] [deployment-target]"
  echo "Options:"
  echo "  -v, --verbose    Enable verbose output"
  echo "  -s, --strip      Strip output libraries"
  echo "  -d, --debug      Build in Debug mode (default is Release)"
  echo "  -h, --help       Show this help message"
  echo ""
  echo "Arguments:"
  echo -n "  deployment-target Optional. "
  echo "e.g., 11.0 (default: ${MIN_DEPLOYMENT_TARGET})"
}

verbose=0
strip_libs=0
build_type="Release"
custom_deployment_target="$MIN_DEPLOYMENT_TARGET"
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
      yellow_echo "Warning: Ignoring unknown option: $1" >&2
      ;;
    *)
      custom_deployment_target="$1"
      ;;
  esac
  shift
done

if [[ "$build_type" == "Debug" ]] && [[ "$strip_libs" -eq 1 ]]; then
  yellow_echo "Warning: Strip disabled because Debug build is enabled."
  strip_libs=0
fi

# Validate format (xx.x or xx) and minimum version
if [[ "$custom_deployment_target" =~ ^([0-9]+)(\.([0-9]+))?$ ]]; then
  input_major="${BASH_REMATCH[1]}"
  input_minor="${BASH_REMATCH[3]}" # Because of the nested group (\.([0-9]+))?

  # Default minor to 0 if not provided
  check_minor="${input_minor:-0}"

  # Version comparison logic
  is_valid_version=1
  if [[ "$input_major" -lt "$MIN_DEPLOYMENT_TARGET_MAJOR" ]]; then
    is_valid_version=0
  elif [[ "$input_major" -eq "$MIN_DEPLOYMENT_TARGET_MAJOR" ]] &&
    [[ "$check_minor" -lt "$MIN_DEPLOYMENT_TARGET_MINOR" ]]; then
    is_valid_version=0
  fi

  if [[ "$is_valid_version" -eq 0 ]]; then
    msg="Warning: Deployment target '$custom_deployment_target' is lower than"
    msg="$msg ${MIN_DEPLOYMENT_TARGET}. Defaulting to ${MIN_DEPLOYMENT_TARGET}."
    yellow_echo "$msg"
    custom_deployment_target="$MIN_DEPLOYMENT_TARGET"
  elif [[ -z "$input_minor" ]]; then
    custom_deployment_target="${input_major}.0"
  fi
else
  msg="Warning: Invalid deployment target format '$custom_deployment_target'."
  msg="$msg Expected 'xx.x' or 'xx'."
  msg="$msg Defaulting to ${MIN_DEPLOYMENT_TARGET}."
  yellow_echo "$msg"
  custom_deployment_target="$MIN_DEPLOYMENT_TARGET"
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
green_echo "DEPLOYMENT_TARGET: $custom_deployment_target"
green_echo "BUILD_OUT: $BUILD_OUT"

cd "$PROJECT_ROOT_DIR"
rm -rf "$BUILD_ROOT"
mkdir -p "$BUILD_OUT" "$BUILD_SIMULATOR_UNIVERSAL"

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

build_platform() {
  local platform_name="$1"
  local platform_sdk="${platform_name%-*}"
  local platform_arch="${platform_name##*-}"
  local build_dir="$BUILD_INTERMEDIATES/$platform_name"

  local cmake_args=(
    -G Ninja
    -S "$PROJECT_ROOT_DIR"
    -B "$build_dir"
    -DBUILD_IOS_LIBS=ON
    -DCMAKE_OSX_SYSROOT="$platform_sdk"
    -DCMAKE_OSX_ARCHITECTURES="$platform_arch"
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$custom_deployment_target"
    -DCMAKE_BUILD_TYPE="$build_type"
  )

  if [[ "$is_cmake_v4_or_greater" -eq 1 ]]; then
    cmake_args+=(
      -Wno-dev
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5
    )
  fi

  echo ""
  green_echo "Build $platform_name (Deployment '$custom_deployment_target') ..."
  cmake "${cmake_args[@]}"

  echo ""
  local targets=(
    crypto ssl
    event_core_static event_extra_static event_pthreads_static
    uv_a
    juice
    lsquic
  )

  local extra_args=()
  if [[ "$verbose" -eq 1 ]]; then
    extra_args+=(--verbose)
  fi
  cmake --build "$build_dir" "${extra_args[@]+"${extra_args[@]}"}" \
    --target "${targets[@]}"

  # Path aliases for readability
  local bssl_dir="$build_dir/third_party/boringssl"
  local event_dir="$build_dir/third_party/libevent"

  # Merge BoringSSL (libboringssl.a)
  # Note: BoringSSL builds libcrypto.a and libssl.a separately
  merge_static_libs "$bssl_dir/libboringssl.a" \
    "$bssl_dir/libcrypto.a" \
    "$bssl_dir/libssl.a"

  # Merge Libevent (libevent.a)
  # Note: Libevent builds core, extra, pthreads separately in this config
  merge_static_libs "$event_dir/libevent.a" \
    "$event_dir/lib/libevent_core.a" \
    "$event_dir/lib/libevent_extra.a" \
    "$event_dir/lib/libevent_pthreads.a"
}

make_universal_libs() {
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

strip_static_lib() {
  local lib="$1"
  if [[ -f "$lib" ]]; then
    green_echo "Stripping $lib"
    xcrun strip -S -x "$lib" >/dev/null 2>&1 || true
  fi
}

create_xcframework() {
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
    # Infer source directory from headers path
    # e.g. .../third_party/boringssl/include -> .../third_party/boringssl
    # If headers path ends with include, go up one level.
    local src_dir=""
    if [[ "$headers" == */include ]]; then
      src_dir="$(dirname "$headers")"
    fi

    if [[ ! -f "$out/Info.plist" ]]; then
      msg="Warning: Cannot inject git info. Info.plist not found in '$out'."
      yellow_echo "$msg"
      return 0
    fi
    if [[ ! -d "$src_dir" ]]; then
      msg="Warning: Cannot inject git info. Source dir '$src_dir' not found."
      yellow_echo "$msg"
      return 0
    fi

    local commit=""
    local tag=""
    if git -C "$src_dir" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
      commit=$(git -C "$src_dir" rev-parse HEAD 2>/dev/null || true)
      tag=$(git -C "$src_dir" describe --tags --exact-match 2>/dev/null || true)
    fi

    if [[ -n "$commit" ]]; then
      green_echo "  Adding GitCommit: $commit"
      /usr/libexec/PlistBuddy -c "Add :GitCommit string '$commit'" \
        "$out/Info.plist" 2>/dev/null || true
      /usr/libexec/PlistBuddy -c "Set :GitCommit '$commit'" \
        "$out/Info.plist" >/dev/null 2>&1 || true
    fi
    if [[ -n "$tag" ]]; then
      green_echo "  Adding GitTag: $tag"
      /usr/libexec/PlistBuddy -c "Add :GitTag string '$tag'" \
        "$out/Info.plist" 2>/dev/null || true
      /usr/libexec/PlistBuddy -c "Set :GitTag '$tag'" \
        "$out/Info.plist" >/dev/null 2>&1 || true
    fi
  else
    yellow_echo "Skipping $out (no input libraries)"
  fi
}

# Define base paths for intermediates
IPHONEOS_ARM64_DIR="$BUILD_INTERMEDIATES/iphoneos-arm64"
SIMULATOR_ARM64_DIR="$BUILD_INTERMEDIATES/iphonesimulator-arm64"
SIMULATOR_X86_64_DIR="$BUILD_INTERMEDIATES/iphonesimulator-x86_64"

# boringssl paths
BORINGSSL_REL="third_party/boringssl"
BORINGSSL_IPHONEOS="$IPHONEOS_ARM64_DIR/$BORINGSSL_REL/libboringssl.a"
BORINGSSL_SIMULATOR_ARM64="$SIMULATOR_ARM64_DIR/$BORINGSSL_REL/libboringssl.a"
BORINGSSL_SIMULATOR_X86_64="$SIMULATOR_X86_64_DIR/$BORINGSSL_REL/libboringssl.a"

# libjuice paths
LIBJUICE_REL="third_party/libjuice"
LIBJUICE_IPHONEOS="$IPHONEOS_ARM64_DIR/$LIBJUICE_REL/libjuice.a"
LIBJUICE_SIMULATOR_ARM64="$SIMULATOR_ARM64_DIR/$LIBJUICE_REL/libjuice.a"
LIBJUICE_SIMULATOR_X86_64="$SIMULATOR_X86_64_DIR/$LIBJUICE_REL/libjuice.a"

# liblsquic paths
LSQUIC_REL="third_party/lsquic/src/liblsquic"
LIBLSQUIC_IPHONEOS="$IPHONEOS_ARM64_DIR/$LSQUIC_REL/liblsquic.a"
LIBLSQUIC_SIMULATOR_ARM64="$SIMULATOR_ARM64_DIR/$LSQUIC_REL/liblsquic.a"
LIBLSQUIC_SIMULATOR_X86_64="$SIMULATOR_X86_64_DIR/$LSQUIC_REL/liblsquic.a"

# libuv paths
LIBUV_REL="third_party/libuv"
LIBUV_IPHONEOS="$IPHONEOS_ARM64_DIR/$LIBUV_REL/libuv.a"
LIBUV_SIMULATOR_ARM64="$SIMULATOR_ARM64_DIR/$LIBUV_REL/libuv.a"
LIBUV_SIMULATOR_X86_64="$SIMULATOR_X86_64_DIR/$LIBUV_REL/libuv.a"

# libevent paths
LIBEVENT_REL="third_party/libevent"
LIBEVENT_IPHONEOS="$IPHONEOS_ARM64_DIR/$LIBEVENT_REL/libevent.a"
LIBEVENT_SIMULATOR_ARM64="$SIMULATOR_ARM64_DIR/$LIBEVENT_REL/libevent.a"
LIBEVENT_SIMULATOR_X86_64="$SIMULATOR_X86_64_DIR/$LIBEVENT_REL/libevent.a"

# iphonesimulator universal
BORINGSSL_SIMULATOR_UNIVERSAL="$BUILD_SIMULATOR_UNIVERSAL/libboringssl.a"
LIBJUICE_SIMULATOR_UNIVERSAL="$BUILD_SIMULATOR_UNIVERSAL/libjuice.a"
LIBLSQUIC_SIMULATOR_UNIVERSAL="$BUILD_SIMULATOR_UNIVERSAL/liblsquic.a"
LIBUV_SIMULATOR_UNIVERSAL="$BUILD_SIMULATOR_UNIVERSAL/libuv.a"
LIBEVENT_SIMULATOR_UNIVERSAL="$BUILD_SIMULATOR_UNIVERSAL/libevent.a"

# Build
for platform in "${BUILD_PLATFORMS[@]}"; do
  build_platform "$platform"
done

# Make Universal (Simulator)
# This step needs to handle 1 or 2 simulator architectures
make_universal_libs "$BORINGSSL_SIMULATOR_UNIVERSAL" \
  "$BORINGSSL_SIMULATOR_ARM64" "$BORINGSSL_SIMULATOR_X86_64"

make_universal_libs "$LIBJUICE_SIMULATOR_UNIVERSAL" \
  "$LIBJUICE_SIMULATOR_ARM64" "$LIBJUICE_SIMULATOR_X86_64"

make_universal_libs "$LIBUV_SIMULATOR_UNIVERSAL" \
  "$LIBUV_SIMULATOR_ARM64" "$LIBUV_SIMULATOR_X86_64"

make_universal_libs "$LIBLSQUIC_SIMULATOR_UNIVERSAL" \
  "$LIBLSQUIC_SIMULATOR_ARM64" "$LIBLSQUIC_SIMULATOR_X86_64"

make_universal_libs "$LIBEVENT_SIMULATOR_UNIVERSAL" \
  "$LIBEVENT_SIMULATOR_ARM64" "$LIBEVENT_SIMULATOR_X86_64"

# Strip final libs
if [[ "$strip_libs" -eq 1 ]]; then
  echo ""
  green_echo "Strip final libs ..."
  strip_static_lib "$BORINGSSL_IPHONEOS"
  strip_static_lib "$BORINGSSL_SIMULATOR_UNIVERSAL"
  strip_static_lib "$LIBJUICE_IPHONEOS"
  strip_static_lib "$LIBJUICE_SIMULATOR_UNIVERSAL"
  strip_static_lib "$LIBUV_IPHONEOS"
  strip_static_lib "$LIBUV_SIMULATOR_UNIVERSAL"
  strip_static_lib "$LIBLSQUIC_IPHONEOS"
  strip_static_lib "$LIBLSQUIC_SIMULATOR_UNIVERSAL"
  strip_static_lib "$LIBEVENT_IPHONEOS"
  strip_static_lib "$LIBEVENT_SIMULATOR_UNIVERSAL"
fi

echo ""
green_echo "Create iOS xcframework ..."
THIRD_PARTY_DIR="$PROJECT_ROOT_DIR/third_party"

# Note: create_xcframework will automatically skip inputs that don't exist.
# It expects: output_path header_path [lib1 lib2 ...]
create_xcframework "$BUILD_OUT/BoringSSL.xcframework" \
  "$THIRD_PARTY_DIR/boringssl/include" \
  "$BORINGSSL_IPHONEOS" "$BORINGSSL_SIMULATOR_UNIVERSAL"

create_xcframework "$BUILD_OUT/libjuice.xcframework" \
  "$THIRD_PARTY_DIR/libjuice/include" \
  "$LIBJUICE_IPHONEOS" "$LIBJUICE_SIMULATOR_UNIVERSAL"

create_xcframework "$BUILD_OUT/libuv.xcframework" \
  "$THIRD_PARTY_DIR/libuv/include" \
  "$LIBUV_IPHONEOS" "$LIBUV_SIMULATOR_UNIVERSAL"

create_xcframework "$BUILD_OUT/lsquic.xcframework" \
  "$THIRD_PARTY_DIR/lsquic/include" \
  "$LIBLSQUIC_IPHONEOS" "$LIBLSQUIC_SIMULATOR_UNIVERSAL"

create_xcframework "$BUILD_OUT/libevent.xcframework" \
  "$THIRD_PARTY_DIR/libevent/include" \
  "$LIBEVENT_IPHONEOS" "$LIBEVENT_SIMULATOR_UNIVERSAL"

# Patch libevent event-config.h
EVENT_CONFIG_REL_PATH="third_party/libevent/include/event2/event-config.h"

LIBEVENT_IPHONEOS_SLICE_DIR="$BUILD_OUT/libevent.xcframework/ios-arm64"
LIBEVENT_IPHONEOS_HEADERS_DIR="$LIBEVENT_IPHONEOS_SLICE_DIR/Headers"
if [[ -d "$LIBEVENT_IPHONEOS_HEADERS_DIR" ]]; then
  find "$LIBEVENT_IPHONEOS_HEADERS_DIR" -type f ! -name "*.h" -delete

  EVENT_CONFIG_IPHONEOS="$IPHONEOS_ARM64_DIR/$EVENT_CONFIG_REL_PATH"
  if [[ -f "$EVENT_CONFIG_IPHONEOS" ]] &&
    [[ -d "$LIBEVENT_IPHONEOS_HEADERS_DIR/event2/" ]]; then
    cp -f "$EVENT_CONFIG_IPHONEOS" "$LIBEVENT_IPHONEOS_HEADERS_DIR/event2/"
  fi
fi

# Find simulator header dir dynamically
if [[ -d "$BUILD_OUT/libevent.xcframework" ]]; then
  LIBEVENT_SIMULATOR_SLICE_DIR=$(find "$BUILD_OUT/libevent.xcframework" \
    -maxdepth 1 -name "*simulator*" -type d | head -n 1 || true)
  LIBEVENT_SIMULATOR_HEADERS_DIR="$LIBEVENT_SIMULATOR_SLICE_DIR/Headers"
fi

if [[ -d "${LIBEVENT_SIMULATOR_HEADERS_DIR:-}" ]]; then
  find "$LIBEVENT_SIMULATOR_HEADERS_DIR" -type f ! -name "*.h" -delete

  EVENT_CONFIG_SIMULATOR=""
  if [[ -f "$SIMULATOR_ARM64_DIR/$EVENT_CONFIG_REL_PATH" ]]; then
    EVENT_CONFIG_SIMULATOR="$SIMULATOR_ARM64_DIR/$EVENT_CONFIG_REL_PATH"
  elif [[ -f "$SIMULATOR_X86_64_DIR/$EVENT_CONFIG_REL_PATH" ]]; then
    EVENT_CONFIG_SIMULATOR="$SIMULATOR_X86_64_DIR/$EVENT_CONFIG_REL_PATH"
  fi

  if [[ -f "$EVENT_CONFIG_SIMULATOR" ]] &&
    [[ -d "$LIBEVENT_SIMULATOR_HEADERS_DIR/event2/" ]]; then
    cp -f "$EVENT_CONFIG_SIMULATOR" "$LIBEVENT_SIMULATOR_HEADERS_DIR/event2/"
  fi
fi

echo ""
green_echo "Done. Artifacts in $BUILD_OUT"
