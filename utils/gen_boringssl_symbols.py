#!/usr/bin/env python3
import argparse
import logging
import os
import shlex
import shutil
import subprocess
import sys

_CURRENT_PROG_DIR = os.path.dirname(os.path.realpath(__file__))


# https://www.lihaoyi.com/post/BuildyourownCommandLinewithANSIescapecodes.html#256-colors
# https://en.wikipedia.org/wiki/ANSI_escape_code
class _ColoredFormatter(logging.Formatter):
  _COLOR_CYAN = "\x1b[36;1m"
  _COLOR_GREEN = "\x1b[32;1m"
  _COLOR_YELLOW = "\x1b[33;1m"
  _COLOR_RED = "\x1b[31;1m"
  _COLOR_RESET = "\x1b[0m"

  def __init__(self, fmt, date_fmt, use_color=True):
    super().__init__(fmt, date_fmt)
    self._use_color = use_color

    self._level_colors = {
      logging.DEBUG: self._COLOR_CYAN,
      logging.INFO: self._COLOR_GREEN,
      logging.WARNING: self._COLOR_YELLOW,
      logging.ERROR: self._COLOR_RED,
      logging.CRITICAL: self._COLOR_RED
    }

  def format(self, record):
    if not self._use_color:
      return super().format(record)
    level_color = self._level_colors.get(record.levelno, self._COLOR_RESET)
    original_levelname = record.levelname
    record.levelname = f"{level_color}{original_levelname}{self._COLOR_RESET}"
    try:
      return super().format(record)
    finally:
      record.levelname = original_levelname


def _setup_logger():
  console_logger = logging.StreamHandler()
  console_logger.setFormatter(
    _ColoredFormatter("[%(asctime)s] %(levelname)s %(message)s",
                      date_fmt="%Y-%m-%d %H:%M:%S",
                      use_color=sys.stderr.isatty()))
  logging.basicConfig(handlers=[console_logger], level=logging.INFO)


def _parse_arguments():
  parser = argparse.ArgumentParser(
    description=("Generate the BoringSSL exported-symbol prefix list from "
                 "one or more static archives (.a files)."),
    epilog=("Example:\n"
            "  %(prog)s -o /path/to/boringssl_symbols.txt "
            "/path/to/libcrypto.a /path/to/libssl.a\n"),
    formatter_class=argparse.RawDescriptionHelpFormatter)
  parser.add_argument("-o",
                      "--output",
                      metavar="<file>",
                      required=True,
                      help="Output file")
  parser.add_argument("archive_files",
                      nargs="+",
                      help=("One or more static libraries (.a files) "
                            "to extract symbols from"))
  return parser.parse_args()


def main():
  _setup_logger()
  args = _parse_arguments()

  if shutil.which("go") is None:
    logging.error("go command not found")
    sys.exit(1)

  static_libraries = []
  for input_file in args.archive_files:
    if not os.path.exists(input_file):
      logging.error("Input file not found: '%s'", input_file)
      sys.exit(1)
    if not os.path.isfile(input_file):
      logging.error("Input file is not a regular file: '%s'", input_file)
      sys.exit(1)
    real_path = os.path.realpath(input_file)
    if real_path not in static_libraries:
      static_libraries.append(real_path)

  output_file = os.path.realpath(args.output)

  boringssl_root = os.path.join(_CURRENT_PROG_DIR, "..", "third_party",
                                "boringssl")
  if not os.path.isdir(boringssl_root):
    logging.error("boringssl not found: '%s'", boringssl_root)
    sys.exit(1)
  boringssl_root = os.path.realpath(boringssl_root)

  read_symbols_prog = os.path.join(boringssl_root, "util", "read_symbols.go")
  gen_cmd = [
    "go", "run", read_symbols_prog, "-out", output_file, *static_libraries
  ]

  logging.info("Generating boringssl symbols from: %s",
               " ".join(static_libraries))
  logging.info("%s", shlex.join(gen_cmd))
  try:
    subprocess.run(gen_cmd, cwd=boringssl_root, check=True)
  except subprocess.CalledProcessError as e:
    sys.exit(e.returncode)
  logging.info("Output file: %s", output_file)


if __name__ == "__main__":
  main()
