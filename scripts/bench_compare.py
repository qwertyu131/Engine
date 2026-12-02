"""K-E bench protocol (plan F5 Task 1, f04 carry-over): interleaved medians of two headless binaries.

Usage:
    python scripts/bench_compare.py --a <headless A> --b <headless B> --scenes scripts/bench_scenes.json
                                    [--runs 5] [--frames 300] [--size 2560x1440] [--out <dir>]

For run index i = 1..runs, every (scene, backend) of the scenes file is rendered by A, then by B, in the file's fixed
order (A, B, A, B, ...), each `headless --backend <b> --scene <scene> <args> --width W --height H --bench <frames>
--asset-dir <repo>/tests/assets --out <out>/last.png`. Validation stays on (as every gate run; a binary that exits
non-zero is exit 2). Per (scene, backend, binary) the median of the runs' frame_ms_avg is taken; the delta is
(median B - median A) / median A in %.

Writes <out>/bench.json and <out>/bench.md (default out: build/bench_compare).

Exit codes:
    0  every delta <= +10 %
    1  a regression: some delta > +10 % (K-E: gate FAIL); listed as "regression > 10 %: <scene>.<backend>"
    2  usage / IO error, or a headless run failed
    3  noisy pass: some (scene, backend, binary) has max / min of its runs > 1.25. Message
       "noisy pass: rerun the whole pass on an idle machine". There is deliberately no option to rerun a subset:
       a noisy pass is rerun whole (f04 carry-over), never one pair.
Scenes file: {"scenes": [{"name", "scene" (builtin:* or repo-relative path), "args": [...], "backends": [...]}]}.
Stdlib only.
"""
from __future__ import annotations

import argparse
import json
import re
import statistics
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
EXIT_REGRESSION, EXIT_ERROR, EXIT_NOISY = 1, 2, 3
NOISE_LIMIT = 1.25
REGRESSION_PCT = 10.0
FRAME_MS = re.compile(r"frame_ms_avg=([0-9.eE+-]+)")
NOISY_MESSAGE = "noisy pass: rerun the whole pass on an idle machine"


class BenchError(Exception):
    pass


def resolve(scene: str) -> Path:
    p = Path(scene)
    return p if p.is_absolute() else REPO / p


def load_scenes(path: Path) -> list[dict]:
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise BenchError(f"cannot read scenes file '{path}': {e}") from e
    scenes = data.get("scenes") if isinstance(data, dict) else None
    if not isinstance(scenes, list) or not scenes:
        raise BenchError(f"'{path}': expected {{\"scenes\": [...]}} with at least one scene")
    seen = set()
    for s in scenes:
        if not isinstance(s, dict) or not isinstance(s.get("name"), str) or not isinstance(s.get("scene"), str):
            raise BenchError(f"'{path}': every scene needs a string 'name' and 'scene'")
        if s["name"] in seen:
            raise BenchError(f"'{path}': duplicate scene '{s['name']}'")
        seen.add(s["name"])
        s.setdefault("args", [])
        if not isinstance(s["args"], list) or not all(isinstance(a, str) for a in s["args"]):
            raise BenchError(f"scene '{s['name']}': 'args' must be a list of strings")
        b = s.get("backends")
        if not isinstance(b, list) or not b or not all(x in ("vulkan", "d3d11") for x in b):
            raise BenchError(f"scene '{s['name']}': 'backends' must be a non-empty list of vulkan / d3d11")
    return scenes


def headless_command(exe: str, scene: dict, backend: str, frames: int, size: tuple[int, int], out_png: Path) -> list[str]:
    s = scene["scene"]
    scene_arg = s if s.startswith("builtin:") else str(resolve(s))
    return [str(exe), "--backend", backend, "--scene", scene_arg, *scene["args"], "--width", str(size[0]),
            "--height", str(size[1]), "--bench", str(frames), "--asset-dir", str(REPO / "tests" / "assets"),
            "--out", str(out_png)]


def run_once(cmd: list[str]) -> float:
    p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if p.returncode != 0:
        raise BenchError(f"exit {p.returncode}: {subprocess.list2cmdline(cmd)}\n{(p.stderr or '')[-2000:]}")
    m = FRAME_MS.search(p.stdout or "")
    if not m:
        raise BenchError(f"no frame_ms_avg in the output of {subprocess.list2cmdline(cmd)}")
    return float(m.group(1))


def parse_size(text: str) -> tuple[int, int]:
    m = re.fullmatch(r"(\d+)x(\d+)", text)
    if not m or int(m.group(1)) < 1 or int(m.group(2)) < 1:
        raise BenchError(f"--size expects WxH (got '{text}')")
    return int(m.group(1)), int(m.group(2))


