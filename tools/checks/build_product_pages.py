#!/usr/bin/env python3
"""Build and check the product pages of iainchesworthlabs.com/forge/ from product-pages/.

    python3 tools/checks/build_product_pages.py --out build/product-pages/forge

Each file of product-pages/pages/ is the contents of one page's <main>, below a short header:

    ---
    title: Hearth
    description: One sentence for search engines.
    ---

The script puts it in the shared shell of the company site (product-pages/kit/), and writes the
stylesheet, the icon, the product manifest and a sitemap beside the pages. Two address forms are
replaced: `app:<path>` is a link to a page of this site, written relative so that a preview under
another path works, and `repo:<path>` in an <img> copies a picture out of the repository and adds
its size.

It then checks the result against the rules of the company site, whose edge sends a strict content
policy: no script but JSON-LD, no inline style, nothing loaded from another site, one <h1>, a text
for each image, and a target for each link. A link to the documentation or to a file on GitHub is
held to this tree, so a page that moves is found here. Stdlib only.
"""

from __future__ import annotations

import argparse
import html
import json
import re
import shutil
import struct
import sys
from html.parser import HTMLParser
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
ORIGIN = "https://iainchesworthlabs.com"
BASE = f"{ORIGIN}/forge/"
DOCS = "https://iainchesworthlabs.github.io/iclforge/"
SOURCE = re.compile(r"https://github\.com/iainchesworthlabs/iclforge/(?:blob|tree)/main/([^#?]*)")
# The families of the company site, whose colours the Products menu uses.
FAMILIES = ("audio", "test-equipment", "games", "house")
# The order of the bar at the top of each page.
NAV = (
    ("cli-and-gui/", "Forge"),
    ("hearth/", "Hearth"),
    ("crucible/", "Crucible"),
    ("library/", "Library"),
    ("downloads/", "Downloads"),
    ("support/", "Support"),
)
MAX_DESCRIPTION = 160


class PageError(Exception):
    """A page that cannot be built, with the reason."""


def parse_source(text: str, name: str) -> tuple[dict[str, str], str]:
    """The header fields and the body of one file of pages/."""
    match = re.match(r"---\n(.*?)\n---\n(.*)", text, re.DOTALL)
    if match is None:
        raise PageError(f"{name}: no header between --- lines")
    fields: dict[str, str] = {}
    for line in match[1].splitlines():
        key, separator, value = line.partition(":")
        if not separator or not value.strip():
            raise PageError(f"{name}: the header line '{line}' is not 'key: value'")
        fields[key.strip()] = value.strip()
    if set(fields) != {"title", "description"}:
        raise PageError(f"{name}: the header must have title and description, and nothing else")
    if len(fields["description"]) > MAX_DESCRIPTION:
        raise PageError(f"{name}: the description is longer than {MAX_DESCRIPTION} characters")
    return fields, match[2].strip()


def png_size(path: Path) -> tuple[int, int]:
    """The width and height in a PNG file's header."""
    data = path.read_bytes()[:24]
    if len(data) < 24 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise PageError(f"{path}: not a PNG file")
    width, height = struct.unpack(">II", data[16:24])
    return width, height


def page_path(name: str) -> str:
    """The address of a page below /forge/: '' for index.html, 'hearth/' for hearth.html."""
    stem = Path(name).stem
    return "" if stem == "index" else f"{stem}/"


def relative(path: str, up: str) -> str:
    """A link from a page to `path`, where `up` leads from the page to /forge/."""
    return (up + path) or "./"


def place_images(body: str, up: str, repo: Path, out: Path, name: str) -> str:
    """Copy each `repo:` picture to img/ and write its address and size."""

    def replace(match: re.Match[str]) -> str:
        source = repo / match[1]
        if not source.is_file():
            raise PageError(f"{name}: no file {match[1]}")
        width, height = png_size(source)
        target = out / "img" / source.name
        if target.exists() and target.read_bytes() != source.read_bytes():
            raise PageError(f"{name}: two pictures are named {source.name}")
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
        return f'src="{up}img/{source.name}" width="{width}" height="{height}"'

    return re.sub(r'src="repo:([^"]+)"', replace, body)


