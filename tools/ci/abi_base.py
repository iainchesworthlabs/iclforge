"""Choose the release that the ABI gate compares with (.github/workflows/_abi.yml).

    git tag -l 'v*' | python3 tools/ci/abi_base.py >> "$GITHUB_OUTPUT"

Reads one tag per line from stdin and prints `key=value` lines:

    ref        the tag to compare with, or empty when there is none
    promised   true when an incompatible change against that tag breaks a promise

The promise of docs/library/api-stability.md starts at v1.0.0, so the tag is the newest full
release from v1.0.0 on. While there is none, it is the newest tag of any kind, and the comparison
only reports: a 0.x release and a 1.0.0 release candidate promise nothing, and the freeze itself
renames every symbol against the last 0.x release.

The order is SemVer's (a prerelease comes before its release). `git tag --sort=v:refname` puts
v1.0.0-rc.1 after v1.0.0 unless versionsort.suffix is set, and so would take the wrong one.

stdlib only, like the other scripts here.
"""

from __future__ import annotations

import re
import sys
from collections.abc import Iterable

_TAG = re.compile(r"^v(\d+)\.(\d+)\.(\d+)(?:-([0-9A-Za-z.-]+))?$")

Key = tuple[int, int, int, int, tuple[tuple[int, int, str], ...]]


def sort_key(tag: str) -> Key | None:
    """SemVer precedence of `tag`, or None when it is not a version tag."""
    match = _TAG.match(tag)
    if match is None:
        return None
    major, minor, patch = (int(part) for part in match.groups()[:3])
    prerelease = match.group(4)
    if prerelease is None:
        return major, minor, patch, 1, ()
    # A number compares as a number, and comes before a word.
    parts = tuple(
        (0, int(part), "") if part.isdecimal() else (1, 0, part) for part in prerelease.split(".")
    )
    return major, minor, patch, 0, parts


def choose(tags: Iterable[str]) -> tuple[str, bool]:
    """The tag to compare with ("" for none), and whether its ABI is promised."""
    keyed = [(key, tag) for tag in tags if (key := sort_key(tag)) is not None]
    promised = [(key, tag) for key, tag in keyed if key[0] >= 1 and key[3] == 1]
    if promised:
        return max(promised)[1], True
    return (max(keyed)[1], False) if keyed else ("", False)


def main() -> int:
    ref, promised = choose(line.strip() for line in sys.stdin)
    print(f"ref={ref}")
    print(f"promised={'true' if promised else 'false'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
