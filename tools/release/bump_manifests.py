"""Bump the four staged packaging manifests to a new release, given its digests.

Pure file editing, no network access - `.github/workflows/manifest-bump.yml` downloads
the release assets, computes and cross-checks the digests, and passes the results in as
plain hex strings. Keeping the two apart means this half is fully testable offline
against any past release's already-known digests (see that workflow's `dry_run` input,
and docs/releasing.md), and a bug here can't be mistaken for a bad download.

Each manifest is edited in place with a targeted regex substitution, not re-serialized
from a parsed structure - every one of these files carries hand-written prose comments
(a JSON port manifest aside, which has none), and a round-tripped
json.dump/yaml.dump would either drop them or reformat the file into a diff nobody could
review. winget is the one exception: its three files are entirely mechanical key/value
pairs with no prose to preserve, so a new version directory is rendered whole from a
template instead of copy-and-edit (avoids having to decide which existing version
directory is "latest" to copy from).

Two manifests - the vcpkg port and the Conan recipe - are pending submission to their
respective upstream curated registries and are not, themselves, what an end user
installs from yet; bumping them here keeps the in-tree staging current regardless.
"""

from __future__ import annotations

import argparse
import difflib
import os
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

# This repository's address, for the one URL the script writes (the Conan sources entry). The
# workflow passes it from github.repository; run by hand, GITHUB_REPOSITORY or --repo gives it.
# It is no literal, so that the script is right before and after the repository is renamed.
REPO = os.environ.get("GITHUB_REPOSITORY", "")


@dataclass
class EditResult:
    path: Path
    status: str  # "changed", "unchanged", "skipped"
    detail: str = ""


@dataclass
class BumpPlan:
    version: str
    source_sha512: str
    source_sha256: str
    dmg_sha256: str | None = None
    winzip_sha256: str | None = None
    winexe_sha256: str | None = None
    winarm64exe_sha256: str | None = None
    repo: str = REPO
    results: list[EditResult] = field(default_factory=list)

    @property
    def tag(self) -> str:
        return f"v{self.version}"


class ManifestPatternNotFound(RuntimeError):
    pass


def _substitute_once(text: str, pattern: str, replacement: str, *, path: Path) -> str:
    new_text, count = re.subn(pattern, replacement, text, count=1)
    if count == 0:
        raise ManifestPatternNotFound(f"{path}: pattern not found: {pattern!r}")
    return new_text


def _apply(path: Path, transform, *, dry_run: bool) -> EditResult:
    original = path.read_text(encoding="utf-8")
    updated = transform(original)
    if updated == original:
        return EditResult(path, "unchanged")
    if not dry_run:
        # newline="\n" always: these files are read by shell scripts
        # (check_packaging_versions.sh) that assume bare LF - the platform default
        # write_text() would otherwise use (CRLF on Windows) silently corrupts every
        # line-anchored grep/sed pattern in them, not just the lines this function
        # touched.
        path.write_text(updated, encoding="utf-8", newline="\n")
    detail = "".join(f"  {line}\n" for line in _unified_diff_lines(original, updated, path))
    return EditResult(path, "changed", detail)


def _unified_diff_lines(before: str, after: str, path: Path) -> list[str]:
    return list(
        difflib.unified_diff(
            before.splitlines(),
            after.splitlines(),
            fromfile=str(path),
            tofile=str(path),
            lineterm="",
        )
    )


def bump_vcpkg(root: Path, plan: BumpPlan, *, dry_run: bool) -> None:
    vcpkg_json = root / "packaging/vcpkg-port/iclforge/vcpkg.json"
    portfile = root / "packaging/vcpkg-port/iclforge/portfile.cmake"

    def edit_json(text: str) -> str:
        return _substitute_once(
            text,
            r'"version-semver":\s*"[^"]+"',
            f'"version-semver": "{plan.version}"',
            path=vcpkg_json,
        )

    def edit_portfile(text: str) -> str:
        return _substitute_once(
            text,
            r"SHA512 [0-9A-Fa-f]{128}",
            f"SHA512 {plan.source_sha512}",
            path=portfile,
        )

    plan.results.append(_apply(vcpkg_json, edit_json, dry_run=dry_run))
    plan.results.append(_apply(portfile, edit_portfile, dry_run=dry_run))


