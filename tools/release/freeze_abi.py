#!/usr/bin/env python3
"""Move the tree to the v1.0.0 binary interface: the source half of the freeze.

docs/library/api-stability.md says what changes with v1.0.0 and why it all changes in one pull
request. Two parts need nothing done by hand: the shared libraries' SOVERSION and the deprecation
macros follow the version itself (cmake/IclforgeLibrary.cmake). This script does the rest:

  - every `namespace iclforge...` block becomes `namespace iclforge::inline v1...`, in the
    libraries, the programs and the firmware alike. A block that was missed would declare a second
    `iclforge::ac3` beside `iclforge::v1::ac3`, and every use of the name would be ambiguous.
    Hearth's own namespace is the one exception (see _BLOCK);
  - the generators in tools/ that write such a block write the new one;
  - mangled names spelled out in build files and scripts get the namespace too;
  - the exported-symbol allowlists (tools/ci/abi-allowlist/) name the new symbols;
  - the ABI gate enforces (ABI_ENFORCE in .github/workflows/_abi.yml).

Code that uses the libraries does not change: `iclforge::ac3::FrameEncoder` names the same class.

    python3 tools/release/freeze_abi.py           # say what would change
    python3 tools/release/freeze_abi.py --apply   # change it

A second run changes nothing. It edits tracked files, so commit before `--apply`. Run it for the
v1.0.0 release and not before: it changes the name of every exported C++ symbol.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from collections import Counter
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools" / "checks"))

from check_namespaces import mask  # noqa: E402

NAMESPACE = "v1"

CXX_SUFFIXES = (".cpp", ".cc", ".hpp", ".h", ".inl", ".ipp", ".mm", ".hpp.in", ".h.in", ".cpp.in")
# Text that a script writes as C++, so the block is inside a string. Tests of other tools hold
# such strings as examples and stay as they are.
GENERATORS = ("tools/generators/", "tools/hearth/gen_", "tools/references/")
ALLOWLISTS = "tools/ci/abi-allowlist/"
GATE = ".github/workflows/_abi.yml"
# Its examples are the names before the freeze.
NOT_MANGLED = ("tools/release/", "tools/checks/test_", "CHANGELOG.md")

# `using namespace` and an alias (`namespace x = iclforge::y;`) use a name and declare nothing.
# `iclforge::hearth` stays as it is. It is a program, and no library declares anything in it. Qt
# finds a translation by the full name of its class, and its lupdate does not read
# `inline v1::hearth`.
_BLOCK = re.compile(
    r"(?<!using )(?<!using\n)\bnamespace\s+iclforge\b(?!\s*::\s*hearth\b)"
    r"(?=(?:\s*::\s*(?!inline\b)\w+)*\s*\{)"
)
_MANGLED = re.compile(rf"(?<=8iclforge)(?=\d)(?!{len(NAMESPACE)}{NAMESPACE})")
_SYMBOL = re.compile(rf"\biclforge::(?!{NAMESPACE}::)")
_GATE_OFF = re.compile(r"(?m)^(\s*ABI_ENFORCE: )'false'$")


def freeze_cxx(text: str) -> str:
    """`text` with every namespace block of the project opened inside the inline namespace."""
    out: list[str] = []
    last = 0
    for m in _BLOCK.finditer(mask(text)):
        out += [text[last : m.end()], f"::inline {NAMESPACE}"]
        last = m.end()
    return "".join([*out, text[last:]])


def freeze_generator(text: str) -> str:
    return _BLOCK.sub(lambda m: f"{m.group()}::inline {NAMESPACE}", text)


def freeze_mangled(text: str) -> str:
    return _MANGLED.sub(f"{len(NAMESPACE)}{NAMESPACE}", text)


def freeze_allowlist(text: str) -> str:
    lines = [_SYMBOL.sub(f"iclforge::{NAMESPACE}::", line) for line in text.splitlines()]
    return "".join(f"{line}\n" for line in sorted(lines))


def freeze_gate(text: str) -> str:
    return _GATE_OFF.sub(r"\1'true'", text)


def freeze(path: str, text: str) -> tuple[str, str]:
    """The kind of change `path` gets, and its new text."""
    if path.startswith(ALLOWLISTS):
        return "symbol allowlists", freeze_allowlist(text)
    if path == GATE:
        return "ABI gate", freeze_gate(text)
    if path.endswith(CXX_SUFFIXES):
        return "C++ files", freeze_mangled(freeze_cxx(text))
    if path.startswith(GENERATORS) and path.endswith(".py"):
        return "generators", freeze_generator(text)
    if path.startswith(NOT_MANGLED):
        return "", text
    return "mangled names", freeze_mangled(text)


def tracked_files(root: Path) -> list[str]:
    listed = subprocess.run(
        ["git", "grep", "-lI", "-e", "iclforge", "-e", "ABI_ENFORCE"],
        cwd=root,
        check=True,
        capture_output=True,
        text=True,
    )
    return listed.stdout.splitlines()


def main() -> int:
    parser = argparse.ArgumentParser(description=(__doc__ or "").splitlines()[0])
    parser.add_argument("--root", type=Path, default=REPO)
    parser.add_argument("--apply", action="store_true", help="write the changes")
    args = parser.parse_args()

    changed: Counter[str] = Counter()
    for name in tracked_files(args.root):
        path = args.root / name
        if path.is_symlink():
            continue
        # Bytes, so that a file's line endings stay as they are.
        try:
            before = path.read_bytes().decode("utf-8")
        except UnicodeDecodeError:
            continue
        kind, after = freeze(name, before)
        if after != before:
            changed[kind] += 1
            if args.apply:
                path.write_bytes(after.encode("utf-8"))

    for kind, count in sorted(changed.items()):
        print(f"{kind}: {count} file(s) {'changed' if args.apply else 'to change'}")
    if not changed:
        print("Nothing to change: the tree has the v1.0.0 interface.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
