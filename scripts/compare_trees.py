"""Compare two directory trees byte for byte (plan F12 Task 3).

Usage:
    python scripts/compare_trees.py <before> <after>

For two outputs of scripts/compile_shaders.py: the shaders of two versions of shaderc, or of two hosts. Prints one line per
file that differs ("different: <path>") or that only one tree has ("missing in <tree>: <path>"), then
    <N> of <M> files equal: <X> different, <Y> missing
M counts every path of either tree. The run records of the scripts (RUN_RECORDS: times and tool paths, at the root of a tree
only) are not compared; the ones that exist are named in a line "not compared: ...".

Exit codes: 0 equal, 1 different or missing files, 2 usage error, unreadable tree, or no files to compare. Stdlib only.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

RUN_RECORDS = {"summary.json", ".stamp"}  # compile_shaders.py, the CMake target `shaders`


def tree_files(root: Path) -> dict[str, Path]:
    if not root.is_dir():
        raise OSError(f"'{root}' is not a directory")
    return {p.relative_to(root).as_posix(): p for p in root.rglob("*") if p.is_file()}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("before", type=Path)
    ap.add_argument("after", type=Path)
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    try:
        before, after = tree_files(args.before), tree_files(args.after)
        skipped = sorted(RUN_RECORDS & (before.keys() | after.keys()))
        names = sorted((before.keys() | after.keys()) - RUN_RECORDS)
        if not names:
            print(f"compare_trees: no files in '{args.before}' and '{args.after}'", file=sys.stderr)
            return 2
        different = missing = 0
        for name in names:
            if name not in before or name not in after:
                missing += 1
                print(f"missing in {args.after if name in before else args.before}: {name}")
            elif before[name].read_bytes() != after[name].read_bytes():
                different += 1
                print(f"different: {name}")
    except OSError as e:
        print(f"compare_trees: {e}", file=sys.stderr)
        return 2
    if skipped:
        print(f"not compared: {', '.join(skipped)}")
    print(f"{len(names) - different - missing} of {len(names)} files equal: {different} different, {missing} missing")
    return 1 if different or missing else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stderr.reconfigure(encoding="utf-8")
    sys.exit(main())
