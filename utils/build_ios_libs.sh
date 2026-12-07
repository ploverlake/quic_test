#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROG_NAME="$(basename "$0")"

PROJECT_ROOT_DIR="$(cd -- "$PROG_DIR/.." && pwd -P)"
BUILD_ROOT="$PROJECT_ROOT_DIR/build/ios"
BUILD_OUT="$BUILD_ROOT/xcframework"
BUILD_INTERMEDIATES="$BUILD_ROOT/intermediates"
BUILD_SIMULATOR_UNIVERSAL="$BUILD_INTERMEDIATES/iphonesimulator-universal"

BUILD_PLATFORMS=(
  "iphoneos-arm64"
  "iphonesimulator-arm64"
  "iphonesimulator-x86_64"
)

# xcframework_name, lib_rel, include_rel, product_rel
# include_rel and product_rel are relative to lib_rel
BUILD_LIBS_INFO=(
  "BoringSSL,third_party/boringssl,include,libboringssl.a"
  "libjuice,third_party/libjuice,include,libjuice.a"
  "lsquic,third_party/lsquic,include,src/liblsquic/liblsquic.a"
  "libevent,third_party/libevent,include,libevent.a"
  "libuv,third_party/libuv,include,libuv.a"
)

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }
yellow_echo() { printf "\033[33m%s\033[0m\n" "$1"; }
red_echo() { printf "\033[31m%s\033[0m\n" "$1"; }

usage() {
  echo "Usage: $PROG_NAME [options] [deployment-target]"
  echo "Options:"
  echo "  -v, --verbose    Enable verbose output"
  echo "  -s, --strip      Strip output libraries"
  echo "  -d, --debug      Build in Debug mode (default is Release)"
  echo "  -p, --prefix N   Use custom BoringSSL symbol prefix N."
  echo "                   Also accepts --prefix=N (default: none)"
  echo "  -h, --help       Show this help message"
  echo ""
  echo "Arguments:"
  echo -n "  deployment-target Optional. "
  echo "e.g., 11.0"
  echo "  default: 11.0 (Xcode earlier than 27.0), 15.0 (Xcode 27.0 and later)"
}

# Validate the value of -p/--prefix and store it. The prefix ends up pasted
# into BoringSSL's own macros, so it must be a C identifier.
set_boringssl_prefix() {
  local value="$1"
  if [[ -z "$value" ]]; then
    red_echo "Error: Option '--prefix' requires a non-empty value." >&2
    exit 1
  fi
  if [[ ! "$value" =~ ^[A-Za-z_][A-Za-z0-9_]*$ ]]; then
    msg="Error: Invalid BoringSSL prefix '$value'."
    msg="$msg Expected a C identifier, e.g., 'P2P'."
    red_echo "$msg" >&2
    exit 1
  fi
  custom_boringssl_prefix="$value"
}

