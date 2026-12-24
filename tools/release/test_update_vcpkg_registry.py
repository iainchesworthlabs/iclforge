#!/usr/bin/env python3
"""Tests for update_vcpkg_registry.py, with git and without vcpkg."""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import update_vcpkg_registry as registry_tool


class RegistryTest(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.registry = Path(directory.name) / "registry"
        self.port = Path(directory.name) / "iclforge"
        shutil.copytree(registry_tool.ROOT / "packaging/vcpkg-port/iclforge", self.port)
        subprocess.run(["git", "init", "-q", str(self.registry)], check=True)

    def set_version(self, version: str) -> None:
        manifest = json.loads((self.port / "vcpkg.json").read_text(encoding="utf-8"))
        manifest["version-semver"] = version
        (self.port / "vcpkg.json").write_text(json.dumps(manifest), encoding="utf-8")

    def versions(self) -> list[dict]:
        return json.loads(
            (self.registry / "versions/i-/iclforge.json").read_text(encoding="utf-8")
        )["versions"]

    def test_each_version_keeps_its_own_tree(self) -> None:
        for version in ("1.0.0", "1.1.0"):
            self.set_version(version)
            self.assertEqual(registry_tool.update(self.registry, self.port), version)
        self.assertEqual([entry["version-semver"] for entry in self.versions()], ["1.1.0", "1.0.0"])
        for entry in self.versions():
            text = registry_tool.git(self.registry, "show", f"{entry['git-tree']}:vcpkg.json")
            self.assertEqual(json.loads(text)["version-semver"], entry["version-semver"])
        baseline = json.loads(
            (self.registry / "versions/baseline.json").read_text(encoding="utf-8")
        )
        self.assertEqual(baseline["default"]["iclforge"], {"baseline": "1.1.0", "port-version": 0})

    def test_a_second_run_changes_nothing(self) -> None:
        registry_tool.update(self.registry, self.port)
        before = self.versions()
        registry_tool.update(self.registry, self.port)
        self.assertEqual(self.versions(), before)

    def test_a_published_version_does_not_change(self) -> None:
        registry_tool.update(self.registry, self.port)
        (self.port / "usage").write_text("other\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "port-version"):
            registry_tool.update(self.registry, self.port)

    def test_a_directory_inside_a_repository_is_refused(self) -> None:
        inside = self.registry / "inside"
        inside.mkdir()
        with self.assertRaisesRegex(ValueError, "top directory"):
            registry_tool.update(inside, self.port)


if __name__ == "__main__":
    unittest.main()
