#!/usr/bin/env python3
"""Extract release notes for one version from a Keep a Changelog file.

Looks for a ``## [<version>]`` section (optionally dated, e.g.
``## [1.2.0] - 2026-01-01``) and writes its body -- up to the next
``## [`` heading -- to the output file. If the version section is
missing, falls back to ``## [Unreleased]`` with a warning, so the
first release works before the changelog is rearranged for the cut.
Exits non-zero when neither section exists or is empty.
"""

import argparse
import re
import sys
from pathlib import Path

HEADING_RE = re.compile(r"^##\s+\[([^\]]+)\]")


def extract_sections(lines):
    sections = {}
    current = None
    buffer = []

    def flush():
        if current is not None:
            sections[current] = buffer

    for line in lines:
        match = HEADING_RE.match(line)
        if match:
            flush()
            current = match.group(1).strip().lstrip("vV").lower()
            buffer = []
        elif current is not None:
            buffer.append(line)
    flush()
    return sections


def section_text(lines):
    return "\n".join(lines).strip()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True,
                        help="Release version, with or without a leading 'v'")
    parser.add_argument("--changelog", default="CHANGELOG.md")
    parser.add_argument("--output", required=True)
    args = parser.parse_args(argv)

    version = args.version.strip().lstrip("vV")
    lines = Path(args.changelog).read_text(encoding="utf-8").splitlines()
    sections = extract_sections(lines)

    notes = section_text(sections.get(version.lower(), []))
    if not notes:
        notes = section_text(sections.get("unreleased", []))
        if notes:
            print(f"warning: no CHANGELOG section for version {version}; "
                  "falling back to [Unreleased]", file=sys.stderr)
    if not notes:
        print(f"error: no non-empty CHANGELOG section for version "
              f"{version} (and no usable [Unreleased] section) in "
              f"{args.changelog}", file=sys.stderr)
        return 1

    Path(args.output).write_text(notes + "\n", encoding="utf-8")
    print(f"wrote release notes for {version} to {args.output} "
          f"({len(notes)} chars)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