def structured_data(description: str) -> str:
    data = {
        "@context": "https://schema.org",
        "@type": "SoftwareApplication",
        "name": "ICL Forge",
        "applicationCategory": "MultimediaApplication",
        "operatingSystem": "Windows, Linux, macOS",
        "description": description,
        "url": BASE,
        "license": "https://www.gnu.org/licenses/gpl-3.0.html",
        "offers": {"@type": "Offer", "price": "0", "priceCurrency": "USD"},
        "publisher": {
            "@type": "Organization",
            "name": "Iain Chesworth Labs",
            "url": f"{ORIGIN}/",
        },
    }
    return f'<script type="application/ld+json">\n{json.dumps(data)}\n</script>\n'


def render(path: str, fields: dict[str, str], body: str, header: str, footer: str) -> str:
    """One whole page."""
    up = "../" if path else ""
    title = html.escape(fields["title"])
    description = html.escape(fields["description"])
    url = BASE + path
    families = "".join(f'<link rel="stylesheet" href="/{f}/theme.css">\n' for f in FAMILIES)
    current = ' aria-current="page"'
    links = "".join(
        f'<a href="{relative(target, up)}"{current if target == path else ""}>{label}</a>'
        for target, label in NAV
    )
    icon = f'<img class="icl-appbar__icon" src="{up}icon.svg" alt="" width="32" height="32">'
    home = f'<a class="icl-appbar__name" href="{relative("", up)}">{icon}ICL Forge</a>'
    return f"""<!doctype html>
<html lang="en" data-app="forge">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title}</title>
<meta name="description" content="{description}">
<meta name="color-scheme" content="light dark">
<meta name="theme-color" content="#ffffff" media="(prefers-color-scheme: light)">
<meta name="theme-color" content="#0e1217" media="(prefers-color-scheme: dark)">
<link rel="canonical" href="{url}">
<meta property="og:url" content="{url}">
<meta property="og:site_name" content="Iain Chesworth Labs">
<meta property="og:type" content="website">
<meta property="og:title" content="{title}">
<meta property="og:description" content="{description}">
<meta name="twitter:card" content="summary">
<link rel="icon" href="{up}icon.svg" type="image/svg+xml">
<link rel="stylesheet" href="/assets/v1/icl.css">
{families}<link rel="stylesheet" href="{up}theme.css">
{structured_data(fields["description"]) if not path else ""}</head>
<body>
<a class="icl-skip" href="#main">Skip to content</a>
{header.strip()}
<div class="icl-appbar"><div class="icl-wrap">
  {home}
  <nav aria-label="ICL Forge">{links}</nav>
</div></div>
<main id="main">
{re.sub(r'href="app:([^"]*)"', lambda m: f'href="{relative(m[1], up)}"', body)}
</main>
{footer.strip()}
</body>
</html>
"""


class Reader(HTMLParser):
    """What the checks need to know about a page."""

    def __init__(self) -> None:
        super().__init__()
        self.ids: set[str] = set()
        self.links: list[str] = []
        self.loads: list[str] = []
        self.headings = 0
        self.faults: list[str] = []

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        values = {key: value or "" for key, value in attrs}
        if "id" in values:
            if values["id"] in self.ids:
                self.faults.append(f"the id '{values['id']}' is used twice")
            self.ids.add(values["id"])
        if "style" in values or tag == "style":
            self.faults.append("inline style")
        if any(key.startswith("on") for key in values):
            self.faults.append(f"an event handler on <{tag}>")
        if tag == "script" and values.get("type") != "application/ld+json":
            self.faults.append("a script")
        if tag == "h1":
            self.headings += 1
        if tag == "a":
            self.links.append(values.get("href", ""))
        if tag == "img":
            self.loads.append(values.get("src", ""))
            if "alt" not in values:
                self.faults.append(f"no alt on {values.get('src')}")
            if not values.get("width") or not values.get("height"):
                self.faults.append(f"no size on {values.get('src')}")
        if tag == "link" and values.get("rel") in ("stylesheet", "icon"):
            self.loads.append(values.get("href", ""))


def docs_target_exists(path: str, repo: Path) -> bool:
    """Whether a page of the documentation site has a source file under docs/."""
    path = path.strip("/")
    docs = repo / "docs"
    return any(
        candidate.is_file()
        for candidate in (docs / path / "index.md", docs / f"{path or 'index'}.md")
    )


