"""Tests for check_gradle_forced_versions.py."""

from __future__ import annotations

import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_gradle_forced_versions as check

BUILD = """
configurations.all {
    resolutionStrategy {
        force(
            // "g:commented:9" (this one is not forced)
            "g:lint:2.0",  // GHSA-x (why)
            "g:device:3.0",
            "g:unlocked:1.0"
        )
    }
}
"""
DEVICE = "_internal-unified-test-platform-core"


class Mismatches(unittest.TestCase):
    def test_forced_versions_skip_comments(self) -> None:
        self.assertEqual(
            check.forced_versions(BUILD),
            {"g:lint": "2.0", "g:device": "3.0", "g:unlocked": "1.0"},
        )

    def test_matching_lock_passes(self) -> None:
        self.assertEqual(check.mismatches(BUILD, "# c\ng:lint:2.0=androidLintTool\nempty=a\n"), [])

    def test_stale_lock_line_is_found(self) -> None:
        lock = "# c\ng:lint:1.9=androidLintTool,other\n"
        self.assertEqual(check.mismatches(BUILD, lock), [(2, "g:lint", "1.9", "2.0")])

    def test_device_only_line_may_lag_but_a_shared_line_may_not(self) -> None:
        self.assertEqual(check.mismatches(BUILD, f"g:device:2.0={DEVICE}\n"), [])
        shared = f"g:device:2.0={DEVICE},androidLintTool\n"
        self.assertEqual(check.mismatches(BUILD, shared), [(1, "g:device", "2.0", "3.0")])


class Main(unittest.TestCase):
    def run_on(self, build: str | None, lock: str | None) -> tuple[int, str]:
        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory, "apps/x/android/app")
            app.mkdir(parents=True)
            if build is not None:
                (app / "build.gradle.kts").write_text(build, encoding="utf-8")
            if lock is not None:
                (app / "gradle.lockfile").write_text(lock, encoding="utf-8")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                code = check.main(["check", "--root", directory])
            return code, out.getvalue()

    def test_exit_codes(self) -> None:
        self.assertEqual(self.run_on(BUILD, "g:lint:2.0=a\n")[0], 0)
        code, out = self.run_on(BUILD, "g:lint:1.0=a\n")
        self.assertEqual(code, 1)
        self.assertIn(
            "file=apps/x/android/app/gradle.lockfile,line=1::g:lint is locked at 1.0", out
        )
        self.assertEqual(self.run_on(BUILD, None)[0], 1)

    def test_nothing_to_check_fails(self) -> None:
        self.assertEqual(self.run_on(None, None)[0], 1)


if __name__ == "__main__":
    unittest.main()
