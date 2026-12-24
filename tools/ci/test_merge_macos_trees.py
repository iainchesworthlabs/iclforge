#!/usr/bin/env python3
"""Tests for merge_macos_trees.py, on trees shaped like an install of forge-gui.app.

lipo is replaced by a stand-in, so the tests need no Mac and no LLVM. It keeps a file's
architectures in its text, after a real Mach-O magic number.
"""

from __future__ import annotations

import contextlib
import io
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import merge_macos_trees as mmt

MAGIC = b"\xcf\xfa\xed\xfe"
FRAMEWORK = "forge-gui.app/Contents/Frameworks/QtCore.framework"
GUI = "forge-gui.app/Contents/MacOS/forge-gui"


def read_archs(path: str) -> list[str]:
    return Path(path).read_bytes()[len(MAGIC) :].decode().split(":")[0].split()


def fake_lipo(*arguments: str) -> str:
    if arguments[1] == "-archs":
        return " ".join(read_archs(arguments[0]))
    assert arguments[0] == "-create" and arguments[3] == "-output"
    first, second = read_archs(arguments[1]), read_archs(arguments[2])
    assert not set(first) & set(second), "lipo refuses files that share an architecture"
    Path(arguments[4]).write_bytes(MAGIC + " ".join(first + second).encode())
    return ""


class MergeTest(unittest.TestCase):
    def setUp(self) -> None:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        patcher = mock.patch.object(mmt, "lipo", fake_lipo)
        patcher.start()
        self.addCleanup(patcher.stop)
        for tree, arch in (("arm64", "arm64"), ("x64", "x86_64")):
            self.binary(tree, "bin/forge", arch)
            self.binary(tree, GUI, arch)
            self.binary(tree, f"{FRAMEWORK}/Versions/A/QtCore", arch)
            self.link(tree, f"{FRAMEWORK}/Versions/Current", "A")
            self.link(tree, f"{FRAMEWORK}/QtCore", "Versions/Current/QtCore")
            self.text(tree, "forge-gui.app/Contents/Info.plist", "same")
            self.text(tree, "forge-gui.app/Contents/_CodeSignature/CodeResources", arch)

    def path(self, tree: str, name: str) -> Path:
        path = self.root / tree / name
        path.parent.mkdir(parents=True, exist_ok=True)
        return path

    def binary(self, tree: str, name: str, content: str) -> None:
        path = self.path(tree, name)
        path.write_bytes(MAGIC + content.encode())
        path.chmod(0o755)

    def link(self, tree: str, name: str, target: str) -> None:
        self.path(tree, name).symlink_to(target)

    def text(self, tree: str, name: str, content: str) -> None:
        self.path(tree, name).write_text(content, encoding="utf-8")

    def run_merge(self, *options: str) -> tuple[int, str]:
        output = io.StringIO()
        trees = [str(self.root / name) for name in ("arm64", "x64", "merged")]
        with contextlib.redirect_stdout(output):
            status = mmt.main(
                [*trees, "--program", "bin/forge", "--app", "forge-gui.app", *options]
            )
        return status, output.getvalue()

    def test_a_program_gets_both_architectures_and_stays_executable(self) -> None:
        status, output = self.run_merge()
        self.assertEqual(status, 0, output)
        for name in ("bin/forge", GUI, f"{FRAMEWORK}/Versions/A/QtCore"):
            merged = self.root / "merged" / name
            self.assertEqual(set(read_archs(str(merged))), {"arm64", "x86_64"})
            self.assertTrue(os.access(merged, os.X_OK))

    def test_a_framework_keeps_its_links(self) -> None:
        self.run_merge()
        self.assertEqual(os.readlink(self.root / "merged" / FRAMEWORK / "Versions/Current"), "A")
        self.assertTrue((self.root / "merged" / FRAMEWORK / "QtCore").is_symlink())

    def test_a_tree_without_execute_permission_fails(self) -> None:
        for tree in ("arm64", "x64"):
            (self.root / tree / GUI).chmod(0o644)
        status, output = self.run_merge()
        self.assertEqual(status, 1)
        self.assertIn(f"{GUI} has no execute permission", output)

    def test_a_framework_whose_links_became_directories_fails(self) -> None:
        for tree, arch in (("arm64", "arm64"), ("x64", "x86_64")):
            (self.root / tree / FRAMEWORK / "Versions/Current").unlink()
            self.binary(tree, f"{FRAMEWORK}/Versions/Current/QtCore", arch)
        status, output = self.run_merge()
        self.assertEqual(status, 1)
        self.assertIn("Versions/Current is not a symbolic link", output)

    def test_a_text_file_that_differs_fails(self) -> None:
        self.text("arm64", "NOTICES.txt", "one")
        self.text("x64", "NOTICES.txt", "two")
        status, output = self.run_merge()
        self.assertEqual(status, 1)
        self.assertIn("NOTICES.txt differs", output)

    def test_a_text_file_that_differs_is_a_warning_when_allowed(self) -> None:
        self.text("arm64", "NOTICES.txt", "one")
        self.text("x64", "NOTICES.txt", "two")
        status, output = self.run_merge("--allow-differences")
        self.assertEqual(status, 0, output)
        self.assertEqual((self.root / "merged/NOTICES.txt").read_text(encoding="utf-8"), "two")

    def test_a_file_that_is_already_universal_is_not_joined_again(self) -> None:
        for tree in ("arm64", "x64"):
            self.binary(tree, f"{FRAMEWORK}/Versions/A/QtCore", "arm64 x86_64")
        status, output = self.run_merge()
        self.assertEqual(status, 0, output)

    def test_the_universal_file_wins_over_the_thin_one(self) -> None:
        for universal, thin, arch in (("arm64", "x64", "x86_64"), ("x64", "arm64", "arm64")):
            name = f"plugins/{universal}.dylib"
            self.binary(universal, name, "arm64 x86_64")
            self.binary(thin, name, arch)
        self.run_merge()
        for name in ("arm64", "x64"):
            merged = str(self.root / f"merged/plugins/{name}.dylib")
            self.assertEqual(set(read_archs(merged)), {"arm64", "x86_64"})

    def test_a_file_of_one_architecture_in_both_trees_is_kept(self) -> None:
        self.binary("arm64", "plugins/worker.dylib", "x86_64:signed by one")
        self.binary("x64", "plugins/worker.dylib", "x86_64:signed by the other")
        status, output = self.run_merge()
        self.assertEqual(status, 0, output)
        self.assertIn("plugins/worker.dylib is x86_64 in both trees", output)

    def test_what_only_the_arm64_tree_has_is_copied(self) -> None:
        self.text("arm64", "extra/deep/file.txt", "text")
        self.link("arm64", "extra/link", "deep/file.txt")
        self.link("arm64", "extra/directory", "deep")
        status, output = self.run_merge()
        self.assertEqual(status, 0, output)
        self.assertTrue((self.root / "merged/extra/deep/file.txt").is_file())
        self.assertTrue((self.root / "merged/extra/link").is_symlink())
        self.assertTrue((self.root / "merged/extra/directory").is_symlink())

    def test_a_program_that_was_not_built_fails(self) -> None:
        for tree in ("arm64", "x64"):
            (self.root / tree / "bin/forge").unlink()
        status, output = self.run_merge()
        self.assertEqual(status, 1)
        self.assertIn("bin/forge is missing", output)

    def test_a_program_of_one_architecture_fails(self) -> None:
        (self.root / "arm64/bin/forge").unlink()
        status, output = self.run_merge()
        self.assertEqual(status, 1)
        self.assertIn("bin/forge has no arm64 code", output)


if __name__ == "__main__":
    unittest.main()
