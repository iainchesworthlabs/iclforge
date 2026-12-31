"""Unit tests for check_qml_plain_text.py: which QML text Qt could read as HTML.

stdlib `unittest`, as the script is stdlib-only: this runs in _static.yml's static job.
"""

import io
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import check_qml_plain_text as cq


class QmlPlainText(unittest.TestCase):
    def lines(self, qml: str) -> list[int]:
        return [line for line, _ in cq.scan(qml)]

    def test_text_that_is_fixed_in_the_file_passes(self) -> None:
        for text in (
            '"Play"',
            'qsTr("Play")',
            'qsTr("Reset", "decryption keys")',
            'qsTr("One " + "two")',
            'root.on ? qsTr("On") : qsTr("Off")',
            '"+" + (root.step / 1000).toFixed(1) + " s"',
            'qsTr("%1 dB").arg(root.gain.toFixed(1))',
            'qsTr("On %1").arg(Theme.plain(root.name))',
            'a\n    ? "x"\n    : b ? "y" : "z"',
            '{ if (root.on) { return "On"; } return qsTr("Off"); }',
        ):
            with self.subTest(text=text):
                self.assertEqual(self.lines(f"Text {{\n    text: {text}\n    color: c\n}}"), [])
                self.assertEqual(self.lines(f"Button {{ text: {text} }}"), [])

    def test_other_text_fails(self) -> None:
        for text in (
            "root.name",
            "`${root.name}`",
            'root.name || "none"',
            "root.name ?? root.gain.toFixed(1)",
            'qsTr("On %1").arg(root.name)',
            'qsTr("%1 on %2").arg("a").arg(root.name)',
            'root.on ? "On" : root.name',
            '"On " + root.name',
            '"On "\n        + root.name',
            "Theme.plain(root.a) + root.b",
            '{ if (root.on) { return root.name; } return "Off"; }',
        ):
            with self.subTest(text=text):
                self.assertEqual(self.lines(f"Item {{\n  Text {{ text: {text} }}\n}}"), [2])
                self.assertEqual(self.lines(f"Item {{\n  Button {{ text: {text} }}\n}}"), [2])

    def test_a_text_that_something_else_sets_fails(self) -> None:
        self.assertEqual(self.lines("component Note: Text { color: c }"), [1])
        self.assertEqual(self.lines("SectionHeader {\n  Text { id: label }\n}"), [2])

    def test_plain_text_passes(self) -> None:
        self.assertEqual(self.lines("PlainText { text: root.name }"), [])
        self.assertEqual(self.lines("Text { textFormat: Text.PlainText; text: root.name }"), [])

    def test_a_qualified_type_is_read(self) -> None:
        self.assertEqual(self.lines("QQC.Label { text: root.name }"), [1])
        self.assertEqual(self.lines("QQC.ComboBox { model: root.names }"), [1])

    def test_a_native_menu_passes(self) -> None:
        self.assertEqual(self.lines("Platform.MenuItem { text: root.name }"), [])

    def test_markup_takes_only_plain_values(self) -> None:
        for kind in ("StyledText", "RichText", "MarkdownText", "AutoText"):
            with self.subTest(kind=kind):
                head = f"Text {{ textFormat: Text.{kind}; text: "
                self.assertEqual(self.lines(head + 'qsTr("<b>%1</b>").arg(root.name) }'), [1])
                self.assertEqual(
                    self.lines(head + 'qsTr("<b>%1</b>").arg(Theme.plain(root.name)) }'), []
                )
                self.assertEqual(self.lines(f"Body {{ textFormat: Text.{kind} }}"), [1])

    def test_the_title_of_a_dialog_and_a_tool_tip_are_read(self) -> None:
        self.assertEqual(self.lines("Dialog { title: root.name }"), [1])
        self.assertEqual(self.lines("Item {\n  ToolTip.text: root.name\n}"), [2])
        self.assertEqual(self.lines("Item {\n  QQC.ToolTip.text: Theme.plain(root.name)\n}"), [])

    def test_a_combo_box_needs_a_delegate_for_other_rows(self) -> None:
        self.assertEqual(self.lines('ComboBox { model: ["a", qsTr("b")] }'), [])
        self.assertEqual(self.lines('ComboBox { model: [{ label: qsTr("a"), value: 1 }] }'), [])
        self.assertEqual(self.lines("ComboBox { model: root.names }"), [1])
        self.assertEqual(self.lines('ComboBox { model: ["a"].concat(root.names) }'), [1])
        self.assertEqual(self.lines("ComboBox { model: [{ label: root.name }] }"), [1])
        self.assertEqual(
            self.lines("ComboBox { model: root.names; delegate: Row { PlainText { } } }"), []
        )

    def test_comments_and_strings_are_not_read(self) -> None:
        self.assertEqual(self.lines("// Text { text: root.name }\n/* Text { } */"), [])
        self.assertEqual(self.lines('Item { property string a: "Text { text: b }" }'), [])

    def test_only_the_objects_own_text_counts(self) -> None:
        self.assertEqual(self.lines('Text {\n  Item { property string text: "a" }\n}'), [1])
        self.assertEqual(self.lines('Text {\n  text: "a"\n  Item { property var text: b }\n}'), [])

    def test_the_tree_is_read_and_an_empty_one_fails(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            subprocess.run(["git", "-C", tmp, "init", "-q"], check=True)
            out = io.StringIO()
            with redirect_stdout(out):
                self.assertEqual(cq.main(["--root", tmp]), 1)
            self.assertIn("nothing was checked", out.getvalue())
            page = root / "apps/x/assets/qml/Page.qml"
            page.parent.mkdir(parents=True)
            page.write_text("Item {\n  Text { text: root.name }\n}\n", encoding="utf-8")
            subprocess.run(["git", "-C", tmp, "add", "."], check=True)
            out = io.StringIO()
            with redirect_stdout(out):
                self.assertEqual(cq.main(["--root", tmp]), 1)
            self.assertIn("FAIL: apps/x/assets/qml/Page.qml:2:", out.getvalue())
            self.assertIn("PlainText", out.getvalue())


if __name__ == "__main__":
    unittest.main()
