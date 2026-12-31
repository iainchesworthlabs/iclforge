"""Unit tests for freeze_abi.py, which moves the tree to the v1.0.0 binary interface.

What they pin: every way a file opens the project's namespace is changed and every way it only
names it is not, a second run changes nothing, and the last test runs it over the real tree
(without writing), so a spelling the script does not know fails here and not on release day.

Run: python3 -m unittest discover -s tools/release -p 'test_*.py'
"""

import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import freeze_abi
from check_namespaces import blocks, mask

LIBRARY = "libs/ac3/src/x.cpp"


class FreezeCxx(unittest.TestCase):
    def check(self, before: str, after: str) -> None:
        self.assertEqual(freeze_abi.freeze(LIBRARY, before)[1], after)
        self.assertEqual(freeze_abi.freeze(LIBRARY, after)[1], after, "a second run changed it")

    def test_a_block_moves_into_the_inline_namespace(self) -> None:
        self.check("namespace iclforge::ac3 {\n}\n", "namespace iclforge::inline v1::ac3 {\n}\n")
        self.check("namespace iclforge {\n}\n", "namespace iclforge::inline v1 {\n}\n")
        self.check(
            "namespace iclforge::ac3::io\n{\n}\n", "namespace iclforge::inline v1::ac3::io\n{\n}\n"
        )
        self.check(
            "namespace iclforge { namespace ac4 {\n}}\n",
            "namespace iclforge::inline v1 { namespace ac4 {\n}}\n",
        )

    def test_a_use_of_the_name_stays(self) -> None:
        for text in (
            "using namespace iclforge::ac3;\n",
            "namespace io = iclforge::ac3::io;\n",
            "iclforge::ac3::FrameEncoder encoder;\n",
            "void iclforge::ac3::f() {}\n",
            "namespace iclforge_probe {\n}\n",
            "// namespace iclforge::ac3 {\n",
            'const char* s = "namespace iclforge::ac3 {";\n',
            "}  // namespace iclforge::ac3\n",
            "namespace iclforge::hearth::ui {\n}\n",
        ):
            with self.subTest(text):
                self.check(text, text)

    def test_line_endings_stay(self) -> None:
        self.check("namespace iclforge {\r\n}\r\n", "namespace iclforge::inline v1 {\r\n}\r\n")


class FreezeTheRest(unittest.TestCase):
    def test_a_generator_writes_the_new_block(self) -> None:
        before = 'lines = ["namespace iclforge::dsp {", "}  // namespace iclforge::dsp"]\n'
        after = (
            'lines = ["namespace iclforge::inline v1::dsp {", "}  // namespace iclforge::dsp"]\n'
        )
        self.assertEqual(freeze_abi.freeze("tools/generators/gen_x.py", before)[1], after)
        self.assertEqual(freeze_abi.freeze("tools/generators/gen_x.py", after)[1], after)

    def test_a_mangled_name_gets_the_namespace(self) -> None:
        before = "-Wl,--undefined=_ZN8iclforge8internal4zoneEv"
        after = "-Wl,--undefined=_ZN8iclforge2v18internal4zoneEv"
        self.assertEqual(freeze_abi.freeze("firmware/x/CMakeLists.txt", before)[1], after)
        self.assertEqual(freeze_abi.freeze("firmware/x/CMakeLists.txt", after)[1], after)
        prefix = "pattern='^_ZN8iclforge'"
        self.assertEqual(freeze_abi.freeze("tools/checks/x.sh", prefix)[1], prefix)

    def test_an_allowlist_names_the_new_symbols(self) -> None:
        path = "tools/ci/abi-allowlist/libiclforge_ac3.so.txt"
        before = "iclforge::ac3::f(iclforge::ac3::A const&)\niclforge_version\n"
        after = "iclforge::v1::ac3::f(iclforge::v1::ac3::A const&)\niclforge_version\n"
        self.assertEqual(freeze_abi.freeze(path, before)[1], after)
        self.assertEqual(freeze_abi.freeze(path, after)[1], after)

    def test_the_gate_enforces(self) -> None:
        text = (freeze_abi.REPO / freeze_abi.GATE).read_text(encoding="utf-8")
        after = freeze_abi.freeze(freeze_abi.GATE, text)[1]
        self.assertEqual(re.findall(r"(?m)^\s*ABI_ENFORCE: (.*)$", after), ["'true'"])


class TheRealTree(unittest.TestCase):
    def test_every_block_of_the_project_is_reached(self) -> None:
        missed: list[str] = []
        for name in freeze_abi.tracked_files(freeze_abi.REPO):
            if not name.endswith(freeze_abi.CXX_SUFFIXES):
                continue
            text = (freeze_abi.REPO / name).read_bytes().decode("utf-8", "replace")
            masked = mask(freeze_abi.freeze(name, text)[1])
            # Read by the braces, so by other means than the pattern that made the change.
            for block in blocks(masked):
                if block.named and block.path[0] == "iclforge":
                    head = masked[block.head : block.open]
                    hearth = name.startswith("apps/hearth/") and block.path[1:2] == ("hearth",)
                    if "iclforge" in head and "inline v1" not in head and not hearth:
                        missed.append(f"{name}: {' '.join(head.split())}")
        self.assertEqual(missed, [])

    def test_a_translated_class_is_outside_the_inline_namespace(self) -> None:
        """Qt looks for a message by the full name of its class, so v1 would lose the message."""
        contexts = {
            name
            for path in (freeze_abi.REPO / "apps").rglob("*.ts")
            if "build" not in path.parts
            for name in re.findall(r"<name>(iclforge::[^<]*)</name>", path.read_text("utf-8"))
        }
        self.assertTrue(contexts)
        self.assertEqual([c for c in contexts if not c.startswith("iclforge::hearth::")], [])


if __name__ == "__main__":
    unittest.main()