verbose=0
strip_libs=0
build_type="Release"
custom_boringssl_prefix=
custom_deployment_target=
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
    -p | --prefix)
      if [[ $# -lt 2 ]]; then
        red_echo "Error: Option '$1' requires an argument." >&2
        exit 1
      fi
      set_boringssl_prefix "$2"
      shift
      ;;
    --prefix=*)
      set_boringssl_prefix "${1#*=}"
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

if [[ "$(uname -s)" != "Darwin" ]]; then
  red_echo "Error: iOS build is only supported on macOS."
  exit 1
fi

if ! command -v xcodebuild >/dev/null 2>&1; then
  red_echo "Error: xcodebuild not found, please install it first"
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

min_deployment_target="11.0"
if xcode_version_output="$(xcodebuild -version 2>/dev/null)" &&
  [[ "$xcode_version_output" =~ ^Xcode[[:space:]]+([0-9]+) ]] &&
  [[ "${BASH_REMATCH[1]}" -ge 27 ]]; then
  min_deployment_target="15.0"
fi
if [[ -z "$custom_deployment_target" ]]; then
  custom_deployment_target="$min_deployment_target"
fi

# Validate format (xx.x or xx) and minimum version
min_deployment_target_major="${min_deployment_target%.*}"
min_deployment_target_minor="${min_deployment_target##*.}"
if [[ "$custom_deployment_target" =~ ^([0-9]+)(\.([0-9]+))?$ ]]; then
  input_major="${BASH_REMATCH[1]}"
  input_minor="${BASH_REMATCH[3]}" # Because of the nested group (\.([0-9]+))?

  # Default minor to 0 if not provided
  check_minor="${input_minor:-0}"

  # Version comparison logic
  is_valid_version=1
  if [[ "$input_major" -lt "$min_deployment_target_major" ]]; then
    is_valid_version=0
  elif [[ "$input_major" -eq "$min_deployment_target_major" ]] &&
    [[ "$check_minor" -lt "$min_deployment_target_minor" ]]; then
    is_valid_version=0
  fi

  if [[ "$is_valid_version" -eq 0 ]]; then
    msg="Warning: Deployment target '$custom_deployment_target' is lower than"
    msg="$msg ${min_deployment_target}. Defaulting to ${min_deployment_target}."
    yellow_echo "$msg"
    custom_deployment_target="$min_deployment_target"
  elif [[ -z "$input_minor" ]]; then
    custom_deployment_target="${input_major}.0"
  fi
else
  msg="Warning: Invalid deployment target format '$custom_deployment_target'."
  msg="$msg Expected 'xx.x' or 'xx'."
  msg="$msg Defaulting to ${min_deployment_target}."
  yellow_echo "$msg"
  custom_deployment_target="$min_deployment_target"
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

green_echo "Build iOS XCFramework ..."
green_echo "PROJECT_ROOT_DIR: $PROJECT_ROOT_DIR"
green_echo "DEPLOYMENT_TARGET: $custom_deployment_target"
green_echo "BUILD_OUT: $BUILD_OUT"
green_echo "BORINGSSL_PREFIX: ${custom_boringssl_prefix:-(none)}"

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

strip_static_lib() {
  local lib="$1"
  if [[ -f "$lib" ]]; then
    green_echo "Stripping $lib ..."
    if ! xcrun strip -S -x "$lib" >/dev/null; then
      yellow_echo "Warning: strip failed for '$lib'"
    fi
  fi
}

build_platform() {
  local platform_name="$1"
  local platform_sdk="${platform_name%-*}"
  local platform_arch="${platform_name##*-}"
  local build_dir="$BUILD_INTERMEDIATES/$platform_name"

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
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$custom_deployment_target"
    -DCMAKE_OSX_ARCHITECTURES="$platform_arch"
    -DCMAKE_OSX_SYSROOT="$platform_sdk"
    -DCMAKE_BUILD_TYPE="$build_type"
    -DBUILD_IOS_LIBS=ON
  )

  if [[ -n "$custom_boringssl_prefix" ]]; then
    local prefix_symbols_dir="$PROG_DIR/boringssl_symbols_ios"
    local prefix_symbols_file=
    if [[ "$platform_sdk" == "iphoneos" ]]; then
      prefix_symbols_file="$prefix_symbols_dir/boringssl_symbols_ios_arm64.txt"
    elif [[ "$platform_sdk" == "iphonesimulator" ]]; then
      prefix_symbols_file="$prefix_symbols_dir/boringssl_symbols_simulator_universal.txt"
    fi

    if [[ -f "$prefix_symbols_file" ]]; then
      cmake_config_args+=(
        -DCUSTOM_BORINGSSL_PREFIX="$custom_boringssl_prefix"
        -DCUSTOM_BORINGSSL_PREFIX_SYMBOLS="$prefix_symbols_file"
      )
    else
      yellow_echo "Warning: symbol file not found: '$prefix_symbols_file'"
    fi
  fi

  echo ""
  green_echo "Build $platform_name (Deployment '$custom_deployment_target') ..."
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

  # Path aliases for readability
  local boringssl_dir="$build_dir/third_party/boringssl"
  local event_dir="$build_dir/third_party/libevent"

  # Merge BoringSSL (libboringssl.a)
  # Note: BoringSSL builds libcrypto.a and libssl.a separately
  merge_static_libs "$boringssl_dir/libboringssl.a" \
    "$boringssl_dir/libcrypto.a" \
    "$boringssl_dir/libssl.a"

  # Merge Libevent (libevent.a)
  # Note: Libevent builds core, extra, pthreads separately in this config
  merge_static_libs "$event_dir/libevent.a" \
    "$event_dir/lib/libevent_core.a" \
    "$event_dir/lib/libevent_extra.a" \
    "$event_dir/lib/libevent_pthreads.a"

  if [[ "$strip_libs" -eq 1 ]]; then
    strip_static_lib "$boringssl_dir/libboringssl.a"
    strip_static_lib "$build_dir/third_party/libjuice/libjuice.a"
    strip_static_lib "$build_dir/third_party/lsquic/src/liblsquic/liblsquic.a"
    strip_static_lib "$event_dir/libevent.a"
    strip_static_lib "$build_dir/third_party/libuv/libuv.a"
  fi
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

pick_first_existing_target() {
  local sdk="$1"
  local rel="$2"
  local platform=""
  local result=""

  for platform in "${BUILD_PLATFORMS[@]+"${BUILD_PLATFORMS[@]}"}"; do
    [[ "${platform%-*}" == "$sdk" ]] || continue
    result="$BUILD_INTERMEDIATES/$platform/$rel"
    if [[ -e "$result" ]]; then
      echo "$result"
      return 0
    fi
  done

  return 1
}

patch_boringssl_prefix_include() {
  local boringssl_xcframework_dir="$BUILD_OUT/BoringSSL.xcframework"
  [[ -d "$boringssl_xcframework_dir" ]] || return 0

  local boringssl_rel="third_party/boringssl"
  local boringssl_prefix_include_rel="$boringssl_rel/symbol_prefix_include"

  local boringssl_iphoneos_slice="$(
    find "$boringssl_xcframework_dir" -maxdepth 1 -type d -name "ios-*" \
      ! -name "*simulator*" | head -n 1 || true
  )"
  local boringssl_simulator_slice="$(
    find "$boringssl_xcframework_dir" -maxdepth 1 -type d -name "*simulator*" |
      head -n 1 || true
  )"

  local boringssl_iphoneos_headers=""
  if [[ -n "$boringssl_iphoneos_slice" ]]; then
    boringssl_iphoneos_headers="${boringssl_iphoneos_slice%/}/Headers"
  fi

  local boringssl_simulator_headers=""
  if [[ -n "$boringssl_simulator_slice" ]]; then
    boringssl_simulator_headers="${boringssl_simulator_slice%/}/Headers"
  fi

  local boringssl_prefix_include_iphoneos="$(
    pick_first_existing_target "iphoneos" \
      "$boringssl_prefix_include_rel" || true
  )"
  local boringssl_prefix_include_simulator="$(
    pick_first_existing_target "iphonesimulator" \
      "$boringssl_prefix_include_rel" || true
  )"

  if [[ -n "$boringssl_iphoneos_headers" ]] &&
    [[ -d "$boringssl_iphoneos_headers" ]]; then
    if [[ -d "$boringssl_prefix_include_iphoneos" ]]; then
      cp -Rf "$boringssl_prefix_include_iphoneos" \
        "$boringssl_iphoneos_headers"
    fi
  fi

  if [[ -n "$boringssl_simulator_headers" ]] &&
    [[ -d "$boringssl_simulator_headers" ]]; then
    if [[ -d "$boringssl_prefix_include_simulator" ]]; then
      cp -Rf "$boringssl_prefix_include_simulator" \
        "$boringssl_simulator_headers"
    fi
  fi
}

