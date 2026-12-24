#!/usr/bin/env python3
"""Build the documentation site: the pages, the API reference and the versions of older releases.

    python3 tools/docs/build_site.py --out site
    python3 tools/docs/build_site.py --out site --previous old/versions --release v0.12.0-beta.1

The root of the site is the documentation of `main`, at the addresses it has always had. Each
release is below versions/<tag>/ with its own API reference, and versions/latest/ goes to the
newest one.

docs.yml replaces the whole gh-pages branch on each deployment, so it passes the versions that are
published already as --previous. A release that is not among them is built from its tag. Each is
about 75 MB, and GitHub Pages permits 1 GB, so only the newest KEEP stay.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SITE_URL = "https://iainchesworthlabs.github.io/iclforge/"
KEEP = 8
TAG = re.compile(r"^v(\d+)\.(\d+)\.(\d+)(?:-(alpha|beta|rc)\.(\d+))?$")


def order(tag: str) -> tuple[int | str, ...]:
    """A sort key that puts a pre-release before its release."""
    match = TAG.match(tag)
    if match is None:
        raise ValueError(f"{tag} is not a release tag")
    major, minor, patch, stage, number = match.groups()
    return (int(major), int(minor), int(patch), stage or "stable", int(number or 0))


def build_pages(source: Path, configuration: str, out: Path, strict: bool) -> None:
    command = [
        sys.executable,
        "-m",
        "mkdocs",
        "build",
        "--clean",
        "-f",
        str(source / configuration),
        "-d",
        str(out.resolve()),
    ]
    subprocess.run([*command, "--strict"] if strict else command, check=True)


def build_reference(source: Path, version: str, out: Path) -> None:
    subprocess.run(
        [
            sys.executable,
            str(ROOT / "tools/docs/build_api_reference.py"),
            "--source",
            str(source),
            "--version",
            version,
            "--out",
            str(out),
        ],
        check=True,
    )


def mark_as_old(page: str, tag: str, to_root: str) -> str:
    """A page of a release, with a line that says so, and hidden from search engines."""
    notice = (
        f'<div style="padding:.4rem 1rem;background:#7a4b00;color:#fff;font:14px sans-serif">'
        f'This is the documentation of {tag}. <a style="color:#fff;text-decoration:underline" '
        f'href="{to_root}">Go to the current documentation</a>.</div>'
    )
    page = re.sub(
        r"<head\b[^>]*>",
        lambda m: m.group(0) + '<meta name="robots" content="noindex">',
        page,
        count=1,
        flags=re.IGNORECASE,
    )
    return re.sub(
        r"<body\b[^>]*>", lambda m: m.group(0) + notice, page, count=1, flags=re.IGNORECASE
    )


def build_release(tag: str, out: Path) -> None:
    """Build one release from its tag, which must be in the local repository."""
    with tempfile.TemporaryDirectory() as directory:
        source = Path(directory, "source")
        subprocess.run(
            ["git", "worktree", "add", "--detach", str(source), f"refs/tags/{tag}"],
            cwd=ROOT,
            check=True,
        )
        try:
            (source / "mkdocs-version.yml").write_text(
                f"INHERIT: mkdocs.yml\nsite_url: {SITE_URL}versions/{tag}/\n", encoding="utf-8"
            )
            build_pages(source, "mkdocs-version.yml", out, strict=False)
            build_reference(source, tag, out / "api")
        finally:
            subprocess.run(
                ["git", "worktree", "remove", "--force", str(source)], cwd=ROOT, check=True
            )
    listing = out / "versions" / "index.html"
    if listing.is_file():  # one list for the site, which is the root's
        listing.write_text(
            '<!doctype html><meta http-equiv="refresh" content="0; url=../../">\n', encoding="utf-8"
        )
    for page in out.rglob("*.html"):
        to_root = "../" * (len(page.relative_to(out).parts) - 1 + 2)
        text = page.read_text(encoding="utf-8")
        page.write_text(mark_as_old(text, tag, to_root), encoding="utf-8")


def write_index(versions: Path) -> list[str]:
    """Drop the oldest versions, and write the list and the `latest` address. Returns what stays."""
    tags = sorted(
        (path.name for path in versions.iterdir() if path.is_dir() and TAG.match(path.name)),
        key=order,
        reverse=True,
    )
    for tag in tags[KEEP:]:
        shutil.rmtree(versions / tag)
    tags = tags[:KEEP]
    (versions / "versions.json").write_text(json.dumps(tags) + "\n", encoding="utf-8")
    if tags:
        latest = versions / "latest"
        latest.mkdir(exist_ok=True)
        (latest / "index.html").write_text(
            f'<!doctype html><meta charset="utf-8"><title>{tags[0]}</title>'
            f'<meta http-equiv="refresh" content="0; url=../{tags[0]}/">'
            f'<a href="../{tags[0]}/">{tags[0]}</a>\n',
            encoding="utf-8",
        )
    return tags


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build the documentation site.")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--previous", type=Path, help="the published versions/ directory")
    parser.add_argument("--release", help="the tag of the newest release")
    options = parser.parse_args(argv)
    if options.release:
        order(options.release)

    build_pages(ROOT, "mkdocs.yml", options.out, strict=True)
    build_reference(ROOT, "development", options.out / "api")

    versions = options.out / "versions"  # docs/versions.md made it
    if options.previous and options.previous.is_dir():
        for path in options.previous.iterdir():
            if path.is_dir() and TAG.match(path.name):
                shutil.copytree(path, versions / path.name)
    if options.release and not (versions / options.release).exists():
        build_release(options.release, versions / options.release)
    print(f"versions: {', '.join(write_index(versions)) or 'none'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
