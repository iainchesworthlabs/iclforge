#!/usr/bin/env python3
"""Tests for check_windows_runtime.py, with small PE images that only have an import table."""

from __future__ import annotations

import contextlib
import io
import struct
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import check_windows_runtime

SECTION_ADDRESS = 0x1000
SECTION_OFFSET = 0x200


def image(*names: str, wide: bool = True, machine: int = 0x8664) -> bytes:
    """A PE image (64-bit, or 32-bit) that links the DLLs in `names`."""
    table = b""
    strings = b""
    first_string = 20 * (len(names) + 1)
    for name in names:
        table += struct.pack("<5I", 0, 0, 0, SECTION_ADDRESS + first_string + len(strings), 0)
        strings += name.encode("ascii") + b"\0"
    section = table + bytes(20) + strings
    fixed = 112 if wide else 96
    optional = struct.pack("<H", 0x20B if wide else 0x10B).ljust(fixed - 4, b"\0") + struct.pack(
        "<I", 16
    )
    optional += struct.pack("<4I", 0, 0, SECTION_ADDRESS if names else 0, len(section)).ljust(
        128, b"\0"
    )
    data = b"MZ".ljust(0x3C, b"\0") + struct.pack("<I", 0x40) + b"PE\0\0"
    data += struct.pack("<HHIIIHH", machine, 1, 0, 0, 0, len(optional), 0) + optional
    data += struct.pack(
        "<8s4I16x", b".rdata", len(section), SECTION_ADDRESS, len(section), SECTION_OFFSET
    )
    return data.ljust(SECTION_OFFSET, b"\0") + section


class CheckTest(unittest.TestCase):
    def run_on(self, files: dict[str, bytes]) -> tuple[int, str]:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "package.zip"
            with zipfile.ZipFile(path, "w") as archive:
                for name, data in files.items():
                    archive.writestr(name, data)
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                status = check_windows_runtime.main([str(path)])
            return status, output.getvalue()

    def test_the_names_of_an_import_table(self) -> None:
        for wide in (True, False):
            self.assertEqual(
                check_windows_runtime.imports(image("KERNEL32.dll", "MSVCP140.dll", wide=wide)),
                ["kernel32.dll", "msvcp140.dll"],
            )
        self.assertEqual(check_windows_runtime.imports(image()), [])

    def test_a_package_with_the_runtime(self) -> None:
        status, output = self.run_on(
            {
                "bin/forge.exe": image("MSVCP140.dll", "KERNEL32.dll"),
                "bin/msvcp140.dll": image("KERNEL32.dll"),
            }
        )
        self.assertEqual(status, 0, output)

    def test_a_package_with_the_installer_of_the_runtime_only(self) -> None:
        status, output = self.run_on(
            {
                "bin/forge.exe": image("VCRUNTIME140_1.dll"),
                "bin/vc_redist.x64.exe": image("KERNEL32.dll"),
            }
        )
        self.assertEqual(status, 1)
        self.assertIn("bin/vcruntime140_1.dll is not in the package", output)

    def test_a_plugin_and_the_runtime_itself_are_examined(self) -> None:
        status, output = self.run_on(
            {
                "bin/forge.exe": image("MSVCP140.dll"),
                "bin/msvcp140.dll": image("VCRUNTIME140.dll"),
                "plugins/x/q.dll": image("MSVCP140_ATOMIC_WAIT.dll"),
            }
        )
        self.assertEqual(status, 1)
        self.assertIn("vcruntime140.dll", output)
        self.assertIn("msvcp140_atomic_wait.dll", output)

    def test_a_dll_for_a_different_processor(self) -> None:
        status, output = self.run_on(
            {
                "bin/forge-gui.exe": image("KERNEL32.dll", machine=0xAA64),
                "bin/Qt6Core.dll": image("KERNEL32.dll", machine=0xAA64),
                "bin/dxcompiler.dll": image("KERNEL32.dll"),
            }
        )
        self.assertEqual(status, 1)
        self.assertIn("For x64: bin/dxcompiler.dll", output)

    def test_the_installer_of_the_runtime_can_be_x86(self) -> None:
        status, output = self.run_on(
            {
                "bin/forge.exe": image("KERNEL32.dll", machine=0xAA64),
                "bin/vc_redist.arm64.exe": image("KERNEL32.dll", wide=False, machine=0x14C),
            }
        )
        self.assertEqual(status, 0, output)
        self.assertIn("(arm64)", output)

    def test_an_archive_without_a_program_proves_nothing(self) -> None:
        status, output = self.run_on({"bin/iclforge_ac3.dll": image("MSVCP140.dll")})
        self.assertEqual(status, 1)
        self.assertIn("no archive has a program", output)

    def test_a_program_that_is_not_one(self) -> None:
        status, output = self.run_on({"bin/forge.exe": b"text"})
        self.assertEqual(status, 1)
        self.assertIn("not a PE image", output)


if __name__ == "__main__":
    unittest.main()
