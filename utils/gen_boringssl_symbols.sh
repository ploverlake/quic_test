#!/bin/bash
set -euo pipefail

PROG_DIR="$(cd -- "$(dirname "$0")" && pwd -P)"

GO_PROG="$(command -v go)"
if [ ! -x "$GO_PROG" ]; then
  echo "go command not found"
  exit 1
fi

green_echo() { printf "\033[32m%s\033[0m\n" "$1"; }
red_echo() { printf "\033[31m%s\033[0m\n" "$1"; }

ARCHIVE_FILES=()
for archive_file in "$@"; do
  if [ ! -f "$archive_file" ]; then
    red_echo "Archive file not found: $archive_file"
    exit 1
  fi

  archive_file_dir="$(cd -- "$(dirname "$archive_file")" && pwd -P)"
  archive_file_name="$(basename "$archive_file")"

  ARCHIVE_FILES+=("$archive_file_dir/$archive_file_name")
done

BORINGSSL_ROOT="$PROG_DIR/../third_party/boringssl"
BORINGSSL_ROOT="$(cd -- "$BORINGSSL_ROOT" && pwd -P)"
READ_SYMBOLS_PROG="$BORINGSSL_ROOT/util/read_symbols.go"
BORINGSSL_SYMBOLS_FILE="$PROG_DIR/boringssl_symbols.txt"

cd "$BORINGSSL_ROOT"
green_echo "Generating boringssl symbols from: ${ARCHIVE_FILES[*]}"
green_echo "Output file: $BORINGSSL_SYMBOLS_FILE"
"$GO_PROG" run "$READ_SYMBOLS_PROG" -out "$BORINGSSL_SYMBOLS_FILE" "${ARCHIVE_FILES[@]}"
