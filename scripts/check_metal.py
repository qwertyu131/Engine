"""Validate the committed MSL with Apple's Metal compiler (plan F1 Task 5, spec K2). macOS only.

Usage:
    python3 scripts/check_metal.py [--dir tests/shaders/msl] [--sdk macosx --sdk iphoneos]
                                   [--std metal3.0] [--xcrun xcrun] [--out metal-results.json]

For every <dir>/*.metal and every SDK runs
    xcrun -sdk <sdk> metal -std=<std> -c <file> -o <tmp>/<file>.<sdk>.air
prints "PASS <sdk> <file>" / "FAIL <sdk> <file>" (+ the compiler output), and writes --out as
    {"std", "sdks", "passed", "failed", "results": [{"file", "sdk", "status", "output"}]}.
shaderc generates MSL 3.0 for the macOS platform (tools/shaderc/Compiler.cpp); the iphoneos compile of
the same text checks the language subset only, not iOS-specific codegen choices.

    python scripts/check_metal.py --limits <library out> [--limits <library out>...]
On any platform, without Apple's compiler (plan F13 Task 4): the argument indices of every *.metal below <library out>
(scripts/compile_shaders.py --library ... --targets msl) fit the direct binding of the Metal backend. Every summary.json at
or below <library out> names the files; what an earlier build left there does not count. The indices come from "mslIndex" of
the reflection next to the file, the last element of an array counts, and the text must name the same ones.

Exit codes: 0 all passed, 1 any compile failure or an index over a limit, 2 usage error / no .metal files / no summary.json or
reflection / xcrun not found.
Stdlib only.
"""
from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Callable

REPO = Path(__file__).resolve().parents[1]
DEFAULT_DIR = REPO / "tests" / "shaders" / "msl"
DEFAULT_SDKS = ["macosx", "iphoneos"]
# The highest index per argument table of one stage. Metal has 31 buffers: 27..30 stay free for four vertex buffers, which
# the backend numbers from 30 downwards. 31 textures and 16 samplers.
MAX_INDEX = {"buffer": 26, "texture": 30, "sampler": 15}
TABLES = {"cbuffer": "buffer", "storage_ro": "buffer", "storage_rw": "buffer", "texture": "texture", "sampler": "sampler"}
ARGUMENT = re.compile(r"\[\[(buffer|texture|sampler)\((\d+)\)\]\]")

Runner = Callable[[list[str]], "tuple[int, str]"]


def run_process(cmd: list[str]) -> tuple[int, str]:
    p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return p.returncode, p.stdout.decode("utf-8", "replace")


def metal_command(xcrun: str, sdk: str, std: str, src: Path, air: Path) -> list[str]:
    return [xcrun, "-sdk", sdk, "metal", f"-std={std}", "-c", str(src), "-o", str(air)]


def check_limits(libraries: list[Path]) -> int:
    files = []
    for summary in sorted(s for lib in libraries for s in lib.rglob("summary.json")):
        try:
            files += [summary.parent / it["output"] for it in json.loads(summary.read_text(encoding="utf-8"))["items"]
                      if it["target"] == "msl" and it["status"] != "failed"]
        except (OSError, ValueError, KeyError, TypeError) as e:
            print(f"check_metal: {summary}: {e!r}", file=sys.stderr)
            return 2
    files.sort()
    if not files:
        print(f"check_metal: no .metal files in {', '.join(map(str, libraries))}", file=sys.stderr)
        return 2
    highest = {table: (-1, "no shader") for table in MAX_INDEX}
    over = 0
    for f in files:
        name = f"{f.name.removesuffix('.msl.metal')} {f.parent.name}"
        refl = f.with_suffix(".refl.json")
        try:
            in_text = {(table, int(i)) for table, i in ARGUMENT.findall(f.read_text(encoding="utf-8"))}
            resources = json.loads(refl.read_text(encoding="utf-8"))["resources"]
            in_reflection = set()
            for r in sorted(resources, key=lambda r: r["kind"] == "storage_rw"):  # last: the others say what is left
                table, index = TABLES[r["kind"]], r["targetBinding"]["mslIndex"]
                if r["kind"] == "storage_rw" and ("buffer", index) not in in_text - in_reflection:
                    table = "texture"  # RWTexture
                in_reflection.add((table, index))
                last = index + max(r["arraySize"], 1) - 1
                highest[table] = max(highest[table], (last, name), key=lambda v: v[0])
                if last > MAX_INDEX[table]:
                    over += 1
                    print(f"{name}: {table} index {last} > {MAX_INDEX[table]} ({r['name']})", file=sys.stderr)
        except (OSError, ValueError, KeyError, TypeError) as e:
            print(f"check_metal: {refl}: {e!r}", file=sys.stderr)
            return 2
        for args, where in ((in_text - in_reflection, "text"), (in_reflection - in_text, "reflection")):
            for table, index in sorted(args):
                over += 1
                print(f"{name}: {table}({index}) is in the {where} only", file=sys.stderr)
    tables = ", ".join(f"{t} {i} of {MAX_INDEX[t]} ({name})" for t, (i, name) in highest.items())
    print(f"check_metal: limits of {len(files)} files: highest {tables}; {over} over a limit or not recorded")
    return 1 if over else 0


def main(argv: list[str] | None = None, runner: Runner = run_process) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--dir", type=Path, default=DEFAULT_DIR)
    ap.add_argument("--sdk", action="append", help="repeatable (default: macosx and iphoneos)")
    ap.add_argument("--std", default="metal3.0")
    ap.add_argument("--xcrun", default="xcrun")
    ap.add_argument("--out", type=Path, help="results JSON")
    ap.add_argument("--limits", type=Path, action="append", metavar="DIR", help="repeatable: check the indices only")
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    if args.limits:
        return check_limits(args.limits)
    sdks = args.sdk or DEFAULT_SDKS
    files = sorted(args.dir.glob("*.metal")) if args.dir.is_dir() else []
    if not files:
        print(f"check_metal: no .metal files in {args.dir}", file=sys.stderr)
        return 2

    results = []
    with tempfile.TemporaryDirectory(prefix="check-metal-") as tmp:
        for sdk in sdks:
            for src in files:
                air = Path(tmp) / f"{src.name}.{sdk}.air"
                try:
                    rc, output = runner(metal_command(args.xcrun, sdk, args.std, src, air))
                except FileNotFoundError:
                    print(f"check_metal: tool not found: {args.xcrun} (needs Xcode command line tools on macOS)",
                          file=sys.stderr)
                    return 2
                status = "passed" if rc == 0 else "failed"
                results.append({"file": src.name, "sdk": sdk, "status": status, "output": output.strip()})
                if rc == 0:
                    print(f"PASS {sdk} {src.name}")
                else:
                    print(f"FAIL {sdk} {src.name} (exit {rc}):\n{output.strip()}", file=sys.stderr)

    passed = sum(1 for r in results if r["status"] == "passed")
    failed = len(results) - passed
    if args.out:
        args.out.write_text(json.dumps({"std": args.std, "sdks": sdks, "passed": passed, "failed": failed,
                                        "results": results}, indent=2) + "\n", encoding="utf-8")
    print(f"check_metal: {passed} passed, {failed} failed ({len(files)} files x {len(sdks)} SDKs, -std={args.std})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
