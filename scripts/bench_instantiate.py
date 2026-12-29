#!/usr/bin/env python3
"""Times Renderer::instantiate by its stages (plan F8 Task 12), of one headless binary or of two against each other.

usage: bench_instantiate.py --b <headless> [--a <headless>] [--scene <name>[=<file>]]... [--backend <name>]...
                            [--runs 3] [--validation] [--max-ratio <r>] [--out <json>]

Each run is a new process that renders one frame and prints
`instantiate_ms=<f> ibl=<f> textures=<f> geometry=<f> pipelines=<f>`. Runs are interleaved: A, B, A, B, ... A binary with
shader packs next to it (<dir>/shaders/*.shaderpack, a copied baseline) uses those. Default: ABeautifulGame, Sponza and
DamagedHelmet on vulkan, d3d11 and d3d12, validation off. Printed and written to <json>: every run, the medians, B / A, and
whether the frames of A and B are equal byte for byte.

A number that is evidence is measured under the bench lock (docs/superpowers/plans/2026-12-24-f08-frame-graph.md).

Exit codes: 0 ok; 1 B / A over --max-ratio, or the images differ; 2 usage error or a run failed; 3 noisy pass (max / min of
the runs of one binary over 1.25): the numbers are printed and are not evidence.
Stdlib only.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "scripts"))
from bench_compare import NOISE_LIMIT, NOISY_MESSAGE, spread  # noqa: E402

EXIT_LIMIT, EXIT_ERROR, EXIT_NOISY = 1, 2, 3
MODELS = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models"
SCENES = {n: MODELS / n / "glTF" / f"{n}.gltf" for n in ("ABeautifulGame", "Sponza", "DamagedHelmet")}
BACKENDS = ("vulkan", "d3d11", "d3d12")
PARTS = ("instantiate", "ibl", "textures", "geometry", "pipelines")
LINE = re.compile(r"^instantiate_ms=(\S+) ibl=(\S+) textures=(\S+) geometry=(\S+) pipelines=(\S+)\s*$", re.M)


class BenchError(Exception):
    pass


def run_once(exe: str, scene: Path, backend: str, validation: bool, png: Path) -> tuple[dict[str, float], str]:
    """(stage times, SHA-256 of the image) of one process."""
    shaders = Path(exe).parent / "shaders"
    cmd = [exe, "--backend", backend, "--scene", str(scene), "--width", "512", "--height", "512", "--bench", "1",
           "--cvar", "r.Bench.WarmupFrames=0", "--asset-dir", str(REPO / "tests" / "assets"),
           *(["--shader-dir", str(shaders)] if any(shaders.glob("*.shaderpack")) else []),
           *([] if validation else ["--no-validation"]), "--out", str(png)]
    p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    m = LINE.search(p.stdout or "")
    if p.returncode != 0 or not m:
        raise BenchError(f"exit {p.returncode}{'' if m else ', no instantiate_ms line'}: {subprocess.list2cmdline(cmd)}\n"
                         f"{(p.stderr or '')[-2000:]}")
    return dict(zip(PARTS, map(float, m.groups()))), hashlib.sha256(png.read_bytes()).hexdigest()


def measure(binaries: dict[str, str], scene: tuple[str, Path], backend: str, runs: int, validation: bool, png: Path) -> dict:
    got: dict[str, list] = {side: [] for side in binaries}
    for _ in range(runs):
        for side, exe in binaries.items():
            got[side].append(run_once(exe, scene[1], backend, validation, png))
    row: dict = {"scene": scene[0], "backend": backend}
    images = set()
    for side, results in got.items():
        images |= {h for _, h in results}
        times = [t["instantiate"] for t, _ in results]
        row[side] = {"runs": times, "spread": spread(times),
                     "median": {p: statistics.median(t[p] for t, _ in results) for p in PARTS}}
    if "a" in row:
        row["ratio"] = row["b"]["median"]["instantiate"] / row["a"]["median"]["instantiate"]
    row["sameImage"] = len(images) == 1
    return row


def show(row: dict) -> None:
    for side in ("a", "b"):
        if side in row:
            r = row[side]
            print(f"{row['scene']} {row['backend']} {side.upper()}: " +
                  " ".join(f"{p}={r['median'][p]:.1f}" for p in PARTS) +
                  f" ms; runs {', '.join(f'{t:.1f}' for t in r['runs'])}; max / min {r['spread']:.3f}")
    if "ratio" in row:
        print(f"{row['scene']} {row['backend']} B / A {row['ratio']:.3f}")
    if not row["sameImage"]:
        print(f"{row['scene']} {row['backend']}: the images differ")
    sys.stdout.flush()


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(allow_abbrev=False, description=__doc__.splitlines()[0])
    ap.add_argument("--a")
    ap.add_argument("--b", required=True)
    ap.add_argument("--scene", action="append", metavar="<name>[=<file>]")
    ap.add_argument("--backend", action="append", choices=BACKENDS)
    ap.add_argument("--runs", type=int, default=3)
    ap.add_argument("--validation", action="store_true")
    ap.add_argument("--max-ratio", type=float)
    ap.add_argument("--out", type=Path)
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return int(e.code or 0)
    try:
        if args.runs < 1:
            raise BenchError("--runs must be at least 1")
        if args.max_ratio is not None and not args.a:
            raise BenchError("--max-ratio needs --a")
        scenes = []
        for spec in args.scene or SCENES:
            name, _, file = spec.partition("=")
            path = Path(file) if file else SCENES.get(name)
            if not path or not path.is_file():
                raise BenchError(f"scene {spec}: no file {path or ''}")
            scenes.append((name, path.resolve()))
        # CreateProcess takes no `/` in a relative path; a bare name stays as it is (searched on PATH).
        binaries = {side: str(Path(exe).resolve()) if Path(exe).name != exe else exe
                    for side, exe in (("a", args.a), ("b", args.b)) if exe}
        rows = []
        with tempfile.TemporaryDirectory(prefix="eng-bench-instantiate-") as tmp:
            for scene in scenes:
                for backend in args.backend or BACKENDS:
                    rows.append(measure(binaries, scene, backend, args.runs, args.validation, Path(tmp) / "frame.png"))
                    show(rows[-1])
        if args.out:
            args.out.parent.mkdir(parents=True, exist_ok=True)
            args.out.write_text(json.dumps({"binaries": binaries, "validation": args.validation, "rows": rows}, indent=1),
                                encoding="utf-8")
    except (BenchError, OSError) as e:
        print(f"bench_instantiate: {e}", file=sys.stderr)
        return EXIT_ERROR
    if any(r[side]["spread"] > NOISE_LIMIT for r in rows for side in binaries):
        print(f"bench_instantiate: {NOISY_MESSAGE}")
        return EXIT_NOISY
    over = args.max_ratio is not None and any(r["ratio"] > args.max_ratio for r in rows)
    if over:
        print(f"bench_instantiate: over the limit of {args.max_ratio}")
    return EXIT_LIMIT if over or not all(r["sameImage"] for r in rows) else 0


if __name__ == "__main__":
    sys.exit(main())