def bump_homebrew_formula(root: Path, plan: BumpPlan, *, dry_run: bool) -> None:
    formula = root / "packaging/homebrew/Formula/iclforge.rb"

    def edit(text: str) -> str:
        text = _substitute_once(
            text,
            r"archive/refs/tags/v[0-9][^\"']*\.tar\.gz",
            f"archive/refs/tags/{plan.tag}.tar.gz",
            path=formula,
        )
        return _substitute_once(
            text,
            r'sha256 "[0-9A-Fa-f]{64}"',
            f'sha256 "{plan.source_sha256}"',
            path=formula,
        )

    plan.results.append(_apply(formula, edit, dry_run=dry_run))


def bump_homebrew_cask(root: Path, plan: BumpPlan, *, dry_run: bool) -> None:
    if plan.dmg_sha256 is None:
        plan.results.append(
            EditResult(
                root / "packaging/homebrew/Casks/iclforge.rb",
                "skipped",
                "no iclforge-*-macos-universal.dmg release asset - macOS leg did not package this "
                "release",
            )
        )
        return

    cask = root / "packaging/homebrew/Casks/iclforge.rb"

    def edit(text: str) -> str:
        # No `^`/MULTILINE anchor needed: this is the file's first `version "..."`
        # occurrence (the cask's own top-level stanza field) - the later
        # `dmg_version = version.to_s...` reference has no quote after
        # `version`, so it can't collide with this pattern.
        text = _substitute_once(
            text,
            r'version "[0-9][^"]*"',
            f'version "{plan.version}"',
            path=cask,
        )
        text = _substitute_once(
            text,
            r'sha256 "[0-9A-Fa-f]{64}"',
            f'sha256 "{plan.dmg_sha256}"',
            path=cask,
        )
        # The cask of 1.0.0-rc.1 and earlier gets the name without the prerelease part from a
        # variable. The name has the full version now, so the first bump after that removes it.
        text = re.sub(
            r"(?ms)^  # CPack's dmg filename.*?^  dmg_version = [^\n]*\n\n", "", text, count=1
        )
        return _substitute_once(
            text,
            r'/iclforge-#\{[^}]*\}-[^"]*\.dmg"',
            '/iclforge-#{version}-macos-universal.dmg"',
            path=cask,
        )

    plan.results.append(_apply(cask, edit, dry_run=dry_run))


def bump_conan(root: Path, plan: BumpPlan, *, dry_run: bool) -> None:
    conandata = root / "packaging/conan/conandata.yml"

    # Appended at the end of the file, after the existing sources: block - matches
    # the file's own existing oldest-to-newest ordering. Idempotent: re-running for
    # a version already present is a no-op, not a duplicate entry.
    original = conandata.read_text(encoding="utf-8")
    if f'"{plan.version}":' in original:
        plan.results.append(EditResult(conandata, "unchanged"))
        return
    url = f"https://github.com/{plan.repo}/archive/refs/tags/{plan.tag}.tar.gz"
    entry = f'  "{plan.version}":\n    url: "{url}"\n    sha256: "{plan.source_sha256}"\n'
    updated = (original if original.endswith("\n") else original + "\n") + entry
    if not dry_run:
        conandata.write_text(updated, encoding="utf-8", newline="\n")
    diff = "".join(f"  {line}\n" for line in _unified_diff_lines(original, updated, conandata))
    plan.results.append(EditResult(conandata, "changed", diff))


_WINGET_INSTALLER_TEMPLATE = """\
# yaml-language-server: $schema=https://aka.ms/winget-manifest.installer.1.12.0.schema.json
PackageIdentifier: iainchesworthlabs.iclforge
PackageVersion: {version}
InstallerLocale: en-US
Platform:
  - Windows.Desktop
MinimumOSVersion: 10.0.17763.0
{installer_type}# The programs need the Visual C++ runtime. The packages have its DLLs after
# 0.11.0-beta.1 (cmake/WindowsRuntime.cmake). In that release they have only its
# installer, which nothing starts.
# Each InstallerSha256 is of the release file. SHA512SUMS does not have it.
Installers:
{installers}ManifestType: installer
ManifestVersion: 1.12.0
"""

