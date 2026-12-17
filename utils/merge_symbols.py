#!/usr/bin/env python3
import argparse
import logging
import os
import sys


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
    description="Merge lines from one or more files",
    epilog=("Example:\n"
            "  %(prog)s -o /path/to/symbols_universal.txt "
            "/path/to/symbols_arm64.txt /path/to/symbols_x86_64.txt\n"),
    formatter_class=argparse.RawDescriptionHelpFormatter)
  parser.add_argument("-o", "--output", required=True, help="Output file")
  parser.add_argument("inputs", nargs="+", help="One or more input files")
  return parser.parse_args()


def _read_lines(input_file):
  # Blank lines are dropped; whitespace is stripped from both ends.
  with open(input_file, "r", encoding="utf-8") as f:
    return {line for line in map(str.strip, f) if line}


def main():
  _setup_logger()
  args = _parse_arguments()

  inputs = list(dict.fromkeys(os.path.realpath(i) for i in args.inputs))
  output = os.path.realpath(args.output)

  if output in inputs:
    logging.error("Output file cannot be the same as input files.")
    sys.exit(1)

  lines = set()
  try:
    for input_file in inputs:
      lines |= _read_lines(input_file)
    with open(output, "w", encoding="utf-8") as f:
      f.writelines(f"{line}\n" for line in sorted(lines))
  except FileNotFoundError as e:
    logging.error("File not found: %s", e.filename)
    sys.exit(1)
  except (OSError, UnicodeDecodeError) as e:
    logging.error("Failed to merge: %s", e)
    sys.exit(1)

  logging.info("Successfully merged %d unique lines into %s", len(lines),
               output)


if __name__ == "__main__":
  main()
