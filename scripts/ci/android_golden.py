#!/usr/bin/env python3
"""Every Vulkan golden case on an Android device or emulator, compared with the committed references (plan F11 Task 6).

    python3 scripts/ci/android_golden.py --build build/android-vulkan-x64 --shader-dir <dir> --out <dir> --shard 2/6

scripts/run_golden.py does the work: the cases, pins, thresholds, probes and relations are the ones of every other system. Here
only headless and golden run on the device. Left out: cases and pairs of other backends, and the render hashes, which belong to one
adapter (decision D8). Shard K/N takes every N-th group of cases; cases that name each other stay in one group.

Every render must name Mesa's llvmpipe as its adapter, the same one in the whole phase: the results belong to that driver.

The repository must have the same path on both systems (ROOT/repo of scripts/android_run.py): golden reads a manifest with paths.

A case that fails is in tests/golden/f11/emulator.json with its cause, or the run fails. The entry has the largest mean FLIP that the
cause was found for ("maxFlip"); a case that passes although it is listed fails the run too, so an entry goes when its cause goes.
Prints one line `RESULT <json>` per phase, for logs: per case the status, mean FLIP, limit and, unless it passed, the SHA-256 of the
image. With --host the listed cases run on this machine instead: with the emulator's own driver (VK_DRIVER_FILES) the same images
come out if the driver is the cause, and not Android. Exit code: 0 as described, 1 not, 2 usage.
"""
import argparse
import json
import re
import subprocess
import sys
from pathlib import Path
from types import SimpleNamespace
from urllib.parse import unquote

REPO = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(REPO / "scripts"), str(REPO / "scripts" / "ci")]
import android_app  # noqa: E402
import android_run  # noqa: E402
import android_smoke  # noqa: E402
import run_golden  # noqa: E402

PHASES = ("f02", "f03", "f04", "f05", "f06", "f06b", "f06n", "f08", "f16")
DRIVER = "llvmpipe"  # Mesa's lavapipe, the software GPU of the emulator
ADAPTER = re.compile(r"\[info\] backend vulkan: (.+)")
KNOWN_FILE = REPO / "tests" / "golden" / "f11" / "emulator.json"


def vulkan_cases(cases):
    """The Vulkan renders and what compares only them."""
    renders = {c["name"] for c in cases if c.get("backend") == "vulkan"}
    out = []
    for c in cases:
        if "compareWith" in c:
            if {c["test"], c["compareWith"]} <= renders:
                out.append(c)
        elif c["name"] in renders:
            other = {c.get("sameAs"), (c.get("differsFrom") or {}).get("case")} - {None}
            if not other <= renders:
                raise SystemExit(f"case {c['name']} names a case of another backend: {sorted(other - renders)}")
            out.append(c)
    return out


def groups(cases):
    """Lists of cases that belong together, in the order of the file."""
    parent = {c["name"]: c["name"] for c in cases}

    def root(n):
        while parent[n] != n:
            n = parent[n]
        return n
    for c in cases:
        for other in (c.get("test"), c.get("compareWith"), c.get("sameAs"), (c.get("differsFrom") or {}).get("case")):
            if other:
                parent[root(other)] = root(c["name"])
    out = {}
    for c in cases:
        out.setdefault(root(c["name"]), []).append(c)
    return list(out.values())


def shard(phases, k, n):
    """{phase: cases of shard k of n (1..n)}"""
    every = [(p, g) for p, cases in phases.items() for g in groups(vulkan_cases(cases))]
    out = {}
    for p, g in every[k - 1::n]:
        out.setdefault(p, []).extend(g)
    return out


def verdict(results, known):
    """What the run says about one phase: (counts, problems). `known`: {case: {"cause", "maxFlip"}}."""
    counts, problems = {}, []
    for c in results["cases"]:
        state, entry, flip = c["status"], known.get(c["name"]), c.get("flipMean")
        if state in ("PASS", "XFAIL"):
            if entry:
                problems.append(f"{c['name']}: passes although it is in {KNOWN_FILE.name}: remove the entry")
        elif entry and c.get("reason") == "over-threshold" and not failed_probes(c) \
                and isinstance(flip, (int, float)) and flip <= entry["maxFlip"]:
            state = "KNOWN"
        else:
            problems.append(f"{c['name']}: {state} {c.get('reason') or ''} FLIP {flip} (limit {c.get('thresholdFlip')}), "
                            f"{failed_probes(c)} probes failed, {c.get('detail') or ''}")
        counts[state] = counts.get(state, 0) + 1
    return counts, problems


