#!/usr/bin/env python3
"""Fail when a QML file of the applications lets Qt guess that text is HTML.

A Qt Quick `Text` has `textFormat: Text.AutoText` unless told otherwise. It then reads a string with
a tag in it as HTML, and gets the images that the HTML names, from the network or from a Windows
share. The strings that the windows show come from network devices, streams, file names, audio
devices and drivers, so whoever wrote one could make the application open an address. This check
runs in the static job, on every pull request.

It reads every tracked apps/**/assets/qml/*.qml. Text is FIXED when the file itself holds all of it:
string literals, `qsTr()` of literals, numbers and `toFixed()`. `Theme.plain(...)` counts as fixed,
since Qt finds no tag in what it gives, and so do `?:`, `+`, `.arg()`, arrays, objects and function
bodies whose parts are all fixed. For all other text:

  - `Text` and `Label` must be `PlainText` (apps/shared/theme/assets/qml/PlainText.qml), or have
    `textFormat: Text.PlainText`. One with no `text:` of its own counts: something else sets it.
  - The text of a stock control (`Button`, `CheckBox`, `MenuItem`, `ItemDelegate`, the title of a
    `Dialog`, `ToolTip.text` and so on), which has no `textFormat`, must have `Theme.plain(...)`
    around what is not fixed.
  - A stock `ComboBox` must have a `delegate` of its own, as `PlainComboBox` and `AppComboBox` do.
  - `Text.StyledText`, `Text.RichText`, `Text.MarkdownText` and `Text.AutoText` are for fixed text:
    a value in the markup must be in `Theme.plain(...)`.

A type that a file declares itself (`component Note: PlainText`), or that has a file of its own, is
checked where it is declared.

Stdlib-only, and runnable the same way locally:

    python3 tools/checks/check_qml_plain_text.py [--root <repo>]

Its own suite is test_check_qml_plain_text.py.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

HERE = Path(__file__).resolve().parent

TEXTS = frozenset({"Text", "Label"})
# The stock controls that draw `text` or `title` with a Text of their own.
CONTROLS = frozenset(
    {
        "Button",
        "CheckBox",
        "CheckDelegate",
        "DelayButton",
        "Dialog",
        "GroupBox",
        "ItemDelegate",
        "Menu",
        "MenuItem",
        "Action",
        "RadioButton",
        "RadioDelegate",
        "RoundButton",
        "SwipeDelegate",
        "Switch",
        "SwitchDelegate",
        "TabButton",
        "ToolButton",
        "ToolTip",
    }
)
MARKUP = re.compile(r"\bText\.(StyledText|RichText|MarkdownText|AutoText)\b")

_OBJECT = re.compile(r"(?:^|[\s:\[,(;{])((?:[A-Z]\w*\.)?[A-Z]\w*)(?:\s+on\s+[\w.]+)?\s*$")
_BINDING = re.compile(
    r"(?<![\w.])(?:(?:default|readonly|required)\s+)*(?:property\s+[\w<>.]+\s+)?([A-Za-z][\w.]*)\s*:"
)
_LITERAL = re.compile(r"""(?:"_*"|'_*'|`_*`)""")
_TRANSLATED = re.compile(
    r"""(?:qsTr|qsTranslate|QT_TR_NOOP)\s*\(\s*(?:"_*"|'_*'|[\s+,])+(?:-1\s*,\s*[^()]*)?\)"""
)

GUIDANCE = (
    "Qt reads text with a tag in it as HTML, and opens the addresses that the HTML names:\n"
    "  - write PlainText { } in place of Text { } when the text is not fixed in the file;\n"
    "  - give a stock control Theme.plain(text), and a ComboBox the type PlainComboBox;\n"
    "  - put a value into markup only as Theme.plain(value).\n"
    "See tools/checks/check_qml_plain_text.py and apps/shared/theme/assets/qml/PlainText.qml."
)


@dataclass(frozen=True)
class Finding:
    path: str
    line: int
    what: str


def mask(src: str) -> str:
    """`src` with comments blanked and the inside of string literals as `_`, offsets kept."""
    out = list(src)

    def blank(start: int, end: int, by: str) -> None:
        for k in range(start, min(end, len(src))):
            if src[k] != "\n":
                out[k] = by

    i = 0
    while i < len(src):
        if src.startswith("//", i):
            end = src.find("\n", i)
            end = len(src) if end < 0 else end
            blank(i, end, " ")
            i = end
        elif src.startswith("/*", i):
            end = src.find("*/", i + 2)
            end = len(src) if end < 0 else end + 2
            blank(i, end, " ")
            i = end
        elif src[i] in "\"'`":
            quote = src[i]
            end = i + 1
            holds_value = False
            while end < len(src) and src[end] != quote:
                holds_value = holds_value or (quote == "`" and src.startswith("${", end))
                end += 2 if src[end] == "\\" else 1
            # A template literal with a value in it is not fixed text.
            blank(i + 1, end, "$" if holds_value else "_")
            i = end + 1
        else:
            i += 1
    return "".join(out)


def _split(expr: str, separators: str) -> list[str]:
    """`expr` split at the separators that are outside every bracket."""
    parts, depth, start = [], 0, 0
    for i, c in enumerate(expr):
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif depth == 0 and c in separators:
            parts.append(expr[start:i])
            start = i + 1
    parts.append(expr[start:])
    return parts


def _ternary(expr: str) -> tuple[str, str] | None:
    """The two results of the `?:` that is outside every bracket, or None."""
    depth, nested, question = 0, 0, -1
    for i, c in enumerate(expr):
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif depth:
            continue
        elif c == "?" and expr[i + 1 : i + 2] not in (".", "?") and expr[i - 1 : i] != "?":
            if question < 0:
                question = i
            else:
                nested += 1
        elif c == ":" and question >= 0:
            if nested == 0:
                return expr[question + 1 : i], expr[i + 1 :]
            nested -= 1
    return None


def _arguments_end(expr: str, start: int) -> int:
    """The index of the bracket that closes the one at `start`."""
    depth = 0
    for i in range(start, len(expr)):
        if expr[i] in "([{":
            depth += 1
        elif expr[i] in ")]}":
            depth -= 1
            if depth == 0:
                return i
    return -1


def _statement_end(expr: str, start: int) -> int:
    depth = 0
    for i in range(start, len(expr)):
        if expr[i] in "([{":
            depth += 1
        elif expr[i] in ")]}":
            depth -= 1
        if depth < 0 or (depth == 0 and expr[i] == ";"):
            return i
    return len(expr)


def fixed(expr: str) -> bool:
    """Whether the (masked) expression can only give text that the file itself holds."""
    expr = expr.strip().rstrip(";").strip()
    if not expr:
        return False
    results = _ternary(expr)
    if results is not None:
        return fixed(results[0]) and fixed(results[1])
    terms = _split(expr, "+")
    if len(terms) > 1:
        return all(fixed(t) for t in terms)
    if _LITERAL.fullmatch(expr) or re.fullmatch(r"-?[\d.]+|true|false", expr):
        return True
    if re.fullmatch(r"[\w\s.()\[\]*/-]+\.toFixed\(\s*\d*\s*\)", expr):
        return True
    call = re.match(r"Theme\.plain\s*\(", expr)
    if call is not None:
        return _arguments_end(expr, call.end() - 1) == len(expr) - 1
    if expr[0] == "(" and _arguments_end(expr, 0) == len(expr) - 1:
        return fixed(expr[1:-1])
    if expr[0] == "[" and _arguments_end(expr, 0) == len(expr) - 1:
        return all(fixed(e) for e in _split(expr[1:-1], ",") if e.strip())
    if expr[0] == "{" and re.search(r"\breturn\b", expr):
        # A function body: what it returns, with every nested block's own return among them.
        returned = [m.end() for m in re.finditer(r"\breturn\b", expr)]
        return all(fixed(expr[at : _statement_end(expr, at)]) for at in returned)
    if expr[0] == "{" and _arguments_end(expr, 0) == len(expr) - 1:
        entries = [e for e in _split(expr[1:-1], ",") if e.strip()]
        return all(
            ":" in e and re.match(r"\s*[\w\"']+\s*:", e) is not None and fixed(e.split(":", 1)[1])
            for e in entries
        )
    # A translation, and the .arg() calls after it.
    base = _TRANSLATED.match(expr)
    if base is None:
        return False
    at = base.end()
    while at < len(expr):
        call = re.compile(r"\s*\.arg\s*\(").match(expr, at)
        if call is None:
            return not expr[at:].strip()
        end = _arguments_end(expr, call.end() - 1)
        if end < 0 or not all(fixed(a) for a in _split(expr[call.end() : end], ",")):
            return False
        at = end + 1
    return True


def closers(masked: str) -> dict[int, int]:
    """The offset of each opening bracket to the offset of the one that closes it."""
    found, stack = {}, []
    for m in re.finditer(r"[()\[\]{}]", masked):
        if m.group() in "([{":
            stack.append(m.start())
        elif stack:
            found[stack.pop()] = m.start()
    return found


def objects(masked: str) -> list[tuple[str, int, int]]:
    """Each QML object as its type, and the offsets of its two braces."""
    found, stack = [], []
    for m in re.finditer(r"[{}]", masked):
        if m.group() == "{":
            t = _OBJECT.search(masked[max(0, m.start() - 160) : m.start()])
            stack.append((t.group(1) if t else None, m.start()))
        elif stack:
            kind, start = stack.pop()
            if kind:
                found.append((kind, start, m.start()))
    return sorted(found, key=lambda o: o[1])


def bindings(
    masked: str, closes: dict[int, int], start: int, end: int
) -> dict[str, tuple[int, str]]:
    """The object's own bindings: name to offset and (masked) expression."""
    found: dict[str, tuple[int, str]] = {}
    at = start + 1
    while at < end:
        c = masked[at]
        if c == "{":
            at = closes.get(at, end) + 1
            continue
        m = _BINDING.match(masked, at) if c.isalpha() else None
        if m is None:
            word = re.compile(r"\w+").match(masked, at)
            at = word.end() if word else at + 1
            continue
        stop = m.end()
        while stop < end:
            c = masked[stop]
            if c in "([{":
                stop = closes.get(stop, end)
            elif c == ";":
                break
            elif c == "\n":
                before, after = masked[m.end() : stop].rstrip(), masked[stop:end].lstrip()
                goes_on = (
                    not before
                    or before[-1] in "?:+-*/&|,(=<>"
                    or (after[:1] in tuple("?:+-*/&|.,=<>"))
                )
                if not goes_on:
                    break
            stop += 1
        found[m.group(1)] = (m.start(), masked[m.end() : stop].strip())
        at = stop
    return found


