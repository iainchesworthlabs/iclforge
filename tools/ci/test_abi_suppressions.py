"""The Experimental names in abi-suppressions.ini are names that the installed headers have.

A rule for a name that was renamed or removed hides nothing and tells nobody, so the ABI gate
would report the renamed part again, or a later Public type could take the old name and be
hidden. stdlib only.
"""

from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RULES = ROOT / "tools" / "ci" / "abi-suppressions.ini"
C_HEADER = ROOT / "libs" / "capi" / "include" / "iclforge_c" / "iclforge.h"


def rules() -> list[str]:
    """The name patterns of the rules for this project's own names."""
    patterns = re.findall(r"^\s*name_regexp = (.+)$", RULES.read_text(encoding="utf-8"), re.M)
    return [p for p in patterns if "iclforge" in p]


def names(pattern: str) -> list[str]:
    """The alternatives of a pattern, without the ones that are patterns themselves."""
    inside = re.search(r"\((iclforge_[^()]+|[A-Za-z_][^()]+)\)(?=[($])", pattern).group(1)
    return [n for n in inside.split("|") if "[" not in n]


def identifiers(path: Path) -> set[str]:
    return set(re.findall(r"\w+", path.read_text(encoding="utf-8")))


class Suppressions(unittest.TestCase):
    def test_each_cxx_name_is_in_the_headers_of_its_library(self):
        found = 0
        for pattern in rules():
            library = re.match(r"\^iclforge::(\w+)::", pattern)
            if not library:
                continue
            words = set()
            for path in (ROOT / "libs" / library.group(1) / "include").rglob("*.hpp"):
                words |= identifiers(path)
            for name in names(pattern):
                with self.subTest(name=name):
                    self.assertTrue(name.rsplit("::", 1)[-1] in words, "not in the headers")
                    found += 1
        self.assertGreater(found, 40)

    def test_each_c_name_is_in_the_c_header(self):
        words = identifiers(C_HEADER)
        found = 0
        for pattern in rules():
            if not pattern.startswith("^(iclforge_"):
                continue
            for name in names(pattern):
                with self.subTest(name=name):
                    self.assertTrue(name in words, "not in the header")
                    found += 1
        self.assertGreater(found, 15)

    def test_a_public_type_is_not_hidden(self):
        for name in (
            "iclforge::ac4::EncoderConfig",
            "iclforge::ac4::v1::EncoderConfig",
            "iclforge::ac4::Encoder::encode",
            "iclforge::truehd::v1::DecoderConfig",
            "iclforge::truehd::EncoderConfig",
            "iclforge::iab::parse_mxf_iab",
            "iclforge_ac4_encoder_config",
            "iclforge_ac4_encoder_config_t",
            "iclforge_truehd_encoder_encode",
        ):
            for pattern in rules():
                with self.subTest(name=name, pattern=pattern[:40]):
                    self.assertIsNone(re.search(pattern, name))

    def test_an_experimental_name_is_hidden_with_and_without_the_version(self):
        for name in (
            "iclforge::ac4::EncoderConfig::Experimental",
            "iclforge::ac4::v1::ObjectsConfig",
            "iclforge::truehd::v1::AtmosConfig",
            "iclforge_truehd_atmos_config_t",
            "iclforge_truehd_decoded_object_state",
        ):
            with self.subTest(name=name):
                self.assertTrue(any(re.search(p, name) for p in rules()))


if __name__ == "__main__":
    unittest.main()