patch_libevent_event_config() {
  local libevent_xcframework_dir="$BUILD_OUT/libevent.xcframework"
  [[ -d "$libevent_xcframework_dir" ]] || return 0

  local libevent_rel="third_party/libevent"
  local libevent_config_rel="$libevent_rel/include/event2/event-config.h"

  local libevent_iphoneos_slice="$(
    find "$libevent_xcframework_dir" -maxdepth 1 -type d -name "ios-*" \
      ! -name "*simulator*" | head -n 1 || true
  )"
  local libevent_simulator_slice="$(
    find "$libevent_xcframework_dir" -maxdepth 1 -type d -name "*simulator*" |
      head -n 1 || true
  )"

  local libevent_iphoneos_headers=""
  if [[ -n "$libevent_iphoneos_slice" ]]; then
    libevent_iphoneos_headers="${libevent_iphoneos_slice%/}/Headers"
  fi

  local libevent_simulator_headers=""
  if [[ -n "$libevent_simulator_slice" ]]; then
    libevent_simulator_headers="${libevent_simulator_slice%/}/Headers"
  fi

  local libevent_iphoneos_config_src="$(
    pick_first_existing_target "iphoneos" "$libevent_config_rel" || true
  )"
  local libevent_simulator_config_src="$(
    pick_first_existing_target "iphonesimulator" "$libevent_config_rel" || true
  )"

  if [[ -n "$libevent_iphoneos_headers" ]] &&
    [[ -d "$libevent_iphoneos_headers" ]]; then
    find "$libevent_iphoneos_headers" -type f ! -name "*.h" -delete
    if [[ -f "$libevent_iphoneos_config_src" ]] &&
      [[ -d "$libevent_iphoneos_headers/event2" ]]; then
      cp -f "$libevent_iphoneos_config_src" \
        "$libevent_iphoneos_headers/event2/"
    fi
  fi

  if [[ -n "$libevent_simulator_headers" ]] &&
    [[ -d "$libevent_simulator_headers" ]]; then
    find "$libevent_simulator_headers" -type f ! -name "*.h" -delete
    if [[ -f "$libevent_simulator_config_src" ]] &&
      [[ -d "$libevent_simulator_headers/event2" ]]; then
      cp -f "$libevent_simulator_config_src" \
        "$libevent_simulator_headers/event2/"
    fi
  fi
}

