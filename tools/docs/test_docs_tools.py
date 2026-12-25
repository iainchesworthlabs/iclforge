#!/usr/bin/env python3
"""Tests for the documentation tools: the comment filter, and the list of versions."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import build_api_reference
import build_site
from doxygen_comments import convert


class CommentTest(unittest.TestCase):
    def check(self, source: str, expected: str) -> None:
        self.assertEqual(convert(source), expected)
        self.assertEqual(source.count("\n"), expected.count("\n"), "the line numbers must not move")

    def test_a_comment_above_a_declaration(self) -> None:
        self.check("// One.\n// Two.\nint a;", "/// One.\n/// Two.\nint a;")

    def test_a_comment_after_a_declaration_with_its_next_line(self) -> None:
        self.check(
            "int a;  // one\n        // two\nint b;", "int a;  ///< one\n        ///< two\nint b;"
        )

    def test_an_enumerator_and_a_parameter(self) -> None:
        self.check("    kA,  // a\n    kB = 0x2  // b", "    kA,  ///< a\n    kB = 0x2  ///< b")

    def test_the_first_free_comment_is_the_files(self) -> None:
        self.check(
            "#pragma once\n\n// The file.\n\n// Not a file.\n\nint a;",
            "#pragma once\n\n/// The file.\n/// \\file\n// Not a file.\n\nint a;",
        )

    def test_what_is_not_documentation_stays(self) -> None:
        for source in (
            "}  // namespace x",
            '#include "a.hpp"  // for b',
            "if (a) {  // why",
            'auto u = "http://x";',
            "/// done already",
            "// about the include\n#include <a>",
        ):
            self.check(source, source)

    def test_a_string_with_slashes_before_a_comment(self) -> None:
        self.check('auto u = "http://x";  // url', 'auto u = "http://x";  ///< url')

    def test_a_digit_separator_is_not_a_character(self) -> None:
        self.check("int a = 48'000;  // Hz", "int a = 48'000;  ///< Hz")

    def test_many_digit_separators_do_not_take_exponential_time(self) -> None:
        # With two ways to read each quote, this line would take longer than the test run.
        line = "0" + "'0" * 200 + '"'
        self.assertEqual(convert(line), line)

    def test_doxygen_syntax_is_escaped_outside_code(self) -> None:
        self.check("// a <b> #1 @x `c<d>`\nint a;", "/// a \\<b> \\#1 \\@x `c<d>`\nint a;")

    def test_code_that_goes_on_to_the_next_line(self) -> None:
        self.check("// see `a<\n// b>` <c>\nint a;", "/// see `a<\n/// b>` \\<c>\nint a;")

    def test_a_backtick_without_a_partner(self) -> None:
        self.check("// a ` <b>\nint a;", "/// a \\` \\<b>\nint a;")

    def test_a_drawn_heading_is_left_out(self) -> None:
        self.check("// --- levels -----\n// Text.\nint a;", "///\n/// Text.\nint a;")


class LibraryTest(unittest.TestCase):
    def test_the_installed_libraries_are_read_and_the_internal_ones_are_not(self) -> None:
        directories = build_api_reference.public_include_directories(build_api_reference.ROOT)
        self.assertIn("libs/ac3/include", directories)
        self.assertIn("libs/capi/include", directories)
        self.assertNotIn("libs/audio/include", directories)


class VersionTest(unittest.TestCase):
    def test_a_prerelease_comes_before_its_release(self) -> None:
        tags = [
            "v1.0.0",
            "v0.12.0-beta.1",
            "v1.0.0-rc.1",
            "v0.9.0-beta.10",
            "v0.9.0-beta.2",
            "v1.0.0-beta.3",
        ]
        self.assertEqual(
            sorted(tags, key=build_site.order),
            [
                "v0.9.0-beta.2",
                "v0.9.0-beta.10",
                "v0.12.0-beta.1",
                "v1.0.0-beta.3",
                "v1.0.0-rc.1",
                "v1.0.0",
            ],
        )

    def test_a_name_that_is_no_tag_is_refused(self) -> None:
        with self.assertRaises(ValueError):
            build_site.order("../v1.0.0")

    def test_a_release_that_is_not_published_is_built_and_the_others_stay(self) -> None:
        tags, missing = build_site.choose_versions(
            ["v0.12.0-beta.1", "v0.11.0-beta.1"],
            ["v0.13.0-beta.1", "v0.12.0-beta.1", "v0.10.0-beta.1", "nightly"],
        )
        self.assertEqual(tags, ["v0.13.0-beta.1", "v0.12.0-beta.1", "v0.11.0-beta.1"])
        self.assertEqual(missing, ["v0.13.0-beta.1"])

    def test_only_the_newest_versions_stay(self) -> None:
        published = [f"v1.{minor}.0" for minor in range(build_site.KEEP)]
        tags, missing = build_site.choose_versions(published, ["v2.0.0", "v0.12.0"])
        self.assertEqual(len(tags), build_site.KEEP)
        self.assertEqual(missing, ["v2.0.0"])
        self.assertNotIn("v1.0.0", tags)

    def test_the_index_lists_the_versions_and_names_the_latest(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            versions = Path(directory)
            build_site.write_index(versions, ["v0.2.0", "v0.1.0"])
            self.assertEqual(
                json.loads((versions / "versions.json").read_text(encoding="utf-8")),
                ["v0.2.0", "v0.1.0"],
            )
            self.assertIn(
                "url=../v0.2.0/", (versions / "latest/index.html").read_text(encoding="utf-8")
            )

    def test_an_old_page_says_so_and_is_not_indexed(self) -> None:
        page = build_site.mark_as_old(
            "<html><head><title>x</title></head><body class='a'>x", "v0.1.0", "../../"
        )
        self.assertIn('<head><meta name="robots" content="noindex">', page)
        self.assertIn("documentation of v0.1.0", page.split("<body class='a'>")[1])


if __name__ == "__main__":
    unittest.main()
