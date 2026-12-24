#!/usr/bin/env python3
"""Build the API reference of the installed libraries with doxygen.

    python3 tools/docs/build_api_reference.py --version 0.12.0-beta.1 --out site/api

The headers are those of every library in tools/checks/projects.json that is not internal, so a new
library is in the reference as soon as it has its entry there. Doxygen's warnings are counted and do
not fail the build: most say that a comment names a function doxygen cannot find.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = ROOT / "tools/docs"


def public_include_directories(root: Path) -> list[str]:
    projects = json.loads((root / "tools/checks/projects.json").read_text(encoding="utf-8"))[
        "projects"
    ]
    return [
        f"{project['path']}/include"
        for project in projects.values()
        if project["kind"] == "library" and not project.get("internal")
    ]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build the API reference with doxygen.")
    parser.add_argument("--version", default="development", help="the version the pages show")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument(
        "--source",
        type=Path,
        default=ROOT,
        help="the checkout to read the headers from, such as that of an older release",
    )
    options = parser.parse_args(argv)

    options.out.mkdir(parents=True, exist_ok=True)
    includes = " ".join(public_include_directories(options.source))
    reader = f'\\"{sys.executable}\\" \\"{HERE / "doxygen_comments.py"}\\"'
    configuration = (HERE / "Doxyfile").read_text(encoding="utf-8") + "\n".join(
        [
            "",
            f'PROJECT_NUMBER = "{options.version}"',
            f"INPUT = {HERE / 'api_main_page.md'} {includes}",
            f"USE_MDFILE_AS_MAINPAGE = {HERE / 'api_main_page.md'}",
            # So that a page says #include <iclforge/ac3/encoder/encoder.hpp>, as a caller does.
            f"STRIP_FROM_PATH = {includes}",
            f"STRIP_FROM_INC_PATH = {includes}",
            f'OUTPUT_DIRECTORY = "{options.out.resolve()}"',
            f'FILTER_PATTERNS = "*.hpp={reader}" "*.h={reader}"',
            "",
        ]
    )
    result = subprocess.run(
        ["doxygen", "-"],
        cwd=options.source,
        input=configuration,
        text=True,
        stderr=subprocess.PIPE,
        check=False,
    )
    warnings = [
        line for line in result.stderr.splitlines() if "warning:" in line or "error:" in line
    ]
    sys.stderr.write(result.stderr)
    print(f"API reference: {len(warnings)} warning(s), in {options.out}")
    if not (options.out / "index.html").is_file():
        print("::error::doxygen wrote no index.html")
        return 1
    return result.returncode


if __name__ == "__main__":
    sys.exit(main())
