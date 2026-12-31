"""Unit tests for abi_base.py: which release the ABI gate compares with. stdlib only."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import abi_base


class Choose(unittest.TestCase):
    def test_before_1_0_it_is_the_newest_tag_and_nothing_is_promised(self) -> None:
        tags = ["v0.9.0-beta.1", "v0.15.0-beta.1", "v0.14.0-beta.1"]
        self.assertEqual(abi_base.choose(tags), ("v0.15.0-beta.1", False))

    def test_a_release_candidate_promises_nothing(self) -> None:
        tags = ["v0.15.0-beta.1", "v1.0.0-rc.1", "v1.0.0-rc.2", "v1.0.0-rc.10"]
        self.assertEqual(abi_base.choose(tags), ("v1.0.0-rc.10", False))

    def test_the_release_comes_after_its_candidates(self) -> None:
        self.assertEqual(abi_base.choose(["v1.0.0", "v1.0.0-rc.1"]), ("v1.0.0", True))

    def test_from_1_0_a_later_prerelease_does_not_replace_the_last_release(self) -> None:
        tags = ["v1.0.0", "v1.1.0", "v1.2.0-beta.1", "v1.0.1"]
        self.assertEqual(abi_base.choose(tags), ("v1.1.0", True))

    def test_other_tags_and_none(self) -> None:
        self.assertEqual(abi_base.choose(["vcpkg-1", "", "v1.2", "v0.1.0"]), ("v0.1.0", False))
        self.assertEqual(abi_base.choose([]), ("", False))


if __name__ == "__main__":
    unittest.main()
