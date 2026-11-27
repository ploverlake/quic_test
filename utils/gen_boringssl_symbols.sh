#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"
PROG_NAME="$(basename "$0")"

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }
yellow_echo() { printf "\033[33m%s\033[0m\n" "$1"; }
red_echo() { printf "\033[31m%s\033[0m\n" "$1"; }

usage() {
  echo "Usage: $PROG_NAME <archive_file> [archive_file ...]"
  echo
  echo "Generate the BoringSSL exported-symbol prefix list from one or more"
  echo "static archives (.a files)."
  echo
  echo "Options:"
  echo "  -h, --help    Show this help message and exit."
  echo
  echo "Arguments:"
  echo "  archive_file  Path to a static library to extract symbols from."
  echo
  echo "Example:"
  echo "  $PROG_NAME /path/to/libcrypto.a /path/to/libssl.a"
  echo
  echo "Output:"
  echo "  <script_dir>/boringssl_symbols.txt"
}

input_files=()
while [[ "$#" -gt 0 ]]; do
  case "$1" in
    -h | --help)
      usage
      exit 0
      ;;
    -*)
      yellow_echo "Warning: unknown option: '$1'"
      ;;
    *)
      input_files+=("$1")
      ;;
  esac
  shift
done

if [[ "${#input_files[@]}" -eq 0 ]]; then
  red_echo "Error: no archive file specified"
  echo
  usage
  exit 1
fi

if ! command -v go >/dev/null 2>&1; then
  red_echo "Error: go command not found"
  exit 1
fi

static_libraries=()
for input_file in "${input_files[@]}"; do
  if [[ ! -f "$input_file" ]]; then
    red_echo "Error: input file not found: '$input_file'"
    exit 1
  fi

  # input_file_dir="$(cd -- "$(dirname "$input_file")" && pwd -P)"
  # input_file_name="$(basename "$input_file")"
  static_libraries+=("$(realpath "$input_file")")
done

boringssl_root="$PROG_DIR/../third_party/boringssl"
if [[ ! -d "$boringssl_root" ]]; then
  red_echo "Error: boringssl not found: '$boringssl_root'"
  exit 1
fi

boringssl_root="$(cd -- "$boringssl_root" && pwd -P)"
read_symbols_prog="$boringssl_root/util/read_symbols.go"
boringssl_symbols_output_file="$PROG_DIR/boringssl_symbols.txt"
gen_cmd=(
  go run "$read_symbols_prog"
  -out "$boringssl_symbols_output_file"
  "${static_libraries[@]}"
)

cd "$boringssl_root"
green_echo "Generating boringssl symbols from: ${static_libraries[*]}"
green_echo "${gen_cmd[*]}"
"${gen_cmd[@]}"
green_echo "Output file: $boringssl_symbols_output_file"
