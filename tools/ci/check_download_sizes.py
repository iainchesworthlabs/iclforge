#!/usr/bin/env python3
"""Watches the size of what people download: the release packages and the browser modules.

    check_download_sizes.py release --dir release-artifacts --previous previous.json
    check_download_sizes.py wasm --dir build/config-wasm-emscripten/bin

`release` compares each package with the same package of the previous release, whose asset list
`--previous` holds (`gh api repos/{owner}/{repo}/releases/tags/<tag>`). GitHub keeps the sizes of
every release, so there is no history of our own to store. It never fails a release: a package that
grew by both more than 10% and more than 256 KiB is a warning, because the reason is often a good
one (a Qt module, a codec), but somebody must have seen it.

`wasm` holds each module to a limit on its size after gzip, which is what a browser fetches, and
fails above it. If a feature is worth the bytes, raise the limit in the same change.

Both write a table to $GITHUB_STEP_SUMMARY where there is one, and to the output.
"""

from __future__ import annotations

import argparse
import gzip
import json
import os
import re
import sys
from pathlib import Path

GROWTH_FRACTION = 0.10
GROWTH_BYTES = 256 * 1024

# What a person installs or flashes. The checksums, signatures and SBOMs beside them, the debug
# symbols of the firmware and the split image that its update takes are not that.
PACKAGE = re.compile(r"\.(deb|rpm|tar\.gz|zip|exe|dmg|AppImage|apk|bin)$")
NOT_A_DOWNLOAD = re.compile(r"-(elf|parts)\.zip$")

# A version in a file name: v0.15.0-beta.1, 0.15.0-beta.1, 0.15.0, and an RPM's 0.15.0-1.
VERSION = re.compile(r"v?\d+\.\d+\.\d+([-.](alpha|beta|rc)\.\d+)?(-\d+(?=\.))?")

# KiB after gzip -9. Emscripten 7.0.5 gave 317, 272, 698 and 208 KiB on 2026-12-31.
WASM_LIMITS_KIB = {
    "wasm_decode_demo/iclforge_decode.wasm": 365,
    "wasm_encode_demo/iclforge_encode.wasm": 315,
    "wasm_ac4_demo/iclforge_ac4.wasm": 800,
    "wasm_truehd_demo/iclforge_truehd.wasm": 275,
    "wasm_ac3_module/iclforge_ac3.wasm": 310,
}


def key_of(name: str) -> str:
    """The name without its version, which is what stays the same from release to release."""
    return VERSION.sub("*", name)


def is_download(name: str) -> bool:
    return bool(PACKAGE.search(name)) and not NOT_A_DOWNLOAD.search(name)


def by_key(sizes: dict[str, int]) -> dict[str, int]:
    return {key_of(name): size for name, size in sizes.items() if is_download(name)}


def grew_too_much(now: int, before: int) -> bool:
    return now - before > GROWTH_BYTES and now > before * (1 + GROWTH_FRACTION)


def mib(size: int) -> str:
    return f"{size / (1024 * 1024):.1f}"


def compare_release(now: dict[str, int], before: dict[str, int]) -> tuple[list[str], list[str]]:
    """The table's lines and the warnings, for two {file name: bytes}."""
    current, previous = by_key(now), by_key(before)
    lines = ["| Package | Before (MiB) | Now (MiB) | Change |", "|---|---|---|---|"]
    warnings = []
    for key in sorted(current):
        size = current[key]
        old = previous.get(key)
        if not old:
            lines.append(f"| `{key}` | | {mib(size)} | new |")
            continue
        change = 100.0 * (size - old) / old
        lines.append(f"| `{key}` | {mib(old)} | {mib(size)} | {change:+.1f}% |")
        if grew_too_much(size, old):
            warnings.append(f"{key} grew by {change:.0f}%, from {mib(old)} to {mib(size)} MiB")
    for key in sorted(set(previous) - set(current)):
        lines.append(f"| `{key}` | {mib(previous[key])} | | not in this release |")
    return lines, warnings


def check_wasm(directory: Path) -> tuple[list[str], list[str]]:
    lines = ["| Module | Raw (KiB) | gzip (KiB) | Limit (KiB) |", "|---|---|---|---|"]
    errors = []
    for name, limit in WASM_LIMITS_KIB.items():
        path = directory / name
        if not path.is_file():
            errors.append(f"{name} is not in {directory}")
            continue
        data = path.read_bytes()
        packed = len(gzip.compress(data, compresslevel=9, mtime=0)) / 1024
        lines.append(f"| `{name}` | {len(data) / 1024:.0f} | {packed:.0f} | {limit} |")
        if packed > limit:
            errors.append(f"{name} is {packed:.0f} KiB after gzip, over its limit of {limit} KiB. "
                          "Find what grew, or raise the limit in tools/ci/check_download_sizes.py")
    return lines, errors


def report(title: str, lines: list[str]) -> None:
    text = f"### {title}\n\n" + "\n".join(lines) + "\n"
    print(text)
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as out:
            out.write(text)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    release = commands.add_parser("release")
    release.add_argument("--dir", type=Path, required=True)
    release.add_argument("--previous", type=Path, required=True)
    wasm = commands.add_parser("wasm")
    wasm.add_argument("--dir", type=Path, required=True)
    args = parser.parse_args(argv)

    if args.command == "release":
        before = json.loads(args.previous.read_text(encoding="utf-8"))
        lines, warnings = compare_release(
            {path.name: path.stat().st_size for path in args.dir.iterdir() if path.is_file()},
            {asset["name"]: asset["size"] for asset in before["assets"]})
        report(f"Download sizes against {before['tag_name']}", lines)
        for warning in warnings:
            print(f"::warning title=Download size::{warning}")
        return 0

    lines, errors = check_wasm(args.dir)
    report("Browser module sizes", lines)
    for error in errors:
        print(f"::error title=Browser module size::{error}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
