#!/usr/bin/env python3
"""Classify a change's file list into CI lanes (roadmap: CI lane partitions).

`ci.yml`'s `changes` job already tells a docs-only PR from a code one so the
split platform builds can be skipped (`docs_re`, right above the step this
script is called from). This is the next cut of that same idea: which
*lanes* - core library, each platform, each satellite toolchain - actually
need to run, so a Windows-only change stops paying for ESP-IDF and Android.

    gh api --paginate "repos/$REPO/pulls/$PR/files" --jq '.[].filename' \\
      | python3 tools/ci/classify_changes.py >> "$GITHUB_OUTPUT"

    python3 tools/ci/classify_changes.py --force-all >> "$GITHUB_OUTPUT"

    ... | python3 tools/ci/classify_changes.py --satellites-direct >> "$GITHUB_OUTPUT"

Reads one path per line from stdin (repo-relative, the same shape `gh api
... --jq '.[].filename'` already produces) and prints `<lane>=true` or
`<lane>=false` for every lane, one per line - ready to append straight to
`$GITHUB_OUTPUT`, the same convention the `code` output next to it uses.
`--force-all` skips stdin entirely and marks every lane true, for `push` to
`main` and `merge_group`: a queued or direct-to-main run has no single PR
diff to read against, and the merge queue's whole point is catching what an
individual PR's own lane subset could not see.

`ci.yml` consumes these outputs to gate the core workflow, split platform
workflows, satellites and package workflows. See docs/ci-lanes.md for the
mapping, the fan-out rule, and why an unrecognised path lights every lane
rather than none of them.
"""

from __future__ import annotations

import argparse
import re
import sys
from collections.abc import Iterable
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "checks"))

import project_graph

# The projects of the tree, their lanes and what they ship: tools/checks/projects.json.
TABLE = project_graph.load_table()

# A project's tree lights the lanes its row of tools/checks/projects.json names. A path can land in
# more than one lane - apps/forge/ is windows AND linux AND macos, because it is one desktop
# program built and tested on all three, not three separate programs. A project that ships
# libraries as source (the ESP-IDF component's `ships`) lights its lanes for those too. What the
# table does not hold - the notices and packaging of the products, the tools and the build files -
# is listed here. Every prefix ends in "/" so that a differently-named sibling directory that
# merely starts with the same characters cannot accidentally match.
# A program's tests are beside it, and the Catch2 binaries among them are
# core's still, as they were in tests/: the Qt Quick suites that sat next to the windows stay with
# the program. A directory that holds both kinds names its Catch2 files by their test_ prefix.
APP_TESTS = (
    "apps/forge/cli/tests/", "apps/shared/media/tests/", "apps/shared/preferences/tests/",
    "apps/shared/project/tests/", "apps/hearth/engine/tests/", "apps/crucible/engine/tests/",
    "apps/forge/gui/tests/test_", "apps/hearth/ui/tests/test_hearth_controller.cpp",
    "apps/crucible/ui/tests/test_desktop_entries.cpp",
    "apps/crucible/ui/tests/test_translations.cpp",
)
EXTRA_PREFIXES: dict[str, tuple[str, ...]] = {
    "core": (
        "testdata/", "tools/fuzz/", "cmake/", "tools/checks/", "tools/ci/", "requirements/",
        *APP_TESTS,
    ),
    "windows": (
        "notices/forge/platform/windows/", "packaging/winget/",
        "packaging/conan/", "packaging/vcpkg-port/",
        "notices/crucible/", "notices/hearth/", "notices/fragments/", "notices/licences/",
    ),
    "linux": (
        "notices/forge/platform/linux/",
        "packaging/conan/", "packaging/vcpkg-port/",
        "notices/crucible/", "notices/hearth/", "notices/fragments/", "notices/licences/",
    ),
    "macos": (
        "notices/forge/platform/macos/", "packaging/homebrew/",
        "packaging/conan/", "packaging/vcpkg-port/",
        "notices/crucible/", "notices/hearth/", "notices/fragments/", "notices/licences/",
    ),
    # tools/packaging/ holds only pack_esp_component.py (the ESP-IDF
    # component/ESPHome workflow's own packaging step) - see docs/ci-lanes.md.
    # The libraries that script stages into the component (its STAGED_TREES) are the component's
    # `ships` in the table, and cmake/ and the root CMakeLists.txt (ESP_ROOT_FILES below) are
    # staged too: the run after a merge leaves a core change to the nightly run for every other
    # satellite, and these are the exception, because a change there is what breaks the package
    # and the QEMU images (a new tree missing from the pack list stopped the ESP-IDF configure on
    # 2026-09-29). The AC-4 trees are staged only for `--with-ac4` and stay with the nightly run.
    "esp": ("tools/packaging/", "cmake/"),
    # examples/python/ alongside bindings/python/ itself - the rest of examples/ is
    # plain C++, built by core, not this lane.
    "python": ("examples/python/",),
    "ci_self": (".github/workflows/", ".github/actions/", ".github/toolchain-versions.json"),
    # The product pages build no program: product-pages.yml publishes them.
    "docs": ("docs/", "product-pages/"),
}


def _lane_prefixes() -> dict[str, tuple[str, ...]]:
    prefixes: dict[str, list[str]] = {
        lane: list(EXTRA_PREFIXES.get(lane, ())) for lane in (*TABLE.lanes, "ci_self", "docs")
    }
    for project in TABLE.projects.values():
        trees = [project.path + "/", *(TABLE.projects[name].path + "/" for name in project.ships)]
        for lane in project.lanes:
            prefixes[lane].extend(trees)
    return {lane: tuple(found) for lane, found in prefixes.items()}


