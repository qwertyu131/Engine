"""Compile the MSL of a shader tree with Apple's compiler, one .metallib per .metal file (plan F13 Task 4b). macOS only.

Usage:
    python3 scripts/build_metallib.py --in <dir with msl> --sdk macosx|iphoneos|iphonesimulator [--std metal3.0]
                                      [--jobs N] [--min-os 13.0|16.0] [--xcrun xcrun]

For every *.metal below --in (scripts/compile_shaders.py --library ... --targets msl) runs
    xcrun -sdk <sdk> metal -std=<std> <flag of the oldest system> -fno-fast-math -c <name>.metal \
        -o <temporary>.air
    xcrun -sdk <sdk> metallib <temporary>.air -o <name>.metallib
-fno-fast-math: Apple's compiler reorders float arithmetic by default, which the other three backends do not; the split-sum
table of the image-based light was up to 3.7 of 255 off with it and 0.65 without (Actions run 52628691378).
The library lies next to its text, where engine/rhi ShaderLibrary and scripts/pack_shaders.py look for it. A second SDK
overwrites the libraries of the first one: use a copy of the tree per SDK. iphoneos and iphonesimulator need the text of
`compile_shaders.py --msl-platform ios`. --min-os: the oldest system, by default the first one with MSL 3.0 (macOS 13.0,
iOS 16.0).

Prints what the compiler says about each file and ends with "<sdk>: PASS <n> FAIL <n>". A failed file has no .metallib
afterwards, not even one of an earlier run.

Exit codes: 0 all compiled, 1 any failure (every failed file is listed), 2 usage error / no .metal files / xcrun not found.
Stdlib only.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import os
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Callable

# SDK -> (compiler option for the oldest system, its default)
SDKS = {"macosx": ("-mmacosx-version-min", "13.0"),
        "iphoneos": ("-mios-version-min", "16.0"),
        "iphonesimulator": ("-mios-simulator-version-min", "16.0")}

Runner = Callable[[list[str]], "tuple[int, str]"]


def run_process(cmd: list[str]) -> tuple[int, str]:
    p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return p.returncode, p.stdout.decode("utf-8", "replace")


def metal_command(xcrun: str, sdk: str, std: str, min_os: str, src: Path, air: Path) -> list[str]:
    return [xcrun, "-sdk", sdk, "metal", f"-std={std}", f"{SDKS[sdk][0]}={min_os}", "-fno-fast-math",
            "-c", str(src), "-o", str(air)]


def metallib_command(xcrun: str, sdk: str, air: Path, lib: Path) -> list[str]:
    return [xcrun, "-sdk", sdk, "metallib", str(air), "-o", str(lib)]


def build(runner: Runner, xcrun: str, sdk: str, std: str, min_os: str, src: Path, air: Path) -> tuple[str, str]:
    """(error text or "", what the tools printed). Raises FileNotFoundError without xcrun."""
    lib = src.with_suffix(".metallib")
    lib.unlink(missing_ok=True)
    printed = []
    for tool, cmd in (("metal", metal_command(xcrun, sdk, std, min_os, src, air)),
                      ("metallib", metallib_command(xcrun, sdk, air, lib))):
        rc, output = runner(cmd)
        printed.append(output.strip())
        if rc != 0:
            lib.unlink(missing_ok=True)
            return f"{tool}, exit {rc}", "\n".join(filter(None, printed))
    return "", "\n".join(filter(None, printed))


def main(argv: list[str] | None = None, runner: Runner = run_process) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--in", dest="inp", type=Path, required=True, help="directory with .metal files, searched recursively")
    ap.add_argument("--sdk", choices=list(SDKS), required=True)
    ap.add_argument("--std", default="metal3.0")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--min-os", help="oldest system (default: macOS 13.0, iOS 16.0)")
    ap.add_argument("--xcrun", default="xcrun")
    try:
        args = ap.parse_args(argv)
        if args.jobs < 1:
            ap.error("--jobs must be at least 1")
    except SystemExit as e:
        return 2 if e.code else 0
    files = sorted(args.inp.rglob("*.metal"))
    if not files:
        print(f"build_metallib: no .metal files in {args.inp}", file=sys.stderr)
        return 2
    min_os = args.min_os or SDKS[args.sdk][1]

    failed = 0
    with tempfile.TemporaryDirectory(prefix="build-metallib-") as tmp:
        def job(numbered: tuple[int, Path]) -> tuple[str, str]:
            i, src = numbered  # file names repeat between the directories of the tree
            return build(runner, args.xcrun, args.sdk, args.std, min_os, src, Path(tmp) / f"{i}.air")

        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            try:
                for src, (error, output) in zip(files, pool.map(job, enumerate(files))):
                    name = src.relative_to(args.inp).as_posix()
                    if error:
                        failed += 1
                        print(f"FAIL {args.sdk} {name} ({error}):\n{output}", file=sys.stderr)
                    elif output:
                        print(f"{args.sdk} {name}:\n{output}")
            except FileNotFoundError:
                pool.shutdown(cancel_futures=True)
                print(f"build_metallib: tool not found: {args.xcrun} (needs macOS with Xcode)", file=sys.stderr)
                return 2
    sys.stderr.flush()  # the result is the last line also when both streams go to one log
    print(f"{args.sdk}: PASS {len(files) - failed} FAIL {failed}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
