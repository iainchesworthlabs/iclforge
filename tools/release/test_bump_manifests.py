#!/usr/bin/env python3
"""Tests for bump_manifests.py on the Homebrew formula and cask as they are in this repository."""

from __future__ import annotations

import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import bump_manifests as bm  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
FORMULA = "packaging/homebrew/Formula/iclforge.rb"
CASK = "packaging/homebrew/Casks/iclforge.rb"


class HomebrewTest(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        for name in (FORMULA, CASK):
            (self.root / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(ROOT / name, self.root / name)
        self.plan = bm.BumpPlan(
            version="9.8.7-beta.6", source_sha512="c" * 128, source_sha256="a" * 64, dmg_sha256="b" * 64)

    def test_the_formula_changes_its_own_archive_and_not_the_resource(self) -> None:
        before = (self.root / FORMULA).read_text(encoding="utf-8")
        bm.bump_homebrew_formula(self.root, self.plan, dry_run=False)
        after = (self.root / FORMULA).read_text(encoding="utf-8")

        def resource(text: str) -> str:
            return text[text.index('resource "fast_float"'):]

        self.assertEqual(resource(after), resource(before))
        self.assertIn("iclforge/archive/refs/tags/v9.8.7-beta.6.tar.gz", after)
        self.assertEqual(re.findall(r'sha256 "([0-9a-f]{64})"', after)[0], "a" * 64)

    def test_the_cask_changes_its_version_and_digest(self) -> None:
        bm.bump_homebrew_cask(self.root, self.plan, dry_run=False)
        after = (self.root / CASK).read_text(encoding="utf-8")
        self.assertIn('version "9.8.7-beta.6"', after)
        self.assertIn(f'sha256 "{"b" * 64}"', after)


if __name__ == "__main__":
    unittest.main()
