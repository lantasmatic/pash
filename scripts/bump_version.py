#!/usr/bin/env python3
"""Update the pash project version and commit only CMakeLists.txt."""

import argparse
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
CMAKE = ROOT / "CMakeLists.txt"
PROJECT_VERSION = re.compile(r"(?im)^[ \t]*project\s*\(\s*\S+\s+VERSION\s+([^\s)]+)")


def parse_version(value: str) -> tuple[int, int, int]:
    # Match the updater's three unsigned components, without leading zeroes.
    parts = value.split(".")
    if len(parts) != 3 or not all(
        re.fullmatch(r"0|[1-9][0-9]{0,9}", part) for part in parts
    ):
        raise ValueError(
            "expected MAJOR.MINOR.PATCH without leading zeroes, e.g. 1.4.0"
        )
    major, minor, patch = map(int, parts)
    numbers = (major, minor, patch)
    if max(numbers) > 0xFFFFFFFF:
        raise ValueError(
            "each version component must fit in an unsigned 32-bit integer"
        )
    return numbers


def bump(version: str) -> None:
    new = parse_version(version)
    status = subprocess.check_output(
        ["git", "status", "--porcelain", "--", CMAKE.name], cwd=ROOT
    )
    if status:
        raise ValueError(
            "CMakeLists.txt has pending changes. Commit or stash them first."
        )

    original = CMAKE.read_bytes()
    text = original.decode("utf-8")
    matches = list(PROJECT_VERSION.finditer(text))
    if len(matches) != 1:
        raise ValueError("expected exactly one project VERSION in CMakeLists.txt")
    match = matches[0]
    current = match.group(1)
    if new <= parse_version(current):
        raise ValueError(f"new version must be greater than {current}")

    start, end = match.span(1)
    updated = (text[:start] + version + text[end:]).encode("utf-8")
    CMAKE.write_bytes(updated)
    try:
        subprocess.run(
            [
                "git",
                "commit",
                "--only",
                "-m",
                f"🏷️bump version to {version}",
                "--",
                CMAKE.name,
            ],
            cwd=ROOT,
            check=True,
        )
    except (OSError, subprocess.CalledProcessError):
        # Preserve any edits made by a hook while the commit was running.
        if CMAKE.read_bytes() == updated:
            CMAKE.write_bytes(original)
        raise


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version", metavar="MAJOR.MINOR.PATCH")
    args = parser.parse_args()
    try:
        bump(args.version)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")
