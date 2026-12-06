"""Scalability-level bench: interleaved runs of headless --bench over named configurations (plan F6 Task 1, F5 carry-over;
from the uncommitted F5 Task 5 / 6 / 8 helper build/f5_t8/bench_levels.py).

Usage:
    python scripts/bench_levels.py --exe <headless> [--exe2 <headless>] --runs <n> --frames <n> [--size 2560x1440]
                                   --out <json> --configs <a,b,...>

A config is `scene.backend.val[.extra...]`:
    scene    sponza (Sponza + the K-E light rig: 1 directional + 8 points) | ref (tests/assets/f05/reference_scene.gltf,
             its camera 0) | dragon (DragonAttenuation.glb, the F6 transmission baseline; plan F6 Task 9)
    backend  vulkan | d3d11
    val      on | off (validation; off = headless --no-validation, which F5 allows only with --bench)
    extras   sgall<N> (--sg N), sgS<N> (--sg ShadowQuality=N), sgL<N> (--sg LightingQuality=N), sgT<N> (--sg
             TextureQuality=N), sgE<N> (--sg EffectsQuality=N; plan F6 Task 9), cache
             (r.Shadow.Cache=1), noshadow (r.Shadow.Enable=0), mpl<N> (r.Shadow.MaxPointLights=N), fl10 (D3D11 feature
             level 10_0)
For run i = 1..runs, every config is rendered in the given order, by --exe then --exe2 (when given). Each run prints
frame_ms_avg / frame_ms_p95 / frame_stats. Per (config, binary) the median of frame_ms_avg, its runs and the frame_stats
of the median run are written to <json> and printed.

Exit codes (the K-E rules of scripts/bench_compare.py, reused from there):
    0  ok
    2  usage error, unknown config / extra, or a headless run failed
    3  noisy pass: some (config, binary) has max / min of its runs > 1.25 (bench_compare NOISE_LIMIT). Message
       "noisy pass: rerun the whole pass on an idle machine". There is deliberately no option to rerun a subset.
    4  timer floor: bench_compare.timer_floor_suspects flags a (backend, binary) group on 15.6 ms steps. Checked before
       the noise rule, as bench_compare does.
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
sys.path.insert(0, str(REPO / "scripts"))
from bench_compare import NOISE_LIMIT, NOISY_MESSAGE, timer_floor_suspects  # noqa: E402

EXIT_ERROR, EXIT_NOISY, EXIT_TIMER_FLOOR = 2, 3, 4
SPONZA = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models" / "Sponza" / "glTF" / "Sponza.gltf"
REF = REPO / "tests" / "assets" / "f05" / "reference_scene.gltf"
DRAGON = (REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models" / "DragonAttenuation" / "glTF-Binary"
          / "DragonAttenuation.glb")
LIGHTS = ["--light", "type=directional:dir=0.2,-1,0.25:intensity=3:name=sun"]
for _x in (-10, -3.5, 3.5, 10):
    for _z in (-2.5, 2.5):
        LIGHTS += ["--light", f"type=point:pos={_x},2,{_z}:color=1,0.8,0.6:intensity=20"]
SCENES = {
    "sponza": [str(SPONZA)] + LIGHTS,
    "ref": [str(REF), "--gltf-camera", "0"],
    "dragon": [str(DRAGON)],
}
BACKENDS = ("vulkan", "d3d11")
FRAME = re.compile(r"frame_ms_avg=([0-9.eE+-]+) frame_ms_p95=([0-9.eE+-]+)")
STATS = re.compile(r"frame_stats (.*)")


class BenchError(Exception):
    pass


def parse_configs(names: list[str]) -> list[tuple[str, str, str, bool, list[str]]]:
    """[(name, scene, backend, validation off, extra headless args)] of `scene.backend.val[.extra...]` names."""
    out = []
    for n in names:
        parts = n.split(".")
        if len(parts) < 3:
            raise BenchError(f"config '{n}': expected scene.backend.val[.extra...]")
        scene, backend, val = parts[:3]
        if scene not in SCENES:
            raise BenchError(f"config '{n}': unknown scene '{scene}' ({' | '.join(SCENES)})")
        if backend not in BACKENDS:
            raise BenchError(f"config '{n}': unknown backend '{backend}' ({' | '.join(BACKENDS)})")
        if val not in ("on", "off"):
            raise BenchError(f"config '{n}': validation must be on | off (got '{val}')")
        extra: list[str] = []
        for e in parts[3:]:
            num = re.fullmatch(r"(sgall|sgS|sgL|sgT|sgE|mpl)(\d+)", e)
            if num and num.group(1) == "sgall":
                extra += ["--sg", num.group(2)]
            elif num and num.group(1) == "sgS":
                extra += ["--sg", "ShadowQuality=" + num.group(2)]
            elif num and num.group(1) == "sgL":
                extra += ["--sg", "LightingQuality=" + num.group(2)]
            elif num and num.group(1) == "sgT":
                extra += ["--sg", "TextureQuality=" + num.group(2)]
            elif num and num.group(1) == "sgE":
                extra += ["--sg", "EffectsQuality=" + num.group(2)]
            elif num:
                extra += ["--cvar", "r.Shadow.MaxPointLights=" + num.group(2)]
            elif e == "cache":
                extra += ["--cvar", "r.Shadow.Cache=1"]
            elif e == "noshadow":
                extra += ["--cvar", "r.Shadow.Enable=0"]
            elif e == "fl10":
                extra += ["--d3d11-feature-level", "10_0"]
            else:
                raise BenchError(f"config '{n}': unknown extra '{e}'")
        out.append((n, scene, backend, val == "off", extra))
    return out


def headless_command(exe: str, scene: str, backend: str, noval: bool, extra: list[str], frames: int, w: int, h: int,
                     png: Path) -> list[str]:
    s = SCENES[scene]
    cmd = [str(exe), "--backend", backend, "--scene", s[0], *s[1:], *extra, "--width", str(w), "--height", str(h),
           "--bench", str(frames), "--asset-dir", str(REPO / "tests" / "assets"), "--out", str(png)]
    if noval:
        cmd.append("--no-validation")
    return cmd


def run_once(cmd: list[str]) -> tuple[float, float, dict[str, str]]:
    p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if p.returncode != 0:
        raise BenchError(f"exit {p.returncode}: {subprocess.list2cmdline(cmd)}\n{(p.stderr or '')[-3000:]}")
    m = FRAME.search(p.stdout or "")
    if not m:
        raise BenchError(f"no frame_ms_avg / frame_ms_p95 in the output of {subprocess.list2cmdline(cmd)}")
    st = STATS.search(p.stdout or "")
    stats = dict(kv.split("=", 1) for kv in st.group(1).split() if "=" in kv) if st else {}
    return float(m.group(1)), float(m.group(2)), stats


def parse_size(text: str) -> tuple[int, int]:
    m = re.fullmatch(r"(\d+)x(\d+)", text)
    if not m or int(m.group(1)) < 1 or int(m.group(2)) < 1:
        raise BenchError(f"--size expects WxH (got '{text}')")
    return int(m.group(1)), int(m.group(2))


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--exe", required=True)
    ap.add_argument("--exe2")
    ap.add_argument("--runs", type=int, default=3)
    ap.add_argument("--frames", type=int, default=300)
    ap.add_argument("--size", default="2560x1440")
    ap.add_argument("--configs", required=True)
    ap.add_argument("--out", required=True)
    try:
        a = ap.parse_args(argv)
    except SystemExit as e:
        return EXIT_ERROR if e.code else 0
    try:
        if a.runs < 1 or a.frames < 1:
            raise BenchError("--runs and --frames must be >= 1")
        w, h = parse_size(a.size)
        cfgs = parse_configs([c for c in a.configs.split(",") if c])
        if not cfgs:
            raise BenchError("--configs is empty")
        out = Path(a.out)
        out.parent.mkdir(parents=True, exist_ok=True)
        png = out.with_name(out.stem + "_last.png")
        exes = [("A", a.exe)] + ([("B", a.exe2)] if a.exe2 else [])
        res: dict[str, list[dict]] = {}
        for i in range(a.runs):
            for name, scene, backend, noval, extra in cfgs:
                for label, exe in exes:
                    ms, p95, stats = run_once(headless_command(exe, scene, backend, noval, extra, a.frames, w, h, png))
                    res.setdefault(f"{name}|{label}", []).append({"ms": ms, "p95": p95, "stats": stats})
                    print(f"run {i + 1} {name} {label}: {ms:.3f} ms p95 {p95:.3f} {stats}", flush=True)
    except BenchError as e:
        print(f"bench_levels: {e}", file=sys.stderr)
        return EXIT_ERROR
    except OSError as e:
        print(f"bench_levels: IO error: {e}", file=sys.stderr)
        return EXIT_ERROR
    summary, noisy = {}, []
    for k, runs in res.items():
        ms = [r["ms"] for r in runs]
        med = statistics.median(ms)
        mr = min(runs, key=lambda r: abs(r["ms"] - med))
        summary[k] = {"median_ms": med, "runs": ms, "stats_of_median_run": mr["stats"], "p95_of_median_run": mr["p95"]}
        if min(ms) <= 0 or max(ms) / min(ms) > NOISE_LIMIT:
            noisy.append(f"{k} (max / min {max(ms) / min(ms) if min(ms) > 0 else float('inf'):.3f})")
    groups: dict[str, dict[str, list[tuple[float, float]]]] = {}
    for k, runs in res.items():
        name, label = k.split("|")
        groups.setdefault(f"{name.split('.')[1]} {label}", {})[name] = [(r["ms"], r["p95"]) for r in runs]
    floor = timer_floor_suspects(groups)
    Path(a.out).write_text(json.dumps({"size": a.size, "frames": a.frames, "runs": a.runs, "exes": dict(exes),
                                       "summary": summary, "raw": res, "noisy": bool(noisy), "noisyConfigs": noisy,
                                       "timerFloor": floor}, indent=1) + "\n", encoding="utf-8")
    for k, v in summary.items():
        print(f"{k}: median {v['median_ms']:.3f} ms {v['runs']} {v['stats_of_median_run']}")
    for t in floor:
        print(f"bench_levels: timer floor: {t}", file=sys.stderr)
    if floor:
        return EXIT_TIMER_FLOOR
    if noisy:
        print(f"bench_levels: {NOISY_MESSAGE}: " + ", ".join(noisy), file=sys.stderr)
        return EXIT_NOISY
    print("bench_levels: every config within max / min <= 1.25; timer floor check pass")
    return 0


if __name__ == "__main__":
    sys.exit(main())
