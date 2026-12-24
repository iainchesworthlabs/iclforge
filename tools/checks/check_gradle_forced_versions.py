#!/usr/bin/env python3
"""Hold each Android project's forced versions to its lockfile.

apps/*/android/app/build.gradle.kts forces patched versions of what the Android Gradle Plugin's own
tooling brings, and gradle.lockfile beside it records what each configuration resolves. Dependabot
moves a forced version and leaves the lockfile alone. The pull request's build stays green, because
the configurations that hold these modules are resolved only by the lint tool and by
connectedDebugAndroidTest, and the emulator job then fails on main and on every branch that has the
merge. This makes the mismatch a red static check on the pull request that brings it. Stdlib-only:

    python3 tools/checks/check_gradle_forced_versions.py [--root <repo>]

A lock line whose configurations are all `_internal-unified-test-platform-*` is not held to the
forced version: only a run against a device writes those (see the comment above resolutionStrategy
in apps/demos/android/app/build.gradle.kts). A forced module with no lock line is fine.

Exit 1 with one ::error:: line per mismatch, and also when no forced version is found at all, so a
moved tree cannot pass by checking nothing.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

BUILD_FILES = "apps/*/android/app/build.gradle.kts"
DEVICE_ONLY_PREFIX = "_internal-unified-test-platform"

COMMENT = re.compile(r"//[^\n]*")
FORCE_BLOCK = re.compile(r"\bforce\s*\((.*?)\)", re.DOTALL)
COORDINATE = re.compile(r'"([^":\s]+:[^":\s]+):([^":\s]+)"')


def forced_versions(build_text: str) -> dict[str, str]:
    """The `group:name` to version map of every force(...) call."""
    forced: dict[str, str] = {}
    for block in FORCE_BLOCK.findall(COMMENT.sub("", build_text)):
        forced.update(COORDINATE.findall(block))
    return forced


def mismatches(build_text: str, lock_text: str) -> list[tuple[int, str, str, str]]:
    """(lock line number, module, locked version, forced version) for each line that differs."""
    forced = forced_versions(build_text)
    found = []
    for number, line in enumerate(lock_text.splitlines(), start=1):
        coordinate, separator, configurations = line.partition("=")
        parts = coordinate.split(":")
        if line.startswith("#") or not separator or len(parts) != 3:
            continue
        module, locked = ":".join(parts[:2]), parts[2]
        if module not in forced or locked == forced[module]:
            continue
        if all(c.startswith(DEVICE_ONLY_PREFIX) for c in configurations.split(",")):
            continue
        found.append((number, module, locked, forced[module]))
    return found


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    root = parser.parse_args(argv[1:]).root

    checked = 0
    failed = False
    for build in sorted(root.glob(BUILD_FILES)):
        build_text = build.read_text(encoding="utf-8")
        checked += len(forced_versions(build_text))
        lock = build.with_name("gradle.lockfile")
        name = lock.relative_to(root).as_posix()
        if not lock.is_file():
            print(f"::error file={name}::the lockfile is missing")
            failed = True
            continue
        project = build.parent.parent.relative_to(root).as_posix()
        for number, module, locked, forced in mismatches(
            build_text, lock.read_text(encoding="utf-8")
        ):
            print(
                f"::error file={name},line={number}::{module} is locked at {locked} and forced to "
                f"{forced}. In {project}, run: ./gradlew :app:dependencies --write-locks"
            )
            failed = True
    if checked == 0:
        print(f"::error::no forced version found in {BUILD_FILES}")
        return 1
    if not failed:
        print(f"{checked} forced versions agree with their lockfiles")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
