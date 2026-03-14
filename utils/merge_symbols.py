#!/usr/bin/env python3
import argparse
import os
import sys


def parse_arguments():
  parser = argparse.ArgumentParser(
    description="Merge lines from two files (union)")
  parser.add_argument("file1", help="Path to the first input file")
  parser.add_argument("file2", help="Path to the second input file")
  parser.add_argument("output_file", help="Path to the output file")
  return parser.parse_args()


def main():
  args = parse_arguments()

  input1 = os.path.abspath(args.file1)
  input2 = os.path.abspath(args.file2)
  output = os.path.abspath(args.output_file)

  if output in (input1, input2):
    print("Error: Output file cannot be the same as input files.",
          file=sys.stderr)
    sys.exit(1)

  lines = set()

  # Read first file
  try:
    with open(input1, "r", encoding="utf-8") as f:
      for line in f:
        stripped = line.strip()
        if stripped:
          lines.add(stripped)
  except FileNotFoundError:
    print(f"Error: File not found: {input1}", file=sys.stderr)
    sys.exit(1)
  except Exception as e:
    print(f"Error reading {input1}: {e}", file=sys.stderr)
    sys.exit(1)

  # Read second file
  try:
    with open(input2, "r", encoding="utf-8") as f:
      for line in f:
        stripped = line.strip()
        if stripped:
          lines.add(stripped)
  except FileNotFoundError:
    print(f"Error: File not found: {input2}", file=sys.stderr)
    sys.exit(1)
  except Exception as e:
    print(f"Error reading {input2}: {e}", file=sys.stderr)
    sys.exit(1)

  # Write sorted unique lines to output file
  try:
    with open(output, "w", encoding="utf-8") as f:
      for line in sorted(lines):
        f.write(line + "\n")
    print(f"Successfully merged {len(lines)} unique lines into {output}")
  except IOError as e:
    print(f"Error writing to output file: {e}", file=sys.stderr)
    sys.exit(1)


if __name__ == "__main__":
  main()