def bench(a: str, b: str, scenes: list[dict], runs: int, frames: int, size: tuple[int, int], out: Path) -> dict:
    keys = [(s, be) for s in scenes for be in s["backends"]]
    times: dict[str, dict[str, list[float]]] = {f"{s['name']}.{be}": {"a": [], "b": []} for s, be in keys}
    png = out / "last.png"
    for i in range(runs):
        for s, be in keys:  # fixed interleaved order: A, B per (scene, backend)
            for label, exe in (("a", a), ("b", b)):
                ms = run_once(headless_command(exe, s, be, frames, size, png))
                times[f"{s['name']}.{be}"][label].append(ms)
                print(f"run {i + 1}/{runs} {s['name']} {be} {label.upper()}: frame_ms_avg {ms:.3f}", flush=True)
    results, noisy = {}, []
    for (s, be) in keys:
        k = f"{s['name']}.{be}"
        ta, tb = times[k]["a"], times[k]["b"]
        ma, mb = statistics.median(ta), statistics.median(tb)
        results[k] = {"scene": s["name"], "backend": be, "a_runs": ta, "b_runs": tb, "a_median": ma, "b_median": mb,
                      "delta_pct": (mb - ma) / ma * 100.0 if ma > 0 else float("inf")}
        for label, t in (("A", ta), ("B", tb)):
            if min(t) <= 0 or max(t) / min(t) > NOISE_LIMIT:
                noisy.append(f"{k} {label} (max / min {max(t) / min(t) if min(t) > 0 else float('inf'):.3f})")
    return {"a": a, "b": b, "runs": runs, "frames": frames, "size": f"{size[0]}x{size[1]}", "results": results,
            "noisy": bool(noisy), "noisyPairs": noisy}


def write_reports(res: dict, out: Path) -> None:
    (out / "bench.json").write_text(json.dumps(res, indent=1) + "\n", encoding="utf-8")
    lines = [f"# bench_compare: {res['runs']} x {res['frames']} frames at {res['size']}", "",
             f"A: `{res['a']}`", f"B: `{res['b']}`", "",
             "| scene | backend | A median ms | B median ms | delta |", "|---|---|---|---|---|"]
    for r in res["results"].values():
        lines.append(f"| {r['scene']} | {r['backend']} | {r['a_median']:.3f} | {r['b_median']:.3f} | "
                     f"{r['delta_pct']:+.1f} % |")
    if res["noisy"]:
        lines += ["", f"**{NOISY_MESSAGE}**: " + ", ".join(res["noisyPairs"])]
    (out / "bench.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--a", required=True, help="baseline headless binary (previous phase's gate)")
    ap.add_argument("--b", required=True, help="headless binary under test")
    ap.add_argument("--scenes", required=True, help="scenes file, e.g. scripts/bench_scenes.json")
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--frames", type=int, default=300)
    ap.add_argument("--size", default="2560x1440")
    ap.add_argument("--out", default=str(REPO / "build" / "bench_compare"))
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return EXIT_ERROR if e.code else 0
    try:
        if args.runs < 1 or args.frames < 1:
            raise BenchError("--runs and --frames must be >= 1")
        size = parse_size(args.size)
        scenes = load_scenes(Path(args.scenes))
        out = Path(args.out)
        out.mkdir(parents=True, exist_ok=True)
        res = bench(args.a, args.b, scenes, args.runs, args.frames, size, out)
        write_reports(res, out)
    except BenchError as e:
        print(f"bench_compare: {e}", file=sys.stderr)
        return EXIT_ERROR
    except OSError as e:
        print(f"bench_compare: IO error: {e}", file=sys.stderr)
        return EXIT_ERROR
    for r in res["results"].values():
        print(f"{r['scene']} {r['backend']}: A median {r['a_median']:.3f} ms, B {r['b_median']:.3f} ms "
              f"({r['delta_pct']:+.1f} %)")
    if res["noisy"]:
        print(f"bench_compare: {NOISY_MESSAGE}: " + ", ".join(res["noisyPairs"]), file=sys.stderr)
        return EXIT_NOISY
    regressions = [k for k, r in res["results"].items() if r["delta_pct"] > REGRESSION_PCT]
    if regressions:
        print(f"bench_compare: regression > 10 %: {', '.join(regressions)}", file=sys.stderr)
        return EXIT_REGRESSION
    print(f"bench_compare: every delta <= +10 %; reports {Path(args.out) / 'bench.md'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
