#!/usr/bin/env python3
import argparse
import logging
import os
import re
import shlex
import subprocess
import sys
from functools import partial

_CURRENT_PROG_DIR = os.path.dirname(os.path.realpath(__file__))
_THIRD_PARTY_DIR = os.path.join(os.path.dirname(_CURRENT_PROG_DIR),
                                "third_party")
_VERSIONS_FILE = os.path.join(_THIRD_PARTY_DIR, "README.md")

_SHORT_COMMIT_LENGTH = 9

# Libraries tracked on a branch instead of the latest release tag.
BRANCH_TRACKED = {
  "websocketpp": "develop",
}

# Optional pattern a tag must match to count as a release tag.
TAG_PATTERNS = {
  "boringssl": r"^\d+\.\d+\.\d+$",
}

# Tags ending with a pre-release marker are not release tags. The marker must
# not be the tail of another word, so a tag such as "x-src" is a release tag.
_PRERELEASE_PATTERN = re.compile(
  r"(?<![a-z])(alpha|beta|rc|pre|preview|dev|snapshot|canary|m|milestone"
  r"|nightly|experimental)[-._]?\d*$", re.IGNORECASE)


class _GitError(Exception):
  pass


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
    description=("Update all dependencies under third_party/ and sync the "
                 "recorded versions."),
    epilog=("Example:\n"
            "  %(prog)s --dry-run\n"),
    formatter_class=argparse.RawDescriptionHelpFormatter)
  parser.add_argument("-n",
                      "--dry-run",
                      action="store_true",
                      help="Show the targets without changing anything")
  return parser.parse_args()


def _run_git(repo, *args):
  cmd = ["git", "-C", repo, *args]
  try:
    return subprocess.run(cmd, check=True, capture_output=True,
                          text=True).stdout
  except subprocess.CalledProcessError as e:
    stderr = (e.stderr or "").strip()
    raise _GitError(f"Command failed: {shlex.join(cmd)}\n{stderr}") from e


def _list_repositories():
  repos = []
  for name in sorted(os.listdir(_THIRD_PARTY_DIR)):
    path = os.path.join(_THIRD_PARTY_DIR, name)
    # Loose files such as the versions file are not dependencies.
    if not os.path.isdir(path):
      continue
    if os.path.exists(os.path.join(path, ".git")):
      repos.append((name, path))
    else:
      logging.info("Skipping '%s': not a git repository", path)
  return repos


def _find_latest_tag(repo, name):
  output = _run_git(repo, "ls-remote", "--tags", "--sort=-v:refname", "origin")
  tag_pattern = re.compile(TAG_PATTERNS.get(name, r""))
  for line in output.splitlines():
    ref = line.split("\t")[-1]
    if not ref.startswith("refs/tags/") or ref.endswith("^{}"):
      continue
    tag = ref[len("refs/tags/"):]
    if not tag_pattern.search(tag) or _PRERELEASE_PATTERN.search(tag):
      continue
    return tag
  return None


def _resolve_target(name, repo):
  # Returns the checkout target and the text to record, or None to skip.
  if name in BRANCH_TRACKED:
    branch = BRANCH_TRACKED[name]
    ref = f"refs/heads/{branch}"
    output = _run_git(repo, "ls-remote", "origin", ref).split()
    if not output:
      logging.warning("%s: branch '%s' not found on '%s', skipped", name,
                      branch, "origin")
      return None
    short_commit = output[0][:_SHORT_COMMIT_LENGTH]
    return output[0], f"`{branch}` @ `{short_commit}`"
  tag = _find_latest_tag(repo, name)
  if tag is None:
    logging.warning("%s: no release tag found, skipped", name)
    return None
  return tag, f"`{tag}`"


def _describe_head(repo):
  # Exact tag on HEAD when there is one, otherwise the abbreviated commit.
  tags = _run_git(repo, "tag", "--points-at", "HEAD").split()
  if tags:
    return ", ".join(f"`{tag}`" for tag in tags)
  short_commit = _run_git(repo, "rev-parse", f"--short={_SHORT_COMMIT_LENGTH}",
                          "HEAD").strip()
  return f"`{short_commit}`"


def _row_pattern(name):
  # Row shape: | `name/` | [Library](url) | `version` | Usage |
  return re.compile(
    r"^(\| `" + re.escape(name) + r"/` \| [^|\n]* \| )[^|\n]*( \|)",
    re.MULTILINE)


def _replace_version(version, match):
  return match.group(1) + version + match.group(2)


def _check_versions_file(names):
  with open(_VERSIONS_FILE, "r", encoding="utf-8") as f:
    content = f.read()
  missing = [n for n in names if len(_row_pattern(n).findall(content)) != 1]
  if missing:
    logging.error("Expected exactly one row per library in '%s', missing: %s",
                  _VERSIONS_FILE, ", ".join(missing))
    sys.exit(1)
  return content


def _sync_versions_file(content, updates, dry_run):
  for name, version in updates.items():
    content = _row_pattern(name).sub(partial(_replace_version, version),
                                     content)
  if dry_run:
    logging.info("Dry run: '%s' left unchanged", _VERSIONS_FILE)
  else:
    with open(_VERSIONS_FILE, "w", encoding="utf-8") as f:
      f.write(content)
    logging.info("Updated '%s'", _VERSIONS_FILE)


def _sync_nested_submodules(repo):
  # Keep nested submodules consistent with the checked-out commit.
  _run_git(repo, "submodule", "update", "--init", "--recursive")


def _rollback_repository(name, repo, commit):
  try:
    _run_git(repo, "checkout", "--detach", commit)
  except _GitError as e:
    logging.error("%s: failed to restore the previous commit\n%s", name, e)
    return
  try:
    _sync_nested_submodules(repo)
  except _GitError as e:
    logging.error(
      "%s: restored the previous commit, but failed to restore nested "
      "submodules\n%s", name, e)


def _update_repository(name, repo, dry_run):
  # Returns the text to record, or None when the repository is skipped.
  previous_commit = None
  try:
    resolved = _resolve_target(name, repo)
    if resolved is None:
      return None
    target, version = resolved
    logging.info("%s: %s -> %s", name, _describe_head(repo), version)
    local_changes = _run_git(repo, "status", "--porcelain",
                             "--untracked-files=no").strip()
    if local_changes:
      if dry_run:
        logging.warning("%s: has local changes and will be skipped", name)
      else:
        logging.warning("%s: skipped, it has local changes", name)
      return None
    if dry_run:
      return version
    previous_commit = _run_git(repo, "rev-parse", "HEAD").strip()
    _run_git(repo, "fetch", "--force", "--tags", "--prune", "origin")
    _run_git(repo, "checkout", "--detach", target)
    _sync_nested_submodules(repo)
    return version
  except _GitError as e:
    logging.warning("%s: update failed, skipped\n%s", name, e)
    if previous_commit is not None:
      _rollback_repository(name, repo, previous_commit)
    return None


def main():
  _setup_logger()
  args = _parse_arguments()

  repos = _list_repositories()
  if not repos:
    logging.warning("No dependency repositories found under '%s'",
                    _THIRD_PARTY_DIR)
    return
  content = _check_versions_file([name for name, _ in repos])

  updates = {}
  for name, repo in repos:
    version = _update_repository(name, repo, args.dry_run)
    if version is not None:
      updates[name] = version
  if updates:
    _sync_versions_file(content, updates, args.dry_run)


if __name__ == "__main__":
  main()