def failed_probes(case):
    return sum(not p.get("pass") for p in case.get("probes", []))


def adapter_problems(adapters):
    """What is wrong with the adapters that the renders of one phase named."""
    if len(adapters) == 1:
        return []
    return ["no render named its adapter" if not adapters else f"more than one adapter: {sorted(adapters)}"]


class OnDevice:
    """Puts the device under run_golden: rendering a case, and `golden batch`."""
    def __init__(self, device, build, shader_dir):
        self.device, self.shader_dir = device, shader_dir
        self.adapters = set()  # what the renders since the last clear() named
        self.headless = build / "apps" / "headless" / "Debug" / "headless"
        self.golden = build / "tools" / "golden" / "Debug" / "golden"

    def find_exe(self, build_dir, subdir, name, config):
        return {"headless": self.headless, "golden": self.golden}[name]

    def render_case(self, headless, case, png):
        code, log = self.device.run(headless, run_golden.headless_command(headless, case, png)[1:] +
                                    ["--shader-dir", str(self.shader_dir)], pull=[png], timeout=1800)
        why = None
        adapter = ADAPTER.search(log)
        if adapter:
            self.adapters.add(adapter.group(1).strip())
        if code != 0:
            why = f"headless exited {code}"
        elif not png.is_file():
            why = "headless wrote no PNG"
        elif android_smoke.VALIDATION not in log:
            why = "headless ran without the validation layer"
        elif not adapter:
            why = "headless named no adapter"
        elif DRIVER not in adapter.group(1):
            why = f"the adapter is not {DRIVER}: {adapter.group(1).strip()}"
        m = run_golden.FRAME_MS_AVG.search(log)
        return run_golden.Render(float(m.group(1)) if m and not why else None, why, "",
                                 f"case '{case['name']}': {why}\n{log.strip()[-1500:]}\n" if why else "")

    def run(self, cmd, **options):
        if cmd[0] != str(self.golden):
            return subprocess.run(cmd, **options)
        out = Path(cmd[cmd.index("--out") + 1])
        code, text = self.device.run(self.golden, cmd[1:], push=[cmd[cmd.index("--manifest") + 1]], pull=[out / "results.json"],
                                     timeout=1800)
        return subprocess.CompletedProcess(cmd, code, text, "")

    def install(self):
        run_golden.find_exe = self.find_exe
        run_golden.render_case = self.render_case
        run_golden.subprocess = SimpleNamespace(run=self.run)


def take_over(cases_of):
    """run_golden with these cases, and without what belongs to one adapter or to whole sets."""
    run_golden.load_manifest = lambda path: {"phase": path.parent.name, "cases": cases_of[path.parent.name]}
    run_golden.device_identity = lambda *a: {}
    run_golden.baseline_mismatch = lambda *a: "another adapter (plan F11 D8)"
    run_golden.expected_fail_caps = lambda cases: []  # of whole sets; the usual run checks them


def listed(cases_of, known):
    """The groups with a case of `known`."""
    out = {p: [c for g in groups(cases) if any(c["name"] in known for c in g) for c in g] for p, cases in cases_of.items()}
    return {p: cases for p, cases in out.items() if cases}


def line(case, png):
    out = [case["status"], case.get("flipMean"), case.get("thresholdFlip")]
    return out if case["status"] == "PASS" or not png.is_file() else out + [run_golden.file_sha256(png)]


def fingerprints(lines, known):
    """Mean FLIP and the start of the SHA-256 of the images of the known cases: equal in the job `driver` if the driver is the cause."""
    return [f"{name} {x[1] if x[1] is None else format(x[1], '.4f')} {x[3][:12]}" for name, x in lines.items() if name in known and len(x) > 3]


def inputs(cases):
    """What the scenes of `cases` need: a .glb alone, else its folder and the folders a .gltf refers to."""
    found = {REPO / "tests" / "assets" / d for d in ("environments", "f02")}
    for case in (c for c in cases if "scene" in c and not c["scene"].startswith("builtin:")):
        scene = REPO / case["scene"]
        alone = scene.suffix == ".glb" and scene.parent.name != "glTF-Binary"
        found.add(scene if alone else scene.parent)
        if scene.suffix == ".gltf" and scene.is_file():
            gltf = json.loads(scene.read_text(encoding="utf-8"))
            for item in gltf.get("buffers", []) + gltf.get("images", []):
                uri = item.get("uri", "data:")
                if not uri.startswith("data:"):
                    found.add((scene.parent / unquote(uri)).resolve().parent)
    return sorted(f for f in found if not any(f != g and f.is_relative_to(g) for g in found))


