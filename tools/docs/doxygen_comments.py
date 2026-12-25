#!/usr/bin/env python3
"""Doxygen input filter: read a header and write it with its comments as documentation comments.

The headers explain themselves in ordinary `//` comments, which doxygen ignores. Rather than change
about 21,000 lines, and ask every later one to follow, the filter turns them into what doxygen
reads:

    // Text above a declaration.         ->  /// Text above a declaration.
    int bitrate = 192;  // kbit/s        ->  int bitrate = 192;  ///< kbit/s

A comment that a blank line follows describes no declaration. The first one of a file becomes the
description of the file, and any other stays as it is. Nothing adds or removes a line,
so doxygen's line numbers are the header's own.
"""

from __future__ import annotations

import re
import sys

# A line that is only a comment, and one that ends a declaration, a parameter or an enumerator
# before its comment. The code part is matched with its strings, so that "http://" is not taken
# for a comment. A quote after a digit separates digits, and only another one starts a character: if
# both could match, a line such as 0'0'0'0 would take exponential time.
FULL_LINE = re.compile(r"^(\s*)//(?![/!])(.*)$")
TRAILING = re.compile(
    r"^(\s*(?:\"(?:\\.|[^\"\\])*\"|(?<!\d)'(?:\\.|[^'\\])'|[^\"'/]|/(?!/)|(?<=\d)')*?)(\s*)//(?![/!])(.*)$"
)
ENDS_DECLARATION = re.compile(r"(?:[;,]|^\s*\w+(?:\s*=\s*[\w:'+\-<>() ]+)?)$")
# What doxygen would read as a command, an entity or an HTML tag.
SPECIAL = re.compile(r"[\\@<&#]")
RULE = re.compile(r"^\s*[-=*/]{3,}\s*$")
# "--- metadata ---------": a heading inside a class, which would otherwise start the text of
# the next member.
HEADING = re.compile(r"^\s*[-=]{2,}\s.*[-=]{2,}\s*$")


def texts_of(comments: list[str]) -> list[str]:
    """The lines of one comment with doxygen's own syntax escaped, and without rules and headings.

    Code between backticks is taken literally, so an escape would show there. It can go on to the
    next line. A backtick without a partner is escaped with the rest.
    """
    text = "\n".join(
        "" if RULE.match(comment) or HEADING.match(comment) else comment for comment in comments
    )
    parts = text.split("`")
    unpaired = parts.pop() if len(parts) % 2 == 0 else None
    parts[::2] = [SPECIAL.sub(r"\\\g<0>", part) for part in parts[::2]]
    text = "`".join(parts)
    if unpaired is not None:
        text += r"\`" + SPECIAL.sub(r"\\\g<0>", unpaired)
    return text.split("\n")


def convert(source: str) -> str:
    lines = source.split("\n")
    out = list(lines)
    seen_file_comment = False
    trailing_column = -1  # where the last trailing comment began, for its continuation lines
    index = 0
    while index < len(lines):
        full = FULL_LINE.match(lines[index])
        if full and len(full.group(1)) == trailing_column:
            out[index] = f"{full.group(1)}///<{texts_of([full.group(2)])[0]}"
            index += 1
            continue
        trailing_column = -1
        if full:
            end = index
            while end < len(lines) and FULL_LINE.match(lines[end]):
                end += 1
            describes_next = end < len(lines) and lines[end].strip() not in ("", "}", "};")
            describes_next = describes_next and not lines[end].lstrip().startswith(
                ("#", "namespace")
            )
            is_file_comment = (
                not seen_file_comment
                and not full.group(1)
                and end < len(lines)
                and not lines[end].strip()
            )
            if describes_next or is_file_comment:
                matches = [match for line in lines[index:end] if (match := FULL_LINE.match(line))]
                texts = texts_of([match.group(2) for match in matches])
                for offset, (match, text) in enumerate(zip(matches, texts, strict=True)):
                    out[index + offset] = f"{match.group(1)}///{text}"
                if is_file_comment:
                    out[end] = (
                        r"/// \file"  # in the blank line, because it takes the rest of its line
                    )
                    seen_file_comment = True
            index = end
            continue
        trailing = TRAILING.match(lines[index])
        if trailing and not lines[index].lstrip().startswith("#"):
            code = trailing.group(1).rstrip()
            if code and ENDS_DECLARATION.search(code):
                before = trailing.group(1) + trailing.group(2)
                out[index] = f"{before}///<{texts_of([trailing.group(3)])[0]}"
                trailing_column = len(before)
        index += 1
    return "\n".join(out)


def main() -> int:
    with open(sys.argv[1], encoding="utf-8") as file:
        sys.stdout.reconfigure(encoding="utf-8")  # type: ignore[union-attr]
        sys.stdout.write(convert(file.read()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
