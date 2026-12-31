#!/usr/bin/env python3
"""Check that a Windows package has the Visual C++ runtime that its programs need.

Reads the import table of each program and DLL in the archive, and fails if one of them needs a DLL
of the Visual C++ runtime that is not in the directory of the programs. A build computer always has
the runtime, thus a program that starts there proves nothing.

Also fails if a program or a DLL is for a different processor from the others: a tool that copies
DLLs can take an x64 one into an arm64 package.

Usage: check_windows_runtime.py <archive.zip>...
"""

from __future__ import annotations

import re
import struct
import sys
import zipfile
from pathlib import PurePosixPath

RUNTIME = re.compile(r"(msvcp|vcruntime|concrt|vccorlib|vcomp)\d+[a-z0-9_]*\.dll")
IMPORT_DIRECTORY = 1
MACHINES = {0x14C: "x86", 0x8664: "x64", 0xAA64: "arm64"}
# windeployqt adds Microsoft's installer of the runtime, which is an x86 program for each processor.
RUNTIME_INSTALLER = re.compile(r"vc_?redist\..*\.exe")


def machine(image: bytes) -> str:
    """The processor that a PE image is for."""
    if image[:2] != b"MZ":
        raise ValueError("not a PE image")
    header = struct.unpack_from("<I", image, 0x3C)[0]
    if image[header : header + 4] != b"PE\0\0":
        raise ValueError("not a PE image")
    value = struct.unpack_from("<H", image, header + 4)[0]
    return MACHINES.get(value, f"{value:#x}")


def by_machine(archive: zipfile.ZipFile) -> dict[str, list[str]]:
    """The programs and DLLs of the archive, by processor."""
    found: dict[str, list[str]] = {}
    for name in archive.namelist():
        base = PurePosixPath(name).name.lower()
        if base.endswith((".exe", ".dll")) and not RUNTIME_INSTALLER.fullmatch(base):
            found.setdefault(machine(archive.read(name)), []).append(name)
    return found


def imports(image: bytes) -> list[str]:
    """The names, in lower case, of the DLLs that a PE image links."""
    if image[:2] != b"MZ":
        raise ValueError("not a PE image")
    header = struct.unpack_from("<I", image, 0x3C)[0]
    if image[header : header + 4] != b"PE\0\0":
        raise ValueError("not a PE image")
    sections, optional_size = struct.unpack_from("<2xH12xH", image, header + 4)
    optional = header + 24
    magic = struct.unpack_from("<H", image, optional)[0]
    directories = optional + {0x10B: 96, 0x20B: 112}[magic]
    if struct.unpack_from("<I", image, directories - 4)[0] <= IMPORT_DIRECTORY:
        return []
    table = [
        struct.unpack_from("<8xIIII", image, optional + optional_size + 40 * index)
        for index in range(sections)
    ]

    def offset(address: int) -> int:
        for virtual_size, start, raw_size, raw in table:
            if start <= address < start + max(virtual_size, raw_size):
                return address - start + raw
        raise ValueError(f"address {address:#x} is in no section")

    address = struct.unpack_from("<I", image, directories + 8 * IMPORT_DIRECTORY)[0]
    names: list[str] = []
    if address == 0:
        return names
    entry = offset(address)
    while True:
        name = struct.unpack_from("<I", image, entry + 12)[0]
        if name == 0:
            return names
        start = offset(name)
        names.append(image[start : image.index(b"\0", start)].decode("ascii").lower())
        entry += 20


def missing_runtime(archive: zipfile.ZipFile) -> dict[str, list[str]]:
    """Each runtime DLL that is not beside the programs, with the files that need it."""
    files = [name for name in archive.namelist() if name.lower().endswith((".exe", ".dll"))]
    programs = {PurePosixPath(name).parent for name in files if name.lower().endswith(".exe")}
    missing: dict[str, list[str]] = {}
    for directory in programs:
        beside = {
            PurePosixPath(name).name.lower()
            for name in files
            if PurePosixPath(name).parent == directory
        }
        for name in files:
            for needed in imports(archive.read(name)):
                if RUNTIME.fullmatch(needed) and needed not in beside:
                    missing.setdefault(f"{directory}/{needed}", []).append(name)
    return missing


def main(arguments: list[str]) -> int:
    if not arguments:
        print(__doc__, file=sys.stderr)
        return 2
    failed = False
    examined = 0
    for path in arguments:
        try:
            with zipfile.ZipFile(path) as archive:
                if not any(name.lower().endswith(".exe") for name in archive.namelist()):
                    print(f"{path}: no program, thus not examined")
                    continue
                machines = by_machine(archive)
                missing = missing_runtime(archive)
            examined += 1
        except (ValueError, KeyError, struct.error) as error:
            print(f"::error::{path}: {error}")
            failed = True
            continue
        for needed, users in sorted(missing.items()):
            print(
                f"::error::{path}: {needed} is not in the package, and {len(users)} file(s) need "
                f"it ({users[0]}). See cmake/WindowsRuntime.cmake."
            )
            failed = True
        if len(machines) > 1:
            fewest = min(machines, key=lambda name: len(machines[name]))
            print(
                f"::error::{path}: files for {' and '.join(sorted(machines))} are together. "
                f"For {fewest}: {', '.join(machines[fewest])}"
            )
            failed = True
        if not missing:
            print(f"{path}: the Visual C++ runtime is beside the programs ({', '.join(machines)})")
    if not examined and not failed:
        print("::error::no archive has a program")
        failed = True
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