_WINGET_ENTRY = """\
  - Architecture: {architecture}
    InstallerUrl: {installer_url}
    InstallerSha256: {installer_sha256}
    Dependencies:
      PackageDependencies:
        - PackageIdentifier: Microsoft.VCRedist.2015+.{architecture}
"""

# The installer (NSIS) has forge and forge-gui, with Start Menu entries. Hearth and Crucible have
# installers of their own, and no winget package.
_WINGET_NSIS = """\
InstallerType: nullsoft
Scope: machine
"""

# For a release without an installer. The .zip has forge and forge-gui.
_WINGET_ZIP = """\
InstallerType: zip
NestedInstallerType: portable
NestedInstallerFiles:
  - RelativeFilePath: bin/forge.exe
    PortableCommandAlias: forge
  - RelativeFilePath: bin/forge-gui.exe
    PortableCommandAlias: forge-gui
"""

_WINGET_VERSION_TEMPLATE = """\
# Created with the winget-pkgs three-file manifest convention. Staged here
# (packaging/winget/) at the exact manifests/<firstletter>/<publisher>/<package>/<version>/
# path a microsoft/winget-pkgs submission uses, so this directory can be copied
# straight into a winget-pkgs fork - see docs/releasing.md.
# yaml-language-server: $schema=https://aka.ms/winget-manifest.version.1.12.0.schema.json
PackageIdentifier: iainchesworthlabs.iclforge
PackageVersion: {version}
DefaultLocale: en-US
ManifestType: version
ManifestVersion: 1.12.0
"""

_WINGET_LOCALE_TEMPLATE = """\
# yaml-language-server: $schema=https://aka.ms/winget-manifest.defaultLocale.1.12.0.schema.json
PackageIdentifier: iainchesworthlabs.iclforge
PackageVersion: {version}
PackageLocale: en-US
Publisher: iainchesworthlabs
PublisherUrl: https://github.com/iainchesworthlabs
PublisherSupportUrl: https://github.com/iainchesworthlabs/iclforge/issues
PackageName: iclforge
PackageUrl: https://github.com/iainchesworthlabs/iclforge
License: GPL-3.0-or-later
LicenseUrl: https://github.com/iainchesworthlabs/iclforge/blob/main/LICENSE
ShortDescription: Clean-room AC-3/E-AC-3/AC-4 encoder, decoder and Atmos object-layer CLI/GUI
Description: >-
  iclforge is a clean-room C++23 implementation of the AC-3 (ATSC A/52, "Dolby Digital"),
  E-AC-3 ("Dolby Digital Plus") and AC-4 codecs, including a spatial object layer for
  Atmos-style authoring and decode. This package installs {programs}.
Moniker: iclforge
Tags:
  - audio
  - codec
  - ac3
  - ac4
  - dolby-digital
  - atmos
ReleaseNotesUrl: {release_notes_url}
# defaultLocale, not locale: this is the only locale manifest, and the
# version manifest's DefaultLocale: en-US names it as such - winget-pkgs
# requires the two to agree.
ManifestType: defaultLocale
ManifestVersion: 1.12.0
"""


