"""Unit tests for check_download_sizes.py, which compares a release's packages with the last one's
and holds the browser modules to a limit.

Run: python3 tools/ci/test_check_download_sizes.py
"""

import contextlib
import io
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))

import check_download_sizes as sizes

REPO = Path(__file__).resolve().parents[2]
MIB = 1024 * 1024


class KeyTest(unittest.TestCase):
    def test_the_same_package_has_one_name_in_every_release(self):
        for old, new in (
            ("iclforge-0.14.0-windows-x86_64.exe", "iclforge-0.15.0-windows-x86_64.exe"),
            ("iclforge-hearth_0.14.0_amd64.deb", "iclforge-hearth_1.0.0_amd64.deb"),
            ("iclforge-hearth-0.14.0-1.x86_64.rpm", "iclforge-hearth-1.0.0-1.x86_64.rpm"),
            ("iclforge-dev-0.15.0-beta.1-windows-x86_64.zip",
             "iclforge-dev-1.0.0-rc.1-windows-x86_64.zip"),
            ("iclforge_1.0.0.rc.1_amd64.deb", "iclforge_1.0.0_amd64.deb"),
            ("iclforge-1.0.0.rc.1-1.x86_64.rpm", "iclforge-1.0.0-1.x86_64.rpm"),
            ("iclforge-dev-1.0.0-rc.1-windows-x86_64.zip", "iclforge-dev-1.0.0-windows-x86_64.zip"),
            ("hearth-sink-esp32c6-16mb-v0.15.0-beta.1.bin", "hearth-sink-esp32c6-16mb-v1.0.0.bin"),
        ):
            with self.subTest(old=old):
                self.assertEqual(sizes.key_of(old), sizes.key_of(new))

    def test_two_packages_of_a_release_keep_two_names(self):
        names = ["iclforge-1.0.0-windows-x86_64.exe", "iclforge-1.0.0-windows-arm64.exe",
                 "iclforge-hearth-1.0.0-windows-x86_64.zip",
                 "iclforge-hearth-player-1.0.0-windows-x86_64.zip",
                 "hearth-sink-esp32p4-rev1-v1.0.0.bin", "hearth-sink-esp32p4-rev3-v1.0.0.bin"]
        self.assertEqual(len({sizes.key_of(name) for name in names}), len(names))

    def test_only_what_a_person_downloads_counts(self):
        self.assertTrue(sizes.is_download("iclforge-hearth-1.0.0-android-arm64.apk"))
        for name in ("SHA512SUMS", "iclforge-1.0.0-windows-x86_64.exe.asc",
                     "iclforge-1.0.0.spdx.json",
                     "hearth-sink-esp32s3-v1.0.0-elf.zip"):
            self.assertFalse(sizes.is_download(name), name)


class ReleaseTest(unittest.TestCase):
    def test_a_package_that_grew_is_a_warning(self):
        lines, warnings = sizes.compare_release({"a-1.0.0.apk": 12 * MIB}, {"a-0.9.0.apk": 8 * MIB})
        self.assertEqual(warnings, ["a-*.apk grew by 50%, from 8.0 to 12.0 MiB"])
        self.assertIn("| `a-*.apk` | 8.0 | 12.0 | +50.0% |", lines)

    def test_growth_must_be_large_in_both_ways(self):
        for now, before in ((101 * MIB, 100 * MIB), (120_000, 100_000), (5 * MIB, 8 * MIB)):
            with self.subTest(now=now):
                self.assertEqual(
                    sizes.compare_release({"a-1.0.0.apk": now}, {"a-0.9.0.apk": before})[1], [])

    def test_new_and_missing_packages_are_listed(self):
        lines, warnings = sizes.compare_release({"a-1.0.0.apk": MIB}, {"b-0.9.0.apk": MIB})
        self.assertIn("| `a-*.apk` | | 1.0 | new |", lines)
        self.assertIn("| `b-*.apk` | 1.0 | | not in this release |", lines)
        self.assertEqual(warnings, [])

    def test_the_command_reads_a_directory_and_githubs_answer(self):
        with tempfile.TemporaryDirectory() as tmp:
            packages = Path(tmp) / "packages"
            packages.mkdir()
            (packages / "a-1.0.0.apk").write_bytes(b"x" * MIB)
            previous = Path(tmp) / "previous.json"
            previous.write_text(json.dumps(
                {"tag_name": "v0.9.0", "assets": [{"name": "a-0.9.0.apk", "size": MIB // 2}]}))
            summary = Path(tmp) / "summary.md"
            out = io.StringIO()
            with mock.patch.dict(os.environ, {"GITHUB_STEP_SUMMARY": str(summary)}), \
                    contextlib.redirect_stdout(out):
                code = sizes.main(["release", "--dir", str(packages), "--previous", str(previous)])
            self.assertEqual(code, 0)
            self.assertIn("::warning title=Download size::a-*.apk grew by 100%", out.getvalue())
            self.assertIn("Download sizes against v0.9.0", summary.read_text())


class WasmTest(unittest.TestCase):
    def run_wasm(self, contents: dict[str, bytes]) -> tuple[int, str]:
        with tempfile.TemporaryDirectory() as tmp:
            for name, data in contents.items():
                path = Path(tmp) / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
            out = io.StringIO()
            with mock.patch.dict(os.environ, {"GITHUB_STEP_SUMMARY": ""}), \
                    contextlib.redirect_stdout(out):
                return sizes.main(["wasm", "--dir", tmp]), out.getvalue()

    def test_modules_under_their_limits_pass(self):
        code, _ = self.run_wasm(dict.fromkeys(sizes.WASM_LIMITS_KIB, b"\x00" * MIB))
        self.assertEqual(code, 0)

    def test_a_module_over_its_limit_fails(self):
        contents = dict.fromkeys(sizes.WASM_LIMITS_KIB, b"\x00" * 1000)
        contents["wasm_truehd_demo/iclforge_truehd.wasm"] = os.urandom(MIB)
        code, out = self.run_wasm(contents)
        self.assertEqual(code, 1)
        limit = sizes.WASM_LIMITS_KIB["wasm_truehd_demo/iclforge_truehd.wasm"]
        self.assertIn(f"over its limit of {limit} KiB", out)

    def test_a_missing_module_fails(self):
        code, out = self.run_wasm({})
        self.assertEqual(code, 1)
        self.assertEqual(out.count("::error"), len(sizes.WASM_LIMITS_KIB))


class WiringTest(unittest.TestCase):
    def test_the_workflows_run_it(self):
        workflows = REPO / ".github" / "workflows"
        for name, command in (("release.yml", "check_download_sizes.py release"),
                              ("_build.yml", "check_download_sizes.py wasm")):
            self.assertIn(command, (workflows / name).read_text(encoding="utf-8"), name)


if __name__ == "__main__":
    unittest.main()