def push_inputs(device, cases_of):
    device.push(REPO / "tests" / "golden")
    folders = inputs(c for cases in cases_of.values() for c in cases)
    for f in folders:
        device.push(f)


def main(argv):
    ap = argparse.ArgumentParser(prog="android_golden.py", allow_abbrev=False)
    for name in ("--build", "--shader-dir", "--out"):
        ap.add_argument(name, type=lambda p: Path(p).absolute(), required=name != "--shader-dir")
    ap.add_argument("--host", action="store_true", help="the cases of emulator.json, on this machine")
    ap.add_argument("--shard", default="1/1")
    ap.add_argument("--jobs", type=int, default=2)
    ap.add_argument("--phases", default=",".join(PHASES))
    o = ap.parse_args(argv)
    k, n = (int(x) for x in o.shard.split("/"))
    if not 1 <= k <= n:
        ap.error("--shard K/N with 1 <= K <= N")
    if not o.host and (o.shader_dir is None or android_run.device_path(REPO) != str(REPO)):
        ap.error(f"the repository must be at {android_run.device_path(REPO)}, and --shader-dir is needed")
    phases = {p: run_golden.load_manifest(run_golden.manifest_path(run_golden.GOLDEN_DIR, p))["cases"] for p in o.phases.split(",")}
    cases_of = shard(phases, k, n)
    runner = None
    known = json.loads(KNOWN_FILE.read_text(encoding="utf-8"))["known"]
    if o.host:
        cases_of = listed(cases_of, known)
    else:
        try:
            device = android_run.Device(android_run.find_adb())
            push_inputs(device, cases_of)
            device.push(o.shader_dir)
        except android_run.RunError as e:
            print(f"android_golden: {e}", file=sys.stderr)
            return e.code
        runner = OnDevice(device, o.build, o.shader_dir)
        runner.install()
    take_over(cases_of)
    total, problems, adapters, images = {}, [], set(), []
    for phase, cases in cases_of.items():
        out = o.out / phase
        if runner:
            runner.adapters.clear()
        code = run_golden.run(SimpleNamespace(build_dir=str(o.build), config="Debug", phase=phase, out_dir=str(out), jobs=o.jobs))
        if code not in (0, 1):
            problems.append(f"{phase}: run_golden ended with {code}")
            continue
        results = json.loads((out / "results.json").read_text(encoding="utf-8"))
        counts, bad = verdict(results, known)
        by_name = {c["name"]: c for c in cases}
        for i, text in enumerate(bad):
            case = by_name.get(text.split(":")[0], {})
            png = out / "render" / f"{case.get('name')}.png"
            if "ref" in case and png.is_file():
                ref = (run_golden.manifest_path(run_golden.GOLDEN_DIR, phase).parent / case["ref"]).resolve()
                bad[i] += "; " + android_smoke.differences(png, ref, 4)[1]
        if runner:
            adapters |= runner.adapters
            bad += adapter_problems(runner.adapters)
        problems += [f"{phase}: {b}" for b in bad]
        lines = {c["name"]: line(c, out / "render" / f"{c['name']}.png") for c in results["cases"]}
        images += fingerprints(lines, known)
        print("RESULT " + json.dumps({"phase": phase, "adapters": sorted(runner.adapters) if runner else None, "counts": counts,
                                      "cases": lines}))
        for state, number in counts.items():
            total[state] = total.get(state, 0) + number
    for p in problems:
        print(f"PROBLEM {p}")
    summary = f"android_golden: shard {o.shard}: {total}, {len(problems)} problem(s)"
    print(summary)
    where = "Linux" if o.host else "the emulator"
    android_app.annotate("error" if problems else "notice", f"golden cases on {where}", "\n".join(
        [summary, *(["adapter: " + ", ".join(sorted(adapters))] if runner else []), *problems]))
    for i in range(0, len(images), 40):
        android_app.annotate("notice", f"images of the known cases on {where}", "\n".join(images[i:i + 40]))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main(sys.argv[1:]))
