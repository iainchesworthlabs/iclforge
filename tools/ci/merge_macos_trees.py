#!/usr/bin/env python3
"""Merge an arm64 and an x86_64 macOS install tree into one universal tree.

_build.yml's package-macos-universal job runs it once for each package of a release:

    python3 tools/ci/merge_macos_trees.py arm64/ x64/ merged/ \\
        --program bin/forge --app forge-gui.app

A Mach-O file that both trees have is joined with `lipo -create`. Any other file must be the same in
both trees, because a difference there means that one build did something the other did not
(--allow-differences keeps the x86_64 file and says so, for the best-effort library archive).

A symbolic link stays a link, and a file keeps its permissions. Both are what a bundle needs: an app
whose executable has no execute permission does not start, and codesign refuses a framework whose
Versions/Current is a directory ("bundle format is ambiguous"). The two trees must therefore arrive
as a tar file, because actions/upload-artifact keeps neither. The images of v0.10.0-beta.1 and
v0.11.0-beta.1 were made without that. In the second, all 540 files have mode 0644 and there is no
link. So --program and --app check the result, and a tree without them fails here.

LIPO names another lipo, which lets the tests run on Linux with llvm-lipo.
"""

from __future__ import annotations

import argparse
import filecmp
import os
import shutil
import stat
import subprocess
import sys
import tempfile
from pathlib import Path