def bump_winget(root: Path, plan: BumpPlan, *, dry_run: bool) -> None:
    # winget-pkgs files a package under manifests/<first letter>/<publisher>/<package>/, and the
    # package is the last part of the identifier: the releases staged under
    # iainchesworthlabs.ac3forge stay in the ac3forge directory as they were made.
    base = root / "packaging/winget/manifests/i/iainchesworthlabs/iclforge"

    if plan.winexe_sha256 is None and plan.winzip_sha256 is None:
        plan.results.append(
            EditResult(
                base / plan.version,
                "skipped",
                "no iclforge-*-windows-x86_64.exe or .zip release asset - windows-msvc leg did not "
                "package this release",
            )
        )
        return

    version_dir = base / plan.version
    installed = plan.winexe_sha256 is not None
    # One manifest has one type of installer here, so arm64 is only beside the x64 installer.
    files_for = [("x64", "windows-x86_64", plan.winexe_sha256 if installed else plan.winzip_sha256)]
    if installed and plan.winarm64exe_sha256 is not None:
        files_for.append(("arm64", "windows-arm64", plan.winarm64exe_sha256))
    installers = "".join(
        _WINGET_ENTRY.format(
            architecture=architecture,
            installer_url=(
                f"https://github.com/{plan.repo}/releases/download/{plan.tag}/"
                f"iclforge-{plan.version}-{system}.{'exe' if installed else 'zip'}"
            ),
            installer_sha256=digest,
        )
        for architecture, system, digest in files_for
    )
    release_notes_url = f"https://github.com/{plan.repo}/releases/tag/{plan.tag}"

    installer_yaml = _WINGET_INSTALLER_TEMPLATE.format(
        version=plan.version,
        installer_type=_WINGET_NSIS if installed else _WINGET_ZIP,
        installers=installers,
    )
    version_yaml = _WINGET_VERSION_TEMPLATE.format(version=plan.version)
    locale_yaml = _WINGET_LOCALE_TEMPLATE.format(
        version=plan.version,
        release_notes_url=release_notes_url,
        programs=(
            "forge (the command-line encoder\n"
            "  and decoder) and forge-gui (its desktop application)"
        ),
    )
    files = {
        version_dir / "iainchesworthlabs.iclforge.installer.yaml": installer_yaml,
        version_dir / "iainchesworthlabs.iclforge.yaml": version_yaml,
        version_dir / "iainchesworthlabs.iclforge.locale.en-US.yaml": locale_yaml,
    }

    if version_dir.is_dir():
        plan.results.append(EditResult(version_dir, "unchanged", "directory already exists"))
        return

    if not dry_run:
        version_dir.mkdir(parents=True, exist_ok=True)
        for path, content in files.items():
            path.write_text(content, encoding="utf-8", newline="\n")

    detail = "".join(f"  new file: {path}\n" for path in files)
    plan.results.append(EditResult(version_dir, "changed", detail))


def run(plan: BumpPlan, root: Path, *, dry_run: bool) -> int:
    steps = [bump_vcpkg, bump_homebrew_formula, bump_homebrew_cask, bump_conan, bump_winget]
    try:
        for step in steps:
            step(root, plan, dry_run=dry_run)
    except ManifestPatternNotFound as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    for result in plan.results:
        print(f"{result.status:>9}  {result.path}")
        if result.detail:
            print(result.detail, end="")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True, help="bare version, e.g. 0.9.0-beta.1")
    parser.add_argument("--source-sha512", required=True, help="SHA512 of the source tarball")
    parser.add_argument("--source-sha256", required=True, help="SHA256 of the source tarball")
    parser.add_argument("--dmg-sha256", help="SHA256 of iclforge-*-macos-universal.dmg, if built")
    parser.add_argument("--winzip-sha256", help="SHA256 of iclforge-*-windows-x86_64.zip, if built")
    parser.add_argument("--winexe-sha256", help="SHA256 of iclforge-*-windows-x86_64.exe, if built")
    parser.add_argument(
        "--winarm64exe-sha256", help="SHA256 of iclforge-*-windows-arm64.exe, if it was built"
    )
    parser.add_argument("--repo", default=REPO, help="owner/name; default: $GITHUB_REPOSITORY")
    parser.add_argument("--root", type=Path, default=Path())
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args(argv)
    if not args.repo:
        parser.error("--repo is needed when GITHUB_REPOSITORY is not set")

    plan = BumpPlan(
        version=args.version,
        source_sha512=args.source_sha512,
        source_sha256=args.source_sha256,
        dmg_sha256=args.dmg_sha256,
        winzip_sha256=args.winzip_sha256,
        winexe_sha256=args.winexe_sha256,
        winarm64exe_sha256=args.winarm64exe_sha256,
        repo=args.repo,
    )
    return run(plan, args.root, dry_run=args.dry_run)


if __name__ == "__main__":
    sys.exit(main())
