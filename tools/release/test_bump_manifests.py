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

import bump_manifests as bm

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
            version="9.8.7-beta.6",
            source_sha512="c" * 128,
            source_sha256="a" * 64,
            dmg_sha256="b" * 64,
        )

    def test_the_formula_changes_its_own_archive_and_not_the_resource(self) -> None:
        before = (self.root / FORMULA).read_text(encoding="utf-8")
        bm.bump_homebrew_formula(self.root, self.plan, dry_run=False)
        after = (self.root / FORMULA).read_text(encoding="utf-8")

        def resource(text: str) -> str:
            return text[text.index('resource "fast_float"') :]

        self.assertEqual(resource(after), resource(before))
        self.assertIn("iclforge/archive/refs/tags/v9.8.7-beta.6.tar.gz", after)
        self.assertEqual(re.findall(r'sha256 "([0-9a-f]{64})"', after)[0], "a" * 64)

    def test_the_cask_changes_its_version_and_digest(self) -> None:
        bm.bump_homebrew_cask(self.root, self.plan, dry_run=False)
        after = (self.root / CASK).read_text(encoding="utf-8")
        self.assertIn('version "9.8.7-beta.6"', after)
        self.assertIn(f'sha256 "{"b" * 64}"', after)

    def test_the_cask_gets_the_full_name_of_the_disk_image(self) -> None:
        # Twice: the cask can have the old name, and the second bump finds the new one.
        for _ in range(2):
            bm.bump_homebrew_cask(self.root, self.plan, dry_run=False)
            after = (self.root / CASK).read_text(encoding="utf-8")
            self.assertIn('/v#{version}/iclforge-#{version}-macos-universal.dmg"', after)
            self.assertNotIn("dmg_version", after)
            self.assertNotIn("CPack's dmg filename", after)


class WingetTest(unittest.TestCase):
    def manifests(self, **digests: str) -> dict[str, str]:
        with tempfile.TemporaryDirectory() as directory:
            plan = bm.BumpPlan(
                version="9.8.7-beta.6",
                source_sha512="c" * 128,
                source_sha256="a" * 64,
                repo="owner/iclforge",
                **digests,
            )
            bm.bump_winget(Path(directory), plan, dry_run=False)
            return {
                path.name: path.read_text(encoding="utf-8")
                for path in Path(directory).rglob("*.yaml")
            }

    def test_a_release_with_an_installer_uses_it(self) -> None:
        files = self.manifests(winzip_sha256="d" * 64, winexe_sha256="e" * 64)
        installer = files["iainchesworthlabs.iclforge.installer.yaml"]
        self.assertIn("InstallerType: nullsoft\n", installer)
        self.assertNotIn("NestedInstaller", installer)
        self.assertIn("/v9.8.7-beta.6/iclforge-9.8.7-beta.6-windows-x86_64.exe\n", installer)
        self.assertIn(f"InstallerSha256: {'e' * 64}\n", installer)
        self.assertIn("PackageIdentifier: Microsoft.VCRedist.2015+.x64\n", installer)
        self.assertNotIn("arm64", installer)
        # Hearth has an installer of its own.
        self.assertNotIn("hearth", files["iainchesworthlabs.iclforge.locale.en-US.yaml"])

    def test_a_release_with_an_installer_for_each_processor(self) -> None:
        files = self.manifests(winexe_sha256="e" * 64, winarm64exe_sha256="f" * 64)
        installer = files["iainchesworthlabs.iclforge.installer.yaml"]
        x64, arm64 = installer.split("  - Architecture: ")[1:]
        self.assertIn("/v9.8.7-beta.6/iclforge-9.8.7-beta.6-windows-x86_64.exe\n", x64)
        self.assertIn("Microsoft.VCRedist.2015+.x64\n", x64)
        self.assertTrue(arm64.startswith("arm64\n"))
        self.assertIn("/v9.8.7-beta.6/iclforge-9.8.7-beta.6-windows-arm64.exe\n", arm64)
        self.assertIn(f"InstallerSha256: {'f' * 64}\n", arm64)
        self.assertIn("Microsoft.VCRedist.2015+.arm64\n", arm64)

    def test_a_release_with_the_archive_only(self) -> None:
        files = self.manifests(winzip_sha256="d" * 64)
        installer = files["iainchesworthlabs.iclforge.installer.yaml"]
        self.assertIn("NestedInstallerType: portable\n", installer)
        self.assertIn("iclforge-9.8.7-beta.6-windows-x86_64.zip\n", installer)
        self.assertIn(f"InstallerSha256: {'d' * 64}\n", installer)
        self.assertNotIn("hearth", files["iainchesworthlabs.iclforge.locale.en-US.yaml"])

    def test_a_release_without_windows_files_makes_none(self) -> None:
        self.assertEqual(self.manifests(), {})


if __name__ == "__main__":
    unittest.main()