for platform in "${BUILD_PLATFORMS[@]+"${BUILD_PLATFORMS[@]}"}"; do
  build_platform "$platform"
done

echo ""
green_echo "Create iOS xcframework ..."
for lib_info in "${BUILD_LIBS_INFO[@]+"${BUILD_LIBS_INFO[@]}"}"; do
  IFS=',' read -r xcframework_name lib_rel include_rel product_rel \
    <<<"$lib_info"

  product_iphoneos=""
  product_simulators=()
  for platform in "${BUILD_PLATFORMS[@]+"${BUILD_PLATFORMS[@]}"}"; do
    build_dir="$BUILD_INTERMEDIATES/$platform"
    build_sdk="${platform%-*}"
    if [[ "$build_sdk" == "iphoneos" ]]; then
      product_iphoneos="$build_dir/$lib_rel/$product_rel"
    elif [[ "$build_sdk" == "iphonesimulator" ]]; then
      product_simulators+=("$build_dir/$lib_rel/$product_rel")
    fi
  done

  product_name="$(basename "$product_rel")"
  product_simulator_universal="$BUILD_SIMULATOR_UNIVERSAL/$product_name"

  # Make Universal (Simulator)
  # This step needs to handle 1 or 2 simulator architectures
  make_universal_libs "$product_simulator_universal" \
    "${product_simulators[@]+"${product_simulators[@]}"}"

  # Note: create_xcframework will automatically skip inputs that don't exist.
  # It expects: output_path header_path [lib1 lib2 ...]
  create_xcframework "$BUILD_OUT/${xcframework_name}.xcframework" \
    "$PROJECT_ROOT_DIR/$lib_rel/$include_rel" \
    "$product_iphoneos" "$product_simulator_universal"
done

# Patch boringssl prefix include
if [[ -n "$custom_boringssl_prefix" ]]; then
  patch_boringssl_prefix_include
fi

# Patch libevent event-config.h
patch_libevent_event_config

echo ""
green_echo "Done. Artifacts in $BUILD_OUT"
