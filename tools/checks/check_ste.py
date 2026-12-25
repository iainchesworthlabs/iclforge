#!/usr/bin/env python3
"""Check Markdown pages against the measurable rules of ASD-STE100.

ASD-STE100 (Simplified Technical English) has writing rules and a dictionary.
The rules that a program can measure are checked here:

  sentence     more than 25 words, or 20 in a numbered step
  paragraph    more than 6 sentences
  contraction  "don't", "it's"
  tense        "has been", "have changed": STE has no perfect tenses
  progressive  "is running": STE has no progressive tenses
  word         a word that UNAPPROVED lists, with the word to use

    python3 tools/checks/check_ste.py docs/quickstart.md README.md
    python3 tools/checks/check_ste.py --summary docs

A page with no findings obeys these rules. It is not proof of compliance: the
ASD-STE100 dictionary is ASD's copyright and is not in this repository, so
UNAPPROVED is a short list and a person must still read the page.

Code, HTML, link targets and headings are ignored, and so is the text between
<!-- ste-off --> and <!-- ste-on -->, which is for text that must not change (a
licence notice, a quotation). Each table cell is read as a paragraph.

Exit code: 0 with no findings, 1 with findings, 2 for a usage error.
"""

from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass
from pathlib import Path

MAX_DESCRIPTIVE = 25
MAX_PROCEDURAL = 20
MAX_SENTENCES = 6

# Word or phrase (a regular expression, matched as whole words) -> what to write.
UNAPPROVED = {
    r"utili[sz]e[sd]?": "use",
    r"ensures?|ensured": "make sure",
    r"should": "must, or give the instruction",
    r"may|might": "can",
    r"via": "through, or with",
    r"whilst": "while",
    r"however": "but",
    r"prior to": "before",
    r"in order to": "to",
    r"requires?|required": "it is necessary, or must have",
    r"allows?|allowed": "let, or can",
    r"performs?|performed": "do",
    r"provides?|provided": "give, or supply",
    r"obtains?|obtained": "get",
    r"attempts?|attempted": "try",
    r"commences?|commenced": "start",
    r"terminates?|terminated": "stop",
    r"approximately": "about: write the number and its tolerance",
    r"numerous": "many",
    r"additionally|furthermore|moreover": "also",
    r"e\.g\.|i\.e\.|etc\.?": "for example, that is",
    r"simply|just|actually|basically|really": "remove the word",
    r"whether or not": "if",
    r"rather than": "not, or instead of",
}

APOSTROPHE = "['\u2019]"
CONTRACTION = re.compile(
    rf"\b(?:\w+n{APOSTROPHE}t"
    rf"|(?:it|that|there|here|what|who|let|he|she){APOSTROPHE}s"
    rf"|\w+{APOSTROPHE}(?:re|ve|ll|d|m))\b",
    re.I,
)
PARTICIPLE = (
    r"(?:\w+ed|been|done|made|given|taken|seen|run|read|written|built|sent|set|found|had|become"
    r"|shown|put)"
)
PERFECT = re.compile(
    rf"\b(?:has|have|had)\s+(?:(?:not|never|also|only|already)\s+)?{PARTICIPLE}\b", re.I
)
PROGRESSIVE = re.compile(
    r"\b(?:is|are|was|were|be|been)\s+(?:(?:not|still|now|also)\s+)?(\w{2,}ing)\b", re.I
)
NOT_PROGRESSIVE = {"during", "nothing", "something", "anything", "everything", "string", "missing"}

FENCE = re.compile(r"^\s*(`{3,}|~{3,})")
ITEM = re.compile(r"^(\s*)([-*+]|\d+[.)])\s+(.*)$")
SEPARATOR = re.compile(r"^\s*\|?[\s:|-]+\|?\s*$")
SKIPPED_LINE = re.compile(r'^\s*(?:#{1,6}\s|===|--8<--|\[[^\]]+\]:\s|(?:(?:---+|\*\*\*+)\s*$))')
ADMONITION = re.compile(r"^\s*(?:!!!|\?\?\?\+?)\s")
SENTENCE_END = re.compile(r"(?<=[.!?:])[\"”)*_]*\s+(?=[\"“(*_\[]*[A-Z0-9`])")


@dataclass(frozen=True)
class Block:
    line: int
    text: str
    procedural: bool


@dataclass(frozen=True)
class Finding:
    line: int
    rule: str
    detail: str


def _blank(match: re.Match[str]) -> str:
    """Remove a span and keep its line breaks, so that line numbers hold."""
    return "\n" * match.group(0).count("\n")


def _strip_blocks(text: str) -> str:
    text = re.sub(r"\A---\n.*?\n---\n", _blank, text, flags=re.S)
    text = re.sub(r"<!--\s*ste-off\b.*?<!--\s*ste-on\s*-->", _blank, text, flags=re.S)
    text = re.sub(r"<!--.*?-->", _blank, text, flags=re.S)
    return re.sub(r"<(svg|style|script)\b.*?</\1>", _blank, text, flags=re.S | re.I)