def scan(src: str) -> list[tuple[int, str]]:
    """The (1-based line, what) of each finding in one file."""
    masked = mask(src)
    closes = closers(masked)
    found: list[tuple[int, str]] = []

    def add(offset: int, what: str) -> None:
        found.append((masked.count("\n", 0, offset) + 1, what))

    for kind, start, end in objects(masked):
        name = kind.rsplit(".", 1)[-1]
        # Qt.labs.platform draws native menus, which show plain text.
        own = bindings(masked, closes, start, end)
        for tip, (at, expr) in own.items():
            if tip.endswith("ToolTip.text") and not fixed(expr):
                add(at, "ToolTip.text is not fixed: use Theme.plain()")
        if "textFormat" in own:
            at, expr = own["textFormat"]
            if MARKUP.search(expr) and not ("text" in own and fixed(own["text"][1])):
                add(at, f"{expr} with text that is not fixed: use Theme.plain()")
        if kind.startswith("Platform."):
            continue
        if name in TEXTS:
            if "textFormat" not in own and not ("text" in own and fixed(own["text"][1])):
                add(start, f"{name} with text that is not fixed: use PlainText")
        elif name in CONTROLS:
            for key in ("text", "title"):
                if key in own and not fixed(own[key][1]):
                    add(own[key][0], f"{name}.{key} is not fixed: use Theme.plain()")
        elif name == "ComboBox" and not (
            "delegate" in own or ("model" in own and fixed(own["model"][1]))
        ):
            add(start, "ComboBox with a model that is not fixed: use PlainComboBox")
    return sorted(found)


def tracked(root: Path) -> list[str]:
    out = subprocess.run(
        ["git", "-C", str(root), "ls-files", "-z", "--", "apps"], capture_output=True, check=True
    ).stdout.decode("utf-8", "surrogateescape")
    return sorted(
        f
        for f in out.split("\0")
        if f.endswith(".qml") and "/assets/qml/" in f and (root / f).is_file()
    )


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("--root", default=str(HERE.parents[1]), help="the repository")
    root = Path(ap.parse_args(argv).root)
    files = tracked(root)
    if not files:
        print(f"FAIL: no apps/**/assets/qml/*.qml under {root}: nothing was checked")
        return 1
    findings = [
        Finding(f, line, what)
        for f in files
        for line, what in scan((root / f).read_text(encoding="utf-8"))
    ]
    for x in findings:
        print(f"FAIL: {x.path}:{x.line}: {x.what}")
    print(f"{len(files)} QML files: {len(findings)} texts that Qt could read as HTML")
    if findings:
        print()
        print(GUIDANCE)
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
