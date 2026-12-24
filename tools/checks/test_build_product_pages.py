"""Tests of build_product_pages.py: the real pages build, and each rule fails a bad page."""

from __future__ import annotations

import re
import struct
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import build_product_pages as pages  # noqa: E402

BLOB = "https://github.com/iainchesworthlabs/iclforge/blob/main/"
HEADER = "---\ntitle: T\ndescription: D\n---\n"


class RealPages(unittest.TestCase):
    def test_the_pages_of_this_tree_have_no_faults(self):
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual(pages.build(pages.REPO, Path(directory) / "forge"), [])

    def test_the_workflow_runs_for_each_picture_a_page_uses(self):
        workflow = (pages.REPO / ".github/workflows/product-pages.yml").read_text(encoding="utf-8")
        for page in (pages.REPO / "product-pages/pages").glob("*.html"):
            for picture in re.findall(r'src="repo:([^"]+)"', page.read_text(encoding="utf-8")):
                with self.subTest(picture=picture):
                    self.assertEqual(workflow.count(f'"{picture}"'), 2)


class Rules(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.out = self.root / "out/forge"
        source = self.root / "product-pages"
        (source / "pages").mkdir(parents=True)
        (source / "kit/partials").mkdir(parents=True)
        (self.root / "docs").mkdir()
        (self.root / "assets/icon").mkdir(parents=True)
        (self.root / "assets/icon/iclforge-icon.svg").write_text("<svg/>")
        (self.root / "docs/index.md").write_text("# Docs")
        (source / "kit/partials/header.html").write_text("<header></header>")
        (source / "kit/partials/footer.html").write_text("<footer></footer>")
        (source / "theme.css").write_text("")
        (source / "icl-app.json").write_text("{}")
        for name in ("index", "cli-and-gui", "hearth", "crucible", "library", "downloads"):
            self.write(name, "<h1>H</h1>")
        for name in ("support", "privacy"):
            self.write(name, "<h1>H</h1>")

    def write(self, name: str, body: str) -> None:
        (self.root / f"product-pages/pages/{name}.html").write_text(HEADER + body)

    def faults(self, body: str) -> list[str]:
        self.write("hearth", f"<h1>H</h1>{body}")
        return pages.build(self.root, self.out)

    def test_a_good_site_has_no_faults(self):
        self.assertEqual(self.faults(f'<a href="{pages.DOCS}">d</a>'), [])

    def test_app_links_are_relative_to_the_page(self):
        self.assertEqual(self.faults('<a href="app:support/">s</a><a href="app:">f</a>'), [])
        text = (self.out / "hearth/index.html").read_text()
        self.assertIn('<a href="../support/">s</a><a href="../">f</a>', text)

    def test_each_fault_is_found(self):
        cases = {
            '<a href="app:gone/">x</a>': "no page for",
            '<a href="app:support/#gone">x</a>': "no id for",
            '<a href="/forge/gone/">x</a>': "no page for",
            f'<a href="{pages.DOCS}gone/">x</a>': "no documentation page",
            f'<a href="{BLOB}gone.md">x</a>': "no file for",
            '<a href="javascript:x()">x</a>': "not allowed",
            "<script>x()</script>": "a script",
            '<p style="color: red">x</p>': "inline style",
            '<p onclick="x()">x</p>': "event handler",
            '<img src="https://example.com/a.png" alt="" width="1" height="1">': "loads https",
            '<img src="../icon.svg" width="1" height="1">': "no alt",
            '<img src="../icon.svg" alt="">': "no size",
            "<h1>Two</h1>": "2 <h1>",
            '<p id="a"></p><p id="a"></p>': "used twice",
        }
        for body, expected in cases.items():
            with self.subTest(body=body):
                faults = self.faults(body)
                self.assertEqual(len(faults), 1, faults)
                self.assertIn(expected, faults[0])

    def test_a_missing_required_page_is_a_fault(self):
        (self.root / "product-pages/pages/privacy.html").unlink()
        self.assertTrue(any("privacy" in fault for fault in pages.build(self.root, self.out)))

    def test_a_picture_is_copied_with_its_size(self):
        png = b"\x89PNG\r\n\x1a\n" + struct.pack(">I4sII", 13, b"IHDR", 640, 480)
        (self.root / "docs/a.png").write_bytes(png)
        self.assertEqual(self.faults('<img src="repo:docs/a.png" alt="A">'), [])
        text = (self.out / "hearth/index.html").read_text()
        self.assertIn('src="../img/a.png" width="640" height="480"', text)
        self.assertEqual((self.out / "img/a.png").read_bytes(), png)

    def test_a_directory_of_other_files_is_not_removed(self):
        self.out.mkdir(parents=True)
        (self.out / "mine.txt").write_text("keep")
        with self.assertRaises(pages.PageError):
            pages.build(self.root, self.out)
        self.assertTrue((self.out / "mine.txt").is_file())

    def test_a_bad_header_is_refused(self):
        for text in (
            "<h1>H</h1>",
            "---\ntitle: T\n---\n",
            "---\ntitle: T\ndescription: " + "x" * 161 + "\n---\n",
        ):
            with self.subTest(text=text[:30]), self.assertRaises(pages.PageError):
                pages.parse_source(text, "page.html")


if __name__ == "__main__":
    unittest.main()
