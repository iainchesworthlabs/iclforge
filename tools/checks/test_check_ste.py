"""Unit tests for check_ste.py, the check of the ASD-STE100 rules that a program can measure.

stdlib `unittest`, as the other tests here are: _static.yml's script-lint job installs no pytest.

Run: python3 -m unittest discover -s tools/checks -p 'test_*.py'
"""

import io
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import check_ste


def rules(text: str) -> list[str]:
    return [finding.rule for finding in check_ste.check(text)]


def sentence(count: int) -> str:
    return "The " + "word " * (count - 2) + "ends."


class Sentences(unittest.TestCase):
    def test_descriptive_limit_is_25_words(self) -> None:
        self.assertEqual(rules(sentence(25)), [])
        self.assertEqual(rules(sentence(26)), ["sentence"])

    def test_numbered_step_limit_is_20_words(self) -> None:
        self.assertEqual(rules("1. " + sentence(20)), [])
        self.assertEqual(rules("1. " + sentence(21)), ["sentence"])
        self.assertEqual(rules("- " + sentence(21)), [])

    def test_a_sentence_that_wraps_is_one_sentence(self) -> None:
        self.assertEqual(rules(sentence(26).replace("word word", "word\nword", 1)), ["sentence"])

    def test_code_and_a_link_target_do_not_add_words(self) -> None:
        self.assertEqual(rules(sentence(24)[:-1] + " `forge encode in.wav out.ac3 448`."), [])
        self.assertEqual(rules(sentence(24)[:-1] + " [x](a/very/long/path.md)."), [])

    def test_each_table_cell_is_read_alone(self) -> None:
        cell = sentence(20)
        self.assertEqual(rules(f"| {cell} | {cell} |\n|---|---|\n| {cell} | {cell} |"), [])
        self.assertEqual(rules(f"| a | {sentence(26)} |"), ["sentence"])


class Paragraphs(unittest.TestCase):
    def test_limit_is_6_sentences(self) -> None:
        self.assertEqual(rules("It works. " * 6), [])
        self.assertEqual(rules("It works. " * 7), ["paragraph"])


class Words(unittest.TestCase):
    def test_contraction(self) -> None:
        self.assertEqual(rules("It doesn't start."), ["contraction"])
        self.assertEqual(rules("It\u2019s ready."), ["contraction"])

    def test_possessive_is_not_a_contraction(self) -> None:
        self.assertEqual(rules("The encoder's output is correct."), [])

    def test_perfect_and_progressive_tenses(self) -> None:
        self.assertEqual(rules("The rate has changed."), ["tense"])
        self.assertEqual(rules("The stream is playing."), ["progressive"])
        self.assertEqual(rules("The file has a header."), [])

    def test_unapproved_word(self) -> None:
        self.assertEqual(rules("You should stop."), ["word"])
        self.assertEqual(rules("Released in May 2026."), [])


class Ignored(unittest.TestCase):
    def test_fence_comment_heading_and_svg(self) -> None:
        long = sentence(40)
        fence, svg = f"```\n{long}\n```", f"<svg>\n{long}\n</svg>"
        for text in (fence, f"<!-- {long} -->", f"# {long}", svg):
            with self.subTest(text=text[:12]):
                self.assertEqual(rules(text), [])

    def test_text_after_a_fence_is_read(self) -> None:
        self.assertEqual(rules("```\ncode\n```\n\nIt doesn't start."), ["contraction"])

    def test_ste_off_region_keeps_line_numbers(self) -> None:
        text = f"<!-- ste-off: a licence -->\n{sentence(40)}\n<!-- ste-on -->\n\nIt doesn't start."
        findings = check_ste.check(text)
        self.assertEqual([(f.line, f.rule) for f in findings], [(5, "contraction")])


class Command(unittest.TestCase):
    def run_main(self, text: str) -> tuple[int, str]:
        with tempfile.TemporaryDirectory() as directory:
            page = Path(directory) / "page.md"
            page.write_text(text, encoding="utf-8")
            out = io.StringIO()
            with redirect_stdout(out):
                code = check_ste.main([directory])
            return code, out.getvalue()

    def test_exit_codes(self) -> None:
        self.assertEqual(self.run_main("It works.")[0], 0)
        code, out = self.run_main("It doesn't work.")
        self.assertEqual(code, 1)
        self.assertIn("page.md:1: contraction: doesn't", out)

    def test_missing_path_is_a_usage_error(self) -> None:
        with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as caught:
            check_ste.main(["no/such/page.md"])
        self.assertEqual(caught.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
