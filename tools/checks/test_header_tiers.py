"""Every installed header has a stability tier, and can be compiled where it is installed.

docs/library/api-stability.md's table says which headers the v1.0.0 promise covers. A header that
is installed and not in the table has no answer, and one that includes a header of detail/, which
is not installed, does not compile for a consumer. stdlib only: this reads the tree and the page.
"""

from __future__ import annotations

import re
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PAGE = ROOT / "docs" / "library" / "api-stability.md"
TIERS = ("Public", "Experimental", "Internal", "Diagnostic", "In-tree only")

# The libraries that cmake/InstallLibrary.cmake installs, by the name of their directory in libs/.
_INSTALL = re.compile(r"^\s*iclforge_install_library\((\w+)", re.M)
_EXCLUDE = re.compile(r"EXCLUDE (iclforge/[\w/.]+)")


def installed_headers() -> dict[str, Path]:
    """Include path -> file, for each header that is installed when every option is on."""
    rules = (ROOT / "cmake" / "InstallLibrary.cmake").read_text(encoding="utf-8")
    libraries = {"ac3", *_INSTALL.findall(rules)}
    left_out = set(_EXCLUDE.findall(rules))
    listed = subprocess.run(
        ["git", "ls-files", "--cached", "--others", "--exclude-standard", "--", "libs/*/include/*"],
        cwd=ROOT,
        check=True,
        capture_output=True,
        text=True,
    ).stdout.splitlines()
    headers = {}
    for name in listed:
        library, path = re.fullmatch(r"libs/(\w+)/include/(.+)", name).groups()
        path = path.removesuffix(".in")
        if library not in libraries or "/detail/" in path or path in left_out:
            continue
        if path.endswith((".hpp", ".h")) and (ROOT / name).is_file():
            headers[path] = ROOT / name
    return headers


def table() -> list[tuple[list[str], str]]:
    """The rows of the header table: the paths of a row, and its tier."""
    text = PAGE.read_text(encoding="utf-8")
    rows = []
    for line in text.split("| Headers | Tier |", 1)[1].splitlines()[2:]:
        if not line.startswith("|"):
            break
        cells = line.split("|")
        rows.append((re.findall(r"`([^`]+)`", cells[1]), cells[2].strip().lstrip("*")))
    return rows


def resolve(tokens: list[str], headers: list[str]) -> tuple[set[str], set[str], list[str]]:
    """What a row names: headers by name, headers by directory, and the names that match nothing.

    `iclforge/ac3/core/mdct.hpp`, `window.hpp`: a name without its directory is a header of the
    same library as the last full path before it.
    """
    exact: set[str] = set()
    below: set[str] = set()
    unknown = []
    library = ""
    for token in tokens:
        if token.startswith(("iclforge/", "iclforge_c/")):
            library = "/".join(token.split("/")[:2]) + "/"
        if token.endswith("/"):
            found = {h for h in headers if h.startswith(token)}
            below |= found
        else:
            found = {
                h
                for h in headers
                if h == token or (library and h.startswith(library) and h.endswith("/" + token))
            }
            exact |= found
        if not found:
            unknown.append(token)
    return exact, below, unknown


class HeaderTiers(unittest.TestCase):
    def setUp(self) -> None:
        self.headers = installed_headers()
        self.assertGreater(len(self.headers), 100)

    def test_each_installed_header_is_in_the_table_once(self) -> None:
        by_name: list[str] = []
        by_directory: set[str] = set()
        for tokens, _ in table():
            exact, below, _ = resolve(tokens, list(self.headers))
            by_name += exact
            by_directory |= below
        missing = sorted(set(self.headers) - set(by_name) - by_directory)
        self.assertEqual(missing, [], f"no tier in {PAGE.relative_to(ROOT)}")
        self.assertEqual(sorted({h for h in by_name if by_name.count(h) > 1}), [], "two tiers")

    def test_each_row_names_headers_that_exist_and_a_tier(self) -> None:
        for tokens, tier in table():
            with self.subTest(row=tokens):
                self.assertTrue(tier.startswith(TIERS), tier)
                if not tier.startswith("In-tree only"):
                    self.assertEqual(resolve(tokens, list(self.headers))[2], [])

    def test_no_installed_header_includes_one_that_is_not_installed(self) -> None:
        generated = re.compile(r"/(export|version)\.hpp$|^iclforge_c/(export|version)\.h$")
        for path, file in self.headers.items():
            text = file.read_text(encoding="utf-8")
            for name in re.findall(
                r'^\s*#\s*include\s+[<"](iclforge(?:_c)?/[^>"]+)[>"]', text, re.M
            ):
                with self.subTest(header=path, includes=name):
                    self.assertTrue(name in self.headers or generated.search(name))


if __name__ == "__main__":
    unittest.main()
