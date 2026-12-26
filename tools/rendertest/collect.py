#!/usr/bin/env python3
"""Prepares a GitHub release with the results of a run of the render tests.

Each run is a release of this repository tagged rendertest-<month>-b<Vita3K build>. Its assets are the
captures the backends made, <backend>.<test>.<capture>.png, and the images of the pixels that differ
from the Vita's, <backend>.<test>.<capture>.diff.png. Its body says which Vita3K build and VitaAutotests
commit it ran, and holds a JSON comment with the captures of each test and how each test ended, which
the render tests page of vita3k.org reads. Everything is read from the browser with the release API
and the assets' own links, so nothing needs CORS.

Usage: collect.py --out <folder> --autotests <checkout> --date <date> --build <Vita3K build number>
                  --commit <Vita3K commit> --autotests-ref <commit> <backend>=<folder run.sh wrote> ...
Writes the assets and notes.md to the output folder.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import shutil

# A line of run_tests.py: PASS tests/render/render_blend, or FAIL ... (why)
RESULT_LINE = re.compile(r"^(PASS|FAIL|SKIP|KNOWN|FIXED)\s+(\S+?)(?: \((.*)\))?$")
# <test>.<capture>.png, or <test>.<capture>.diff.png for the pixels that differ
CAPTURE_FILE = re.compile(r"^([^.]+)\.(.+?)(\.diff)?\.png$")


def read_results(path: Path) -> dict[str, dict[str, str]]:
    """Returns the status of every test run_tests.py reported, with why it differs."""
    results = {}
    for line in path.read_text(errors="replace").splitlines():
        match = RESULT_LINE.match(line)
        if match:
            status, relative, reason = match.groups()
            results[relative.rsplit("/", 1)[-1]] = {"status": status, "reason": reason or ""}
    return results


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--autotests", type=Path, required=True)
    parser.add_argument("--date", required=True)
    parser.add_argument("--build", required=True)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--autotests-ref", required=True)
    parser.add_argument("backends", nargs="+", metavar="backend=folder")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)

    # The captures of every test, which the images a Vita gives name
    captures: dict[str, list[str]] = {}
    for reference in sorted((args.autotests / "tests" / "render").glob("*.png")):
        match = CAPTURE_FILE.match(reference.name)
        if match and not match.group(3):
            captures.setdefault(match.group(1), []).append(match.group(2))

    status: dict[str, dict] = {}
    for spec in args.backends:
        backend, _, folder_name = spec.partition("=")
        folder = Path(folder_name)
        status[backend] = read_results(folder / "results.txt")
        for path in sorted(folder.glob("*.png")):
            if CAPTURE_FILE.match(path.name):
                shutil.copyfile(path, args.out / f"{backend}.{path.name}")

    meta = {
        "build": args.build,
        "commit": args.commit,
        "autotests": args.autotests_ref,
        "date": args.date,
        "captures": captures,
        "status": status,
    }
    notes = (
        f"The render tests on Vita3K build {args.build} ({args.date}).\n\n"
        f"- Vita3K: https://github.com/Vita3K/Vita3K/commit/{args.commit}\n"
        f"- VitaAutotests: {args.autotests_ref}\n\n"
        "Read by the render tests page https://vita3k.org/rendertest.\n\n"
        f"<!-- rendertest {json.dumps(meta, separators=(',', ':')).replace('>', '\\u003e')} -->\n"
    )
    (args.out / "notes.md").write_text(notes)


if __name__ == "__main__":
    main()
