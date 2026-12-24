#!/usr/bin/env python3
"""Put the vcpkg port of this repository into a vcpkg git registry.

A git registry is a repository with this content:

    ports/iclforge/              the port of the newest version
    versions/baseline.json       the version that a project gets by default
    versions/i-/iclforge.json    each version, with the git tree of its port

vcpkg reads an old version from its git tree, thus each version stays available. Run this script on
a clone of the registry (or on an empty git repository), examine the change, and commit it. The
script commits and pushes nothing. docs/releasing.md#vcpkg-port has the procedure.

Usage: update_vcpkg_registry.py --registry <clone> [--port <directory of the port>]
"""

from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VERSION_KEYS = ("version", "version-semver", "version-date", "version-string")


def git(registry: Path, *arguments: str) -> str:
    return subprocess.run(
        ["git", "-C", str(registry), *arguments], check=True, capture_output=True, text=True
    ).stdout.strip()


def read(path: Path, default: dict) -> dict:
    return json.loads(path.read_text(encoding="utf-8")) if path.is_file() else default


def write(path: Path, content: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(content, indent=2) + "\n", encoding="utf-8", newline="\n")


def update(registry: Path, port: Path) -> str:
    """Add the port to the registry, and return its version."""
    manifest = json.loads((port / "vcpkg.json").read_text(encoding="utf-8"))
    name = manifest["name"]
    key = next(key for key in VERSION_KEYS if key in manifest)
    version, port_version = manifest[key], manifest.get("port-version", 0)

    if Path(git(registry, "rev-parse", "--show-toplevel")).resolve() != registry.resolve():
        raise ValueError(f"{registry} is not the top directory of a git repository")

    target = registry / "ports" / name
    if target.exists():
        shutil.rmtree(target)
    shutil.copytree(port, target)
    # The tree must be an object of the registry: vcpkg reads the port from it, and not from ports/.
    git(registry, "add", "--all", "--", f"ports/{name}")
    tree = git(registry, "write-tree", f"--prefix=ports/{name}/")

    versions_file = registry / "versions" / f"{name[0]}-" / f"{name}.json"
    versions = read(versions_file, {"versions": []})
    for entry in versions["versions"]:
        if entry.get(key) == version and entry.get("port-version", 0) == port_version:
            if entry["git-tree"] != tree:
                raise ValueError(
                    f"{name} {version}#{port_version} is in the registry with another content: "
                    'increase "port-version" in vcpkg.json'
                )
            break
    else:
        versions["versions"].insert(
            0, {"git-tree": tree, key: version, "port-version": port_version}
        )
    write(versions_file, versions)

    baseline_file = registry / "versions" / "baseline.json"
    baseline = read(baseline_file, {"default": {}})
    baseline["default"][name] = {"baseline": version, "port-version": port_version}
    baseline["default"] = dict(sorted(baseline["default"].items()))
    write(baseline_file, baseline)
    git(registry, "add", "--", "versions")
    return version


def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--registry", type=Path, required=True)
    parser.add_argument("--port", type=Path, default=ROOT / "packaging/vcpkg-port/iclforge")
    arguments = parser.parse_args()
    try:
        version = update(arguments.registry, arguments.port)
    except ValueError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    print(f"{arguments.registry}: {arguments.port.name} {version} is ready to commit")
    return 0


if __name__ == "__main__":
    sys.exit(main())
