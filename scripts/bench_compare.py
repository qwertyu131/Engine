"""K-E bench protocol (plan F5 Task 1, f04 carry-over): interleaved medians of two headless binaries.

Usage:
    python scripts/bench_compare.py --a <headless A> --b <headless B> --scenes scripts/bench_scenes.json
                                    [--runs 5] [--frames 300] [--size 2560x1440] [--out <dir>]
    python scripts/bench_compare.py --cross --b <headless> --scenes scripts/bench_scenes.json [--ref vulkan,d3d11]
                                    [--backend d3d12] [--runs 5] [--frames 300] [--size 2560x1440] [--out <dir>]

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
    4  timer floor (F5 Task 6 review): for some (backend, binary), at least 2 scenes and at least half of its scenes sit
       on 15.6 ms steps (timer_floor_suspects). Message "timer floor: <backend> <A|B>: <n> of <m> configs on 15.6 ms
       steps (...)". The numbers then measure the 15.625 ms system timer tick, not the frame: a binary whose D3D11
       GPU wait polls GetData(EVENT) (before the F5 ID3D11Fence wait) blocks on the tick. Checked before the noise and
       regression rules; a floored pass is not compared.

--cross (plan F7 Task 4) compares the backends of ONE binary: for every run and scene the --ref backends, then
--backend, each with --no-validation (the cost of the backends, not of their debug layers) and CROSS_WARMUP untimed
frames (the driver compiles the D3D12 pipelines at the first submission and the upload memory is released one frame later:
one-time work of about 70 ms, more than on the other backends, which is not frame time). It reports per scene the
median frame_ms_avg of each backend, the ratio --backend / reference and, when the binary prints gpu_frame_ms, the median
GPU frame time; <out>/bench_cross.json and bench_cross.md. A ratio is information: the exit code is 0, 2, 3 or 4, never 1.

Scenes file: {"scenes": [{"name", "scene" (builtin:* or repo-relative path), "args": [...], "backends": [...],
"baseline" (optional, plan F6 Task 7: the phase that added the scene, e.g. "F6"), "crossBackends" (optional, plan F7
Task 4: the backends --cross may run the scene on, default all; "backends" stays vulkan / d3d11 as long as the previous
phase's binary has no d3d12)}]}. A scene with "baseline" is measured
and reported like the others (noise and timer-floor rules included), but its delta is not a regression: binary A (the
previous phase's gate) cannot render what the scene measures (DragonAttenuation's transmission pass), so its numbers
are the new phase's baseline, gated from the next phase on (drop the key then).
A scene may have "generated" (plan F6b Task 5): the command that writes its file, for files too large to commit. While
the file is missing the scene is skipped by name with that command ("skipped" in bench.json, "not measured" in bench.md);
a missing file without the key is a failed run (exit 2), and so is a file with no scene left to measure.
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
GPU_MS = re.compile(r"\bgpu_frame_ms=([0-9.eE+-]+)")
FRAME_P95 = re.compile(r"frame_ms_p95=([0-9.eE+-]+)")
EXIT_TIMER_FLOOR = 4
TICK_MS = 15.625  # the default Windows system timer period (64 Hz)
NOISY_MESSAGE = "noisy pass: rerun the whole pass on an idle machine"


CROSS_WARMUP = 30  # untimed frames of every --cross run
CROSS_BACKENDS = ("vulkan", "d3d11", "d3d12")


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
        cb = s.get("crossBackends", list(CROSS_BACKENDS))
        if not isinstance(cb, list) or not cb or not all(x in CROSS_BACKENDS for x in cb):
            raise BenchError(f"scene '{s['name']}': 'crossBackends' must be a non-empty list of "
                             f"{' / '.join(CROSS_BACKENDS)}")
        if "baseline" in s and (not isinstance(s["baseline"], str) or not s["baseline"]):
            raise BenchError(f"scene '{s['name']}': 'baseline' must be a non-empty string (the phase that added it)")
        if "generated" in s and (not isinstance(s["generated"], str) or not s["generated"]):
            raise BenchError(f"scene '{s['name']}': 'generated' must be a non-empty string (the command that writes it)")
    return scenes


def skip_missing(scenes: list[dict]) -> tuple[list[dict], list[str]]:
    """(the scenes to measure, the names of the "generated" scenes whose file is missing); prints each skipped one."""
    missing = [s for s in scenes if "generated" in s and not resolve(s["scene"]).is_file()]
    for s in missing:
        print(f"bench_compare: {s['name']}: skipped, {s['scene']} is missing; create it with: {s['generated']}")
    left = [s for s in scenes if s not in missing]
    if not left:
        raise BenchError("no scene to measure")
    return left, [s["name"] for s in missing]


def headless_command(exe: str, scene: dict, backend: str, frames: int, size: tuple[int, int], out_png: Path) -> list[str]:
    s = scene["scene"]
    scene_arg = s if s.startswith("builtin:") else str(resolve(s))
    return [str(exe), "--backend", backend, "--scene", scene_arg, *scene["args"], "--width", str(size[0]),
            "--height", str(size[1]), "--bench", str(frames), "--asset-dir", str(REPO / "tests" / "assets"),
            "--out", str(out_png)]


def run_headless(cmd: list[str]) -> tuple[float, float | None, float | None]:
    """(frame_ms_avg, frame_ms_p95, gpu_frame_ms); None for a value the binary does not print."""
    p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if p.returncode != 0:
        raise BenchError(f"exit {p.returncode}: {subprocess.list2cmdline(cmd)}\n{(p.stderr or '')[-2000:]}")
    m = FRAME_MS.search(p.stdout or "")
    if not m:
        raise BenchError(f"no frame_ms_avg in the output of {subprocess.list2cmdline(cmd)}")
    q, g = FRAME_P95.search(p.stdout or ""), GPU_MS.search(p.stdout or "")
    return float(m.group(1)), (float(q.group(1)) if q else None), (float(g.group(1)) if g else None)


def _on_tick_step(avg_median: float) -> bool:
    """A median frame time 0.1 ms below to 0.8 ms above a whole multiple of the 15.625 ms tick."""
    k = round(avg_median / TICK_MS)
    return k >= 1 and k * TICK_MS - 0.1 <= avg_median <= k * TICK_MS + 0.8


def _light_scene_on_tick(avg: float, p95: float | None) -> bool:
    """A light scene with its slow frames on the tick: p95 15.9 .. 16.2 ms while the average is under half of it."""
    return p95 is not None and 15.9 <= p95 <= 16.2 and avg < 0.5 * p95


def timer_floor_suspects(groups: dict[str, dict[str, list[tuple[float, float | None]]]]) -> list[str]:
    """F5 Task 6 review: find (backend, binary) groups whose frame times sit on 15.6 ms steps at any load.

    groups: {"<backend> <binary>": {config name: [(frame_ms_avg, frame_ms_p95 or None) per run]}}. A config is on a
    step when the median of its averages is within -0.1 .. +0.8 ms of k x 15.625 ms (k >= 1), or when at least half of
    its runs have the light-scene shape (p95 15.9 .. 16.2 ms, average under half of p95). A group is a suspect when at
    least 2 of its configs and at least half of them are on a step: the reviewer's "at any load" signature. Derived
    from build/f5_t6/bench_levels_pass1_d3d11capped.json (13 of 14 D3D11 configs on a step) and the clean
    build/f5_t6/bench_levels.json (1 of 10 per backend: Vulkan level 4 at 15.70 ms and D3D11 level 3 at 31.18 ms are
    genuine times near a step, which is why one config is never enough). A group of 1 config cannot be judged.
    Returns one line per suspect group."""
    out = []
    for group, configs in groups.items():
        hits = []
        for name, runs in configs.items():
            med = statistics.median(a for a, _ in runs)
            light = sum(1 for a, p in runs if _light_scene_on_tick(a, p))
            if _on_tick_step(med) or 2 * light >= len(runs):
                hits.append(f"{name} {med:.2f} ms")
        if len(hits) >= 2 and 2 * len(hits) >= len(configs):
            out.append(f"{group}: {len(hits)} of {len(configs)} configs on 15.6 ms steps ({', '.join(hits)})")
    return out


def parse_size(text: str) -> tuple[int, int]:
    m = re.fullmatch(r"(\d+)x(\d+)", text)
    if not m or int(m.group(1)) < 1 or int(m.group(2)) < 1:
        raise BenchError(f"--size expects WxH (got '{text}')")
    return int(m.group(1)), int(m.group(2))


def spread(times: list[float]) -> float:
    return max(times) / min(times) if min(times) > 0 else float("inf")


def bench(a: str, b: str, scenes: list[dict], runs: int, frames: int, size: tuple[int, int], out: Path) -> dict:
    keys = [(s, be) for s in scenes for be in s["backends"]]
    times: dict[str, dict[str, list[float]]] = {f"{s['name']}.{be}": {"a": [], "b": []} for s, be in keys}
    p95s: dict[str, dict[str, list[float | None]]] = {f"{s['name']}.{be}": {"a": [], "b": []} for s, be in keys}
    png = out / "last.png"
    for i in range(runs):
        for s, be in keys:  # fixed interleaved order: A, B per (scene, backend)
            for label, exe in (("a", a), ("b", b)):
                ms, p95, _ = run_headless(headless_command(exe, s, be, frames, size, png))
                times[f"{s['name']}.{be}"][label].append(ms)
                p95s[f"{s['name']}.{be}"][label].append(p95)
                print(f"run {i + 1}/{runs} {s['name']} {be} {label.upper()}: frame_ms_avg {ms:.3f}", flush=True)
    results, noisy = {}, []
    for (s, be) in keys:
        k = f"{s['name']}.{be}"
        ta, tb = times[k]["a"], times[k]["b"]
        ma, mb = statistics.median(ta), statistics.median(tb)
        results[k] = {"scene": s["name"], "backend": be, "a_runs": ta, "b_runs": tb, "a_median": ma, "b_median": mb,
                      "a_p95": p95s[k]["a"], "b_p95": p95s[k]["b"],
                      "delta_pct": (mb - ma) / ma * 100.0 if ma > 0 else float("inf")}
        if s.get("baseline"):
            results[k]["baseline"] = s["baseline"]  # plan F6 Task 7: reported, not gated
        for label, t in (("A", ta), ("B", tb)):
            if spread(t) > NOISE_LIMIT:
                noisy.append(f"{k} {label} (max / min {spread(t):.3f})")
    groups: dict[str, dict[str, list[tuple[float, float | None]]]] = {}
    for (s, be) in keys:
        k = f"{s['name']}.{be}"
        for label in ("a", "b"):
            groups.setdefault(f"{be} {label.upper()}", {})[s["name"]] = list(zip(times[k][label], p95s[k][label]))
    return {"a": a, "b": b, "runs": runs, "frames": frames, "size": f"{size[0]}x{size[1]}", "results": results,
            "noisy": bool(noisy), "noisyPairs": noisy, "timerFloor": timer_floor_suspects(groups)}


def write_reports(res: dict, out: Path) -> None:
    (out / "bench.json").write_text(json.dumps(res, indent=1) + "\n", encoding="utf-8")
    lines = [f"# bench_compare: {res['runs']} x {res['frames']} frames at {res['size']}", "",
             f"A: `{res['a']}`", f"B: `{res['b']}`", "",
             "| scene | backend | A median ms | B median ms | delta |", "|---|---|---|---|---|"]
    for r in res["results"].values():
        note = f" (new {r['baseline']} baseline, not gated)" if r.get("baseline") else ""
        lines.append(f"| {r['scene']} | {r['backend']} | {r['a_median']:.3f} | {r['b_median']:.3f} | "
                     f"{r['delta_pct']:+.1f} %{note} |")
    if res["noisy"]:
        lines += ["", f"**{NOISY_MESSAGE}**: " + ", ".join(res["noisyPairs"])]
    for t in res["timerFloor"]:
        lines += ["", f"**timer floor**: {t}"]
    if res.get("skipped"):
        lines += ["", "**not measured**: " + ", ".join(res["skipped"]) + " (generated file missing)"]
    (out / "bench.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


def bench_cross(exe: str, scenes: list[dict], refs: list[str], backend: str, runs: int, frames: int,
                size: tuple[int, int], out: Path) -> dict:
    plan = []  # (scene, its backends in run order)
    for s in scenes:
        allowed = s.get("crossBackends", CROSS_BACKENDS)
        used = [r for r in refs if r in allowed]
        if backend in allowed and used:
            plan.append((s, used + [backend]))
        else:
            print(f"bench_compare: {s['name']}: skipped (crossBackends {', '.join(allowed)})")
    if not plan:
        raise BenchError(f"--cross: no scene runs on {backend} and one of {', '.join(refs)}")
    samples = {(s["name"], be): [] for s, bes in plan for be in bes}
    for i in range(runs):
        for s, bes in plan:
            for be in bes:
                cmd = headless_command(exe, s, be, frames, size, out / "last.png") + [
                    "--no-validation", "--cvar", f"r.Bench.WarmupFrames={CROSS_WARMUP}"]
                samples[s["name"], be].append(run_headless(cmd))
                print(f"run {i + 1}/{runs} {s['name']} {be}: frame_ms_avg {samples[s['name'], be][-1][0]:.3f}", flush=True)
    results, noisy, groups = {}, [], {}
    for s, bes in plan:
        n = s["name"]
        times = {be: [t for t, _, _ in samples[n, be]] for be in bes}
        medians = {be: statistics.median(t) for be, t in times.items()}
        gpu = {be: [g for _, _, g in samples[n, be] if g is not None] for be in bes}
        results[n] = {"runs": times, "p95": {be: [p for _, p, _ in samples[n, be]] for be in bes}, "medians": medians,
                      "gpu_medians": {be: statistics.median(g) for be, g in gpu.items() if g},
                      "ratios": {be: medians[backend] / medians[be] if medians[be] > 0 else float("inf")
                                 for be in bes[:-1]}}
        noisy += [f"{n}.{be} (max / min {spread(t):.3f})" for be, t in times.items() if spread(t) > NOISE_LIMIT]
        for be in bes:
            groups.setdefault(f"{be} B", {})[n] = [(t, p) for t, p, _ in samples[n, be]]
    return {"b": exe, "refs": refs, "backend": backend, "runs": runs, "frames": frames, "size": f"{size[0]}x{size[1]}",
            "results": results, "noisy": bool(noisy), "noisyPairs": noisy, "timerFloor": timer_floor_suspects(groups)}


def write_cross_reports(res: dict, out: Path) -> None:
    (out / "bench_cross.json").write_text(json.dumps(res, indent=1) + "\n", encoding="utf-8")
    refs, backend = res["refs"], res["backend"]
    columns = refs + [backend]

    def table(title: list[str], rows: list[list[str]]) -> list[str]:
        return ["", *("| " + " | ".join(r) + " |" for r in (title, ["---"] * len(title), *rows))]

    def number(values: dict, key: str, digits: int) -> str:
        return f"{values[key]:.{digits}f}" if key in values else "-"

    lines = [f"# bench_compare --cross: {res['runs']} x {res['frames']} frames at {res['size']}, validation off", "",
             f"Binary: `{res['b']}`"]
    lines += table(["scene"] + [f"{be} ms" for be in columns] + [f"{backend} / {r}" for r in refs],
                   [[n] + [number(r["medians"], be, 3) for be in columns] + [number(r["ratios"], x, 2) for x in refs]
                    for n, r in res["results"].items()])
    if any(r["gpu_medians"] for r in res["results"].values()):
        lines += table(["scene"] + [f"{be} GPU ms" for be in columns],
                       [[n] + [number(r["gpu_medians"], be, 3) for be in columns] for n, r in res["results"].items()])
    if res["noisy"]:
        lines += ["", f"**{NOISY_MESSAGE}**: " + ", ".join(res["noisyPairs"])]
    lines += [line for t in res["timerFloor"] for line in ("", f"**timer floor**: {t}")]
    if res.get("skipped"):
        lines += ["", "**not measured**: " + ", ".join(res["skipped"]) + " (generated file missing)"]
    (out / "bench_cross.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


def pass_problem(res: dict) -> int | None:
    """The exit code of a pass that cannot be compared (timer floor before noise), None for a usable one."""
    for t in res["timerFloor"]:
        print(f"bench_compare: timer floor: {t}", file=sys.stderr)
    if res["timerFloor"]:
        return EXIT_TIMER_FLOOR
    if res["noisy"]:
        print(f"bench_compare: {NOISY_MESSAGE}: " + ", ".join(res["noisyPairs"]), file=sys.stderr)
        return EXIT_NOISY
    return None


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--a", help="baseline headless binary (previous phase's gate)")
    ap.add_argument("--b", required=True, help="headless binary under test")
    ap.add_argument("--scenes", required=True, help="scenes file, e.g. scripts/bench_scenes.json")
    ap.add_argument("--cross", action="store_true", help="compare the backends of --b with each other (plan F7 Task 4)")
    ap.add_argument("--ref", help="--cross: comma-separated reference backends (default vulkan,d3d11)")
    ap.add_argument("--backend", choices=CROSS_BACKENDS, help="--cross: the backend under test (default d3d12)")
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
        if not args.cross and (args.ref is not None or args.backend is not None):
            raise BenchError("--ref and --backend need --cross")
        if not args.cross and args.a is None:
            raise BenchError("--a is required (or --cross to compare the backends of --b)")
        if args.cross and args.a is not None:
            raise BenchError("--a does not go with --cross (one binary, --b)")
        backend = args.backend or "d3d12"
        refs = (args.ref or "vulkan,d3d11").split(",")
        if len(set(refs)) != len(refs) or not all(r in CROSS_BACKENDS and r != backend for r in refs):
            raise BenchError(f"--ref expects different backends of {', '.join(CROSS_BACKENDS)} other than {backend} "
                             f"(got '{args.ref}')")
        scenes, skipped = skip_missing(load_scenes(Path(args.scenes)))
        out = Path(args.out)
        out.mkdir(parents=True, exist_ok=True)
        if args.cross:
            res = bench_cross(args.b, scenes, refs, backend, args.runs, args.frames, size, out)
            res["skipped"] = skipped
            write_cross_reports(res, out)
            for n, r in res["results"].items():
                print(f"{n}: " + ", ".join(f"{be} {ms:.3f} ms" for be, ms in r["medians"].items()) + "; "
                      + ", ".join(f"{backend} / {ref} {x:.2f}" for ref, x in r["ratios"].items()))
            print(f"bench_compare: reports {out / 'bench_cross.md'}")
            return pass_problem(res) or 0
        res = bench(args.a, args.b, scenes, args.runs, args.frames, size, out)
        res["skipped"] = skipped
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
    if (problem := pass_problem(res)) is not None:
        return problem
    regressions = [k for k, r in res["results"].items() if r["delta_pct"] > REGRESSION_PCT and not r.get("baseline")]
    if regressions:
        print(f"bench_compare: regression > 10 %: {', '.join(regressions)}", file=sys.stderr)
        return EXIT_REGRESSION
    print(f"bench_compare: every delta <= +10 %; reports {Path(args.out) / 'bench.md'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