def _inline(text: str) -> str:
    """Reduce inline markup to the words that a reader sees. Code is one word."""
    text = re.sub(r"(`+)(?:(?!\1).)+?\1", "CODE", text, flags=re.S)
    text = re.sub(r"!\[[^\]]*\]\([^)]*\)", "", text)
    text = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", text)
    text = re.sub(r"\[([^\]]+)\]\[[^\]]*\]", r"\1", text)
    text = re.sub(r"<[^>\n]+>", " ", text)
    return re.sub(r"(?<!\w)[*_]{1,3}|[*_]{1,3}(?!\w)", "", text)


def blocks(text: str) -> list[Block]:
    """The paragraphs, list items and table cells of a page."""
    found: list[Block] = []
    current: list[str] = []
    start = 0
    procedural = False
    fence = ""

    def flush() -> None:
        nonlocal current, procedural
        if current:
            found.append(Block(start, _inline(" ".join(current)), procedural))
        current = []
        procedural = False

    for number, line in enumerate(_strip_blocks(text).split("\n"), 1):
        mark = FENCE.match(line)
        if fence:
            if mark and mark.group(1).startswith(fence):
                fence = ""
            continue
        if mark:
            flush()
            fence = mark.group(1)
            continue
        if not line.strip() or SKIPPED_LINE.match(line) or ADMONITION.match(line):
            flush()
            continue
        if line.lstrip().startswith("|"):
            flush()
            if not SEPARATOR.match(line):
                protected = re.sub(r"`[^`]*`", "CODE", line)
                for cell in re.split(r"(?<!\\)\|", protected.strip().strip("|")):
                    if cell.strip():
                        found.append(Block(number, _inline(cell.strip()), False))
            continue
        item = ITEM.match(line)
        if item:
            flush()
            start = number
            current = [item.group(3)]
            procedural = item.group(2)[0].isdigit()
            continue
        if not current:
            start = number
        current.append(line.strip().lstrip("> "))
    flush()
    return found


def sentences(text: str) -> list[str]:
    return [part for part in SENTENCE_END.split(text) if re.search(r"\w", part)]


def words(sentence: str) -> int:
    """Count words as STE does: a hyphenated word is one, and so is a number."""
    return sum(1 for token in sentence.split() if re.search(r"\w", token))


def check(text: str) -> list[Finding]:
    findings: list[Finding] = []
    for block in blocks(text):
        parts = sentences(block.text)
        limit = MAX_PROCEDURAL if block.procedural else MAX_DESCRIPTIVE
        if len(parts) > MAX_SENTENCES:
            detail = f"{len(parts)} sentences, the limit is {MAX_SENTENCES}"
            findings.append(Finding(block.line, "paragraph", detail))
        for part in parts:
            count = words(part)
            if count > limit:
                detail = f"{count} words, the limit is {limit}: {part[:60]}..."
                findings.append(Finding(block.line, "sentence", detail))
        for match in CONTRACTION.finditer(block.text):
            findings.append(Finding(block.line, "contraction", match.group(0)))
        for match in PERFECT.finditer(block.text):
            findings.append(Finding(block.line, "tense", match.group(0)))
        for match in PROGRESSIVE.finditer(block.text):
            if match.group(1).lower() not in NOT_PROGRESSIVE:
                findings.append(Finding(block.line, "progressive", match.group(0)))
        for pattern, instead in UNAPPROVED.items():
            whole_word = rf"(?<![\w-])(?:{pattern})(?![\w-])"
            for match in re.finditer(whole_word, block.text, re.I):
                if match.group(0) == "May":  # the month
                    continue
                findings.append(Finding(block.line, "word", f"{match.group(0)!r}: {instead}"))
    return findings


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=(__doc__ or "").split("\n", 1)[0])
    parser.add_argument("paths", nargs="+", type=Path, help="Markdown files or directories")
    parser.add_argument("--summary", action="store_true", help="print one count per file")
    args = parser.parse_args(argv)

    files: list[Path] = []
    for path in args.paths:
        if path.is_dir():
            files.extend(sorted(path.rglob("*.md")))
        elif path.is_file():
            files.append(path)
        else:
            parser.error(f"no such file or directory: {path}")

    total = 0
    for path in files:
        findings = check(path.read_text(encoding="utf-8"))
        total += len(findings)
        if args.summary:
            print(f"{len(findings):5d}  {path}")
        else:
            for finding in findings:
                print(f"{path}:{finding.line}: {finding.rule}: {finding.detail}")
    print(f"{total} finding(s) in {len(files)} file(s)")
    return 1 if total else 0


if __name__ == "__main__":
    sys.exit(main())