def check_page(page: Path, out: Path, repo: Path, readers: dict[Path, Reader]) -> list[str]:
    """What is wrong with one built page."""
    reader = readers[page]
    faults = list(reader.faults)
    if reader.headings != 1:
        faults.append(f"{reader.headings} <h1> elements, not 1")
    for address in reader.loads:
        if re.match(r"(?:[a-z]+:|//)", address):
            faults.append(f"loads {address}")
        elif not address.startswith("/") and not (page.parent / address).is_file():
            faults.append(f"no file for {address}")
    for link in reader.links:
        address, _, fragment = link.partition("#")
        if link.startswith(DOCS):
            if not docs_target_exists(address[len(DOCS) :], repo):
                faults.append(f"no documentation page for {link}")
        elif source := SOURCE.match(link):
            if not (repo / source[1]).exists():
                faults.append(f"no file for {link}")
        elif re.match(r"(?:https|mailto):", link):
            continue
        elif address.startswith("/"):
            if address.startswith("/forge/") and not (out / address[7:] / "index.html").is_file():
                faults.append(f"no page for {link}")
        elif re.match(r"[a-z]+:", link) or not link:
            faults.append(f"the address '{link}' is not allowed")
        else:
            target = (page.parent / address).resolve() if address else page
            if target.is_dir():
                target /= "index.html"
            if not target.is_file():
                faults.append(f"no page for {link}")
            elif fragment and fragment not in readers[target].ids:
                faults.append(f"no id for {link}")
    return [f"{page.relative_to(out)}: {fault}" for fault in faults]


def check_site(out: Path, repo: Path) -> list[str]:
    """What is wrong with the built pages."""
    out = out.resolve()
    readers: dict[Path, Reader] = {}
    for page in sorted(out.rglob("*.html")):
        readers[page] = Reader()
        readers[page].feed(page.read_text(encoding="utf-8"))
    faults = [fault for page in readers for fault in check_page(page, out, repo, readers)]
    for required in ("index.html", "support/index.html", "privacy/index.html"):
        if out / required not in readers:
            faults.append(f"{required}: the company site needs this page")
    return faults


def build(repo: Path, out: Path) -> list[str]:
    """Write the site to `out`, which is made again, and return what is wrong with it."""
    source = repo / "product-pages"
    header = (source / "kit/partials/header.html").read_text(encoding="utf-8")
    footer = (source / "kit/partials/footer.html").read_text(encoding="utf-8")
    if out.exists():
        if any(out.iterdir()) and not (out / "icl-app.json").is_file():
            raise PageError(f"{out} has files that this script did not write")
        shutil.rmtree(out)
    out.mkdir(parents=True)
    addresses: list[str] = []
    for page in sorted((source / "pages").glob("*.html")):
        fields, body = parse_source(page.read_text(encoding="utf-8"), page.name)
        path = page_path(page.name)
        body = place_images(body, "../" if path else "", repo, out, page.name)
        target = out / path / "index.html"
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(render(path, fields, body, header, footer), encoding="utf-8")
        addresses.append(BASE + path)
    for name in ("theme.css", "icl-app.json"):
        shutil.copyfile(source / name, out / name)
    shutil.copyfile(repo / "assets/icon/iclforge-icon.svg", out / "icon.svg")
    urls = "".join(f"  <url><loc>{address}</loc></url>\n" for address in sorted(addresses))
    (out / "sitemap.xml").write_text(
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        f'<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n{urls}</urlset>\n',
        encoding="utf-8",
    )
    return check_site(out, repo)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build and check the product pages.")
    parser.add_argument("--out", type=Path, required=True, help="the directory to write")
    parser.add_argument("--root", type=Path, default=REPO, help="the repository")
    args = parser.parse_args(argv)
    try:
        faults = build(args.root.resolve(), args.out)
    except PageError as error:
        faults = [str(error)]
    for fault in faults:
        print(f"error: {fault}", file=sys.stderr)
    if not faults:
        print(f"product pages: {len(list(args.out.rglob('*.html')))} pages in {args.out}")
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main())