ARCHITECTURES = {"arm64", "x86_64"}
# Thin and universal Mach-O, and the static archive, which lipo also joins. Read here and not asked
# of lipo, so that a text file costs no process.
MAGICS = (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe", b"\xca\xfe\xba\xbf", b"!<arch>\n")


def lipo(*arguments: str) -> str:
    """Run lipo and return what it printed. CalledProcessError if it refuses."""
    command = [os.environ.get("LIPO", "lipo"), *arguments]
    return subprocess.run(command, check=True, capture_output=True, text=True).stdout


def architectures(path: Path) -> set[str]:
    """The architectures of a Mach-O file, or an empty set for any other file."""
    with path.open("rb") as file:
        head = file.read(8)
    if not head.startswith(MAGICS):
        return set()
    try:
        return set(lipo(str(path), "-archs").split())
    except subprocess.CalledProcessError:
        return (
            set()
        )  # an archive of no Mach-O members, or a Java class, which shares a magic number


def same_code(a: Path, b: Path) -> bool:
    """Whether two Mach-O files are equal without their signatures, which each install writes."""
    if filecmp.cmp(a, b, shallow=False):
        return True
    codesign = shutil.which("codesign")
    if codesign is None:
        return False
    with tempfile.TemporaryDirectory() as directory:
        copies = [Path(directory, "a"), Path(directory, "b")]
        for source, copy in zip((a, b), copies, strict=True):
            shutil.copy(source, copy)
            subprocess.run(
                [codesign, "--remove-signature", str(copy)], check=False, capture_output=True
            )
        return filecmp.cmp(*copies, shallow=False)


def merge_file(name: str, arm64: Path, x64: Path, merged: Path) -> str | None:
    """Merge one file of both trees. `merged` is a copy of `x64`. Returns a problem, or None."""
    a, x = architectures(arm64), architectures(x64)
    if not a or not x:
        if filecmp.cmp(arm64, x64, shallow=False):
            return None
        return f"{name} differs between the two trees, and is not a Mach-O file in both"
    if a == x:
        # Qt has files of one architecture in both installs (libworkerscriptplugin.dylib), and lipo
        # refuses to join two files of the same architecture.
        if not same_code(arm64, x64):
            print(
                f"::warning::{name} is {' '.join(sorted(a))} in both trees and its code differs - "
                "the x86_64 tree's file is kept"
            )
    elif a > x:
        shutil.copy2(arm64, merged)
    elif not x > a:
        lipo("-create", str(arm64), str(x64), "-output", str(merged))
        shutil.copymode(x64, merged)
    return None


def merge(arm64: Path, x64: Path, merged: Path, allow_differences: bool = False) -> list[str]:
    """Write the merged tree and return the problems that must stop a release."""
    shutil.copytree(x64, merged, symlinks=True)
    problems: list[str] = []
    for root, directories, files in os.walk(arm64):
        for entry in sorted(directories + files):
            a = Path(root, entry)
            relative = a.relative_to(arm64)
            name = relative.as_posix()
            x, m = x64 / relative, merged / relative
            if "_CodeSignature" in relative.parts:
                continue  # hashes of one build's files; the job signs the merged bundle again
            if not os.path.lexists(x):
                if a.is_dir() and not a.is_symlink():
                    m.mkdir(parents=True, exist_ok=True)
                    continue
                print(f"::warning::{name} is in the arm64 tree only")
                shutil.copy2(a, m, follow_symlinks=False)
            elif a.is_symlink() or x.is_symlink():
                if not (a.is_symlink() and x.is_symlink() and os.readlink(a) == os.readlink(x)):
                    problems.append(f"{name} is not the same symbolic link in both trees")
            elif a.is_dir() != x.is_dir():
                problems.append(f"{name} is a directory in one tree only")
            elif a.is_file():
                problem = merge_file(name, a, x, m)
                if problem and allow_differences:
                    print(f"::warning::{problem} - the x86_64 tree's file is kept")
                elif problem:
                    problems.append(problem)
    return problems


def check_program(merged: Path, name: str) -> list[str]:
    """What stops a program of the merged tree from running on both kinds of Mac."""
    path = merged / name
    if not path.is_file():
        return [f"{name} is missing"]
    problems = []
    missing = ARCHITECTURES - architectures(path)
    if missing:
        problems.append(f"{name} has no {' or '.join(sorted(missing))} code")
    if not path.stat().st_mode & stat.S_IXUSR:
        problems.append(f"{name} has no execute permission")
    return problems


def check_app(merged: Path, name: str) -> list[str]:
    """What stops an app bundle from starting: its executable, its Qt, its frameworks' shape."""
    contents = merged / name / "Contents"
    problems = check_program(merged, f"{name}/Contents/MacOS/{Path(name).stem}")
    frameworks = sorted((contents / "Frameworks").glob("*.framework"))
    if not any(framework.name == "QtCore.framework" for framework in frameworks):
        problems.append(f"{name} has no QtCore.framework")
    for framework in frameworks:
        shown = framework.relative_to(merged).as_posix()
        if (framework / "Versions").is_dir() and not (
            framework / "Versions" / "Current"
        ).is_symlink():
            problems.append(f"{shown}/Versions/Current is not a symbolic link")
        binary = framework / framework.stem
        if binary.is_file():
            missing = ARCHITECTURES - architectures(binary)
            if missing:
                problems.append(f"{shown} has no {' or '.join(sorted(missing))} code")
    return problems


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Merge two macOS install trees into a universal one."
    )
    parser.add_argument("arm64", type=Path)
    parser.add_argument("x64", type=Path)
    parser.add_argument("merged", type=Path, help="the tree to write, which must not exist")
    parser.add_argument(
        "--program", action="append", default=[], help="a program the result must hold"
    )
    parser.add_argument(
        "--app", action="append", default=[], help="an app bundle the result must hold"
    )
    parser.add_argument("--allow-differences", action="store_true")
    options = parser.parse_args(argv)

    problems = merge(options.arm64, options.x64, options.merged, options.allow_differences)
    for name in options.program:
        problems += check_program(options.merged, name)
    for name in options.app:
        problems += check_app(options.merged, name)
    for problem in problems:
        print(f"::error::{problem}")
    if problems:
        return 1
    print(f"ok: {options.merged} is a universal tree")
    return 0


if __name__ == "__main__":
    sys.exit(main())