LANE_PREFIXES: dict[str, tuple[str, ...]] = _lane_prefixes()

# A library keeps its tests and fuzz targets beside its code:
# libs/<lib>/tests/ and libs/<lib>/fuzz/. They were outside src/, in tests/ and fuzz/, so a lane
# that names a library's own tree does not take them: a test-only change does not light the
# ESP-IDF lane.
LIBRARY_CONSUMERS = re.compile(r"^libs/[^/]+/(?:tests|fuzz)/")
# Crucible's Windows driver and Linux tray VM sit in apps/crucible/, which the three desktop lanes
# take whole; each is one platform's only (they were top-level trees of their own). Forge's five
# notice fragments were in a tree no lane named, so a change to one lit every lane, and still does:
# they are named here, among the fragments the desktop lanes take, to be left out of all three.
FORGE_FRAGMENTS = r"notices/fragments/(?:forge-|qt-linux|qt-macos|qt-windows)"
LANE_EXCLUDES: dict[str, re.Pattern[str]] = {
    # the Python examples are the python lane's, though the table puts examples/ in core
    "core": re.compile(r"^examples/python/"),
    "esp": LIBRARY_CONSUMERS,
    "windows": re.compile(rf"^(?:apps/crucible/linux/|{FORGE_FRAGMENTS})"),
    "linux": re.compile(rf"^(?:apps/crucible/windows/|{FORGE_FRAGMENTS})"),
    "macos": re.compile(rf"^(?:apps/crucible/(?:windows|linux)/|{FORGE_FRAGMENTS})"),
}

# Root-level files matched by exact name, not a directory prefix - a nested
# apps/*/CMakeLists.txt must light only its own app's lane (already covered
# by that app's prefix above), never core.
CORE_ROOT_FILES = ("CMakeLists.txt", "CMakePresets.json", "vcpkg.json")
# The root files the ESP-IDF component ships that a build reads (STAGED_FILES in
# tools/packaging/pack_esp_component.py; its LICENSE and README.md are documentation).
ESP_ROOT_FILES = ("CMakeLists.txt",)
DOCS_ROOT_FILES = ("LICENSE", "mkdocs.yml")
DOCS_SUFFIX = ".md"

# core fans out to every platform and language lane: a library change has to
# be validated everywhere it is built. npm is deliberately absent - see its
# comment in LANE_PREFIXES above.
CORE_FANOUT = ("windows", "linux", "macos", "android", "wasm", "esp", "rust", "python")

# The lanes for a toolchain other than the desktop platforms' own: each has its own
# build, its own runners and, mostly, its own slow tests. The run after a merge runs
# one of these only when a path in its own tree changed (`satellites_direct` below);
# a change to the core library reaches them in the nightly run, which lights every lane.
SATELLITES = ("android", "wasm", "esp", "rust", "python", "npm")

LANES = tuple(LANE_PREFIXES)


def classify(
    paths: Iterable[str], *, force_all: bool = False, satellites_direct: bool = False
) -> dict[str, bool]:
    """Return `{lane: bool}` for every lane in LANES.

    Two things make every lane true regardless of what actually matched: an
    empty path list (a manual dispatch, an API hiccup - the same "no list
    means build" rule `ci.yml`'s `code` output already applies) and any path
    this function does not recognise. A false skip is silent and wrong; a
    false build just costs a few extra minutes - see docs/ci-lanes.md.

    `satellites_direct` keeps the core fan-out away from SATELLITES: a lane
    among them is true only if a path in its own tree changed. The two cases
    above still light everything, so a workflow edit or an unknown path is
    proven everywhere.
    """
    if force_all:
        return dict.fromkeys(LANES, True)

    hits = dict.fromkeys(LANES, False)
    saw_path = False
    saw_unmatched = False
    for raw in paths:
        path = raw.strip()
        if not path:
            continue
        saw_path = True
        matched = False
        for lane, prefixes in LANE_PREFIXES.items():
            excluded = LANE_EXCLUDES.get(lane)
            if path.startswith(prefixes) and not (excluded and excluded.match(path)):
                hits[lane] = True
                matched = True
        # A file an excused edge reaches (a header of the ESP-IDF component that a library's tests
        # include) is also a change to the project that includes it.
        for includer in TABLE.reached_from(path):
            for lane in includer.lanes:
                hits[lane] = True
        if "/" not in path and path in CORE_ROOT_FILES:
            hits["core"] = True
            matched = True
        if "/" not in path and path in ESP_ROOT_FILES:
            hits["esp"] = True
        if path.endswith(DOCS_SUFFIX) or ("/" not in path and path in DOCS_ROOT_FILES):
            hits["docs"] = True
            matched = True
        if not matched:
            saw_unmatched = True

    if not saw_path or saw_unmatched or hits["ci_self"]:
        return dict.fromkeys(LANES, True)

    if hits["core"]:
        for lane in CORE_FANOUT:
            if not (satellites_direct and lane in SATELLITES):
                hits[lane] = True

    return hits


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--force-all", action="store_true",
        help="Mark every lane true without reading stdin (push to main, merge_group).",
    )
    parser.add_argument(
        "--satellites-direct", action="store_true",
        help="A satellite lane (android, wasm, esp, rust, python, npm) is true only when a "
        "path in its own tree changed, not through the core fan-out (the run after a merge).",
    )
    args = parser.parse_args(argv[1:])

    paths = [] if args.force_all else sys.stdin.read().splitlines()
    hits = classify(paths, force_all=args.force_all, satellites_direct=args.satellites_direct)

    for lane in sorted(hits):
        value = "true" if hits[lane] else "false"
        print(f"{lane}={value}")
        print(f"  {lane}: {value}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
