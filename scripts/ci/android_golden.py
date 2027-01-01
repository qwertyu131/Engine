#!/usr/bin/env python3
"""The golden cases of one backend on an Android device or emulator, compared with the committed images (plan F11 Tasks 6 and 10).

    python3 scripts/ci/android_golden.py --build build/android-vulkan-x64 --shader-dir <dir> --out <dir> --shard 2/6
    python3 scripts/ci/android_golden.py --backend gles-es300 --build build/android-gles-x64 --shader-dir <dir> --out <dir> --shard 1/3

scripts/run_golden.py does the work: the cases, pins, thresholds, probes and relations are the ones of every other system. Here
only headless and golden run on the device. Left out: cases and pairs of other backends, and the render hashes, which belong to one
adapter (decision D8). Shard K/N takes every N-th group of cases; cases that name each other stay in one group.

--backend gles-es300 and gles-es320: the cases that run_golden.py --mirror derives from those of D3D11 and Vulkan (plan F10 Task 17).
OpenGL ES 3.0 is tier 0: the cases of D3D11 at feature level 10_0. OpenGL ES 3.2 is tier 1: the others. Each keeps its reference, and
is also compared with the accepted D3D11 image of the case if that is in the repository: as a reference, or in
tests/golden/f11/fl10_0, which completes those of feature level 10_0. Its SHA-256 is the one in render_hashes.txt of the phase.

Every render must name the software driver of the emulator as its adapter, the same one in the whole phase: the results belong to
that driver.

The repository must have the same path on both systems (ROOT/repo of scripts/android_run.py): golden reads a manifest with paths.

A case that fails is in tests/golden/f11/emulator.json (gles: emulator-gles.json) with its cause, or the run fails. The entry has
the largest mean FLIP that the cause was found for ("maxFlip"), and the largest difference of a probed colour ("probeTol"). For a rounding it has "ignoreOneStep" instead: the mean FLIP without
the pixels that differ by one step of 255 is held against the case's own threshold, as in tests/golden/f12/lavapipe.json. A case that passes although it is listed fails the run too, so an entry goes when its cause goes.
Prints one line `RESULT <json>` per phase, for logs: per case the status, mean FLIP, limit and, unless it passed, the SHA-256 of the
image. With --host the listed cases run on this machine instead: with the emulator's own driver (VK_DRIVER_FILES) the same images
come out if the driver is the cause, and not Android. Exit code: 0 as described, 1 not, 2 usage.
"""
import argparse
import dataclasses
import json
import re
import shutil
import subprocess
import sys
import traceback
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
F11 = REPO / "tests" / "golden" / "f11"


@dataclasses.dataclass(frozen=True)
class Backend:
    driver: str  # a part of the adapter's name
    adapter: re.Pattern
    checks: re.Pattern  # the line that says that the driver's use is checked
    without_checks: str
    options: tuple
    known_file: Path


def gles_backend(version):
    return Backend("llvmpipe", re.compile(r"\[info\] backend gles: (.+)"),
                   re.compile(rf"\[info\] gles: OpenGL ES {re.escape(version)}, .*debug output on"),
                   f"headless ran without OpenGL ES {version} or without debug output",
                   ("--gles-version", version.replace(".", "") + "0"), F11 / "emulator-gles.json")


BACKENDS = {
    # Mesa's lavapipe, the software GPU of the emulator
    "vulkan": Backend("llvmpipe", re.compile(r"\[info\] backend vulkan: (.+)"), re.compile(re.escape(android_smoke.VALIDATION)),
                      "headless ran without the validation layer", (), F11 / "emulator.json"),
    # the ANGLE of Android on that driver. The emulator's own OpenGL ES ends at 3.1 and has no debug output
    "gles-es300": gles_backend("3.0"),
    "gles-es320": gles_backend("3.2"),
}
GLES_PHASES = {"gles-es300": PHASES, "gles-es320": tuple(p for p in PHASES if p != "f16")}  # f10/mirror_gles.json has no f16
GLES_BOUND = {"thresholdFlip": 0.02, "thresholdReason": "OpenGL ES against the accepted D3D11 render of the same tier: the bound that "
                                                        "the mirrors start with (plan F10 Task 17)"}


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


def gles_mirror(backend, cases):
    """run_golden's mirror of the cases for this version of OpenGL ES."""
    levels = {b: level for b, level in run_golden.MIRRORED_LEVEL.items() if b != "gles"}
    run_golden.MIRRORED_LEVEL = {**levels, "gles": "10_0"} if backend == "gles-es300" else levels
    m = run_golden.mirror_cases(cases, "gles", {"d3d11": GLES_BOUND})
    m.phase = "f11"
    for c in m.cases:
        if backend == "gles-es300" and "ref" in c and "sample-viewer" not in c["ref"]:
            c.update(GLES_BOUND)  # the reference is the D3D11 image itself
    return m


def accepted_images(phase, cases):
    """{name of a D3D11 case of `cases`: the file in the repository that has the SHA-256 of its accepted image}"""
    home = run_golden.GOLDEN_DIR / phase
    _, accepted = run_golden.read_hashes(home / run_golden.HASH_FILE)
    files = {f.resolve() for f in (F11 / "fl10_0").glob("*.png")}
    files |= {(home / c["ref"]).resolve() for c in cases if "ref" in c and "sample-viewer" not in c["ref"]}
    images = {run_golden.file_sha256(f): f for f in files}
    return {name: images[sha] for name, sha in accepted.items() if sha in images}


def gles_shard(backend, phases, k, n):
    """{phase: the mirror with the cases of shard k of n (1..n)}"""
    mirrors = {}
    for p in (p for p in phases if p in GLES_PHASES[backend]):
        m = mirrors[p] = gles_mirror(backend, phases[p])
        images = accepted_images(p, phases[p])
        m.cases = [c for c in m.cases if "compareWith" not in c or c["compareWith"] in images]
    every = [(p, g) for p, m in mirrors.items() for g in groups(m.cases)]
    out = {}
    for p, g in every[k - 1::n]:
        out.setdefault(p, []).extend(g)
    for p, cases in out.items():
        wanted = {c["compareWith"] for c in cases if "compareWith" in c}
        out[p] = dataclasses.replace(mirrors[p], cases=cases, partners={x: c for x, c in mirrors[p].partners.items() if x in wanted})
    return out


def write_partners(phase, mirror, folder):
    """The accepted images of the partners, as a finished run of the phase would leave them in `folder`; the files outside it."""
    images = accepted_images(phase, run_golden.load_manifest(run_golden.manifest_path(run_golden.GOLDEN_DIR, phase))["cases"])
    (folder / "render").mkdir(parents=True, exist_ok=True)
    outside = []
    for name, case in mirror.partners.items():
        file = run_golden.case_output(case, folder)
        file.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(images[name], file)
        outside += [file] if "out" in case else []
    return outside


def groups(cases):
    """Lists of cases that belong together, in the order of the file."""
    parent = {c["name"]: c["name"] for c in cases}

    def root(n):
        while parent[n] != n:
            n = parent[n]
        return n
    for c in cases:
        for other in (c.get("test"), c.get("compareWith"), c.get("sameAs"), (c.get("differsFrom") or {}).get("case")):
            if other in parent:  # not the partner of a mirror: it is no case of the run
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


def verdict(results, known, file_name):
    """What the run says about one phase: (counts, problems). `known`: {case: {"cause", "maxFlip" or "ignoreOneStep"}}."""
    counts, problems = {}, []
    for c in results["cases"]:
        state, entry, flip, rest = c["status"], known.get(c["name"]), c.get("flipMean"), c.get("flipWithoutOneStep")
        if entry and entry.get("ignoreOneStep"):
            value, limit = rest, c.get("thresholdFlip")
        else:
            value, limit = flip, entry and entry["maxFlip"]
        if state in ("PASS", "XFAIL"):
            if entry:
                problems.append(f"{c['name']}: passes although it is in {file_name}: remove the entry")
        elif entry and c.get("reason") == "over-threshold" and not failed_probes(c, entry.get("probeTol", 0)) \
                and isinstance(value, (int, float)) and value <= limit:
            state = "KNOWN"
        else:
            detail = c.get("detail") or ""
            if c.get("reason") == "headless-failed":  # without the probes of the missing image
                detail = detail.rpartition("; ")[2]
            less = f" ({rest:.4f} without one-step differences)" if isinstance(rest, (int, float)) else ""
            problems.append(f"{c['name']}: {state} {c.get('reason') or ''} FLIP {flip}{less} (limit {c.get('thresholdFlip')}), "
                            f"{failed_probes(c)} probes failed, {detail}")
        counts[state] = counts.get(state, 0) + 1
    return counts, problems


def failed_probes(case, tolerance=0):
    """The probes that failed, without those for a colour that is within `tolerance`."""
    def near(p):
        return bool(p.get("got") and "rgba" in p) and all(abs(a - b) <= tolerance for a, b in zip(p["got"], p["rgba"]))
    return sum(not p.get("pass") and not near(p) for p in case.get("probes", []))


def adapter_problems(adapters):
    """What is wrong with the adapters that the renders of one phase named."""
    if len(adapters) == 1:
        return []
    return ["no render named its adapter" if not adapters else f"more than one adapter: {sorted(adapters)}"]


class OnDevice:
    """Puts the device under run_golden: rendering a case, and `golden batch`."""
    def __init__(self, device, build, shader_dir, backend):
        self.device, self.shader_dir, self.backend = device, shader_dir, backend
        self.adapters = set()  # what the renders since the last clear() named
        self.headless = build / "apps" / "headless" / "Debug" / "headless"
        self.golden = build / "tools" / "golden" / "Debug" / "golden"

    def find_exe(self, build_dir, subdir, name, config):
        return {"headless": self.headless, "golden": self.golden}[name]

    def render_case(self, headless, case, png):
        code, log = self.device.run(headless, run_golden.headless_command(headless, case, png)[1:] +
                                    ["--shader-dir", str(self.shader_dir), *self.backend.options], pull=[png], timeout=1800)
        why = None
        adapter = self.backend.adapter.search(log)
        if adapter:
            self.adapters.add(adapter.group(1).strip())
        if code != 0:
            why = f"headless exited {code}"
        elif not png.is_file():
            why = "headless wrote no PNG"
        elif not self.backend.checks.search(log):
            why = self.backend.without_checks
        elif not adapter:
            why = "headless named no adapter"
        elif self.backend.driver not in adapter.group(1):
            why = f"the adapter is not {self.backend.driver}: {adapter.group(1).strip()}"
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

    def without_one_step(self, results, known, out):
        """Gives every case over its threshold "flipWithoutOneStep": near 0, rounding is the whole difference. Not for an entry with
        its own maxFlip."""
        cases, folder = [], out / "one-step"
        for c in results["cases"]:
            if c["status"] == "FAIL" and c.get("reason") == "over-threshold" and "maxFlip" not in known.get(c["name"], {}):
                test, ref = folder / f"{c['name']}.png", out / c["ref"]
                folder.mkdir(exist_ok=True)
                if run_golden.write_without_one_step(out / c["test"], ref, test) is not None:
                    cases.append({"name": c["name"], "test": str(test), "ref": str(ref), "frameTimeMs": None})
        if not cases:
            return
        manifest = folder / "manifest.json"
        manifest.write_text(json.dumps({"phase": "f11", "cases": cases}), encoding="utf-8")
        self.device.run(self.golden, ["batch", "--manifest", str(manifest), "--out", str(folder)],
                        push=[manifest, *(Path(c["test"]) for c in cases)], pull=[folder / "results.json"], timeout=1800)
        flips = {c["name"]: c["flipMean"] for c in json.loads((folder / "results.json").read_text(encoding="utf-8"))["cases"]}
        for c in results["cases"]:
            if c["name"] in flips:
                c["flipWithoutOneStep"] = flips[c["name"]]

    def install(self):
        run_golden.find_exe = self.find_exe
        run_golden.render_case = self.render_case
        run_golden.subprocess = SimpleNamespace(run=self.run)


def take_over(cases_of, mirrors):
    """run_golden with these cases, and without what belongs to one adapter or to whole sets."""
    run_golden.load_manifest = lambda path: {"phase": path.parent.name, "cases": cases_of[path.parent.name]}
    run_golden.load_mirror = lambda backend, phase: mirrors[phase]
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
    ap.add_argument("--backend", choices=sorted(BACKENDS), default="vulkan")
    ap.add_argument("--host", action="store_true", help="the Vulkan cases of emulator.json, on this machine")
    ap.add_argument("--shard", default="1/1")
    ap.add_argument("--jobs", type=int, default=2)
    ap.add_argument("--phases", default=",".join(PHASES))
    o = ap.parse_args(argv)
    k, n = (int(x) for x in o.shard.split("/"))
    if not 1 <= k <= n:
        ap.error("--shard K/N with 1 <= K <= N")
    if not o.host and (o.shader_dir is None or android_run.device_path(REPO) != str(REPO)):
        ap.error(f"the repository must be at {android_run.device_path(REPO)}, and --shader-dir is needed")
    if o.host and o.backend != "vulkan":
        ap.error("--host is for Vulkan")
    backend = BACKENDS[o.backend]
    phases = {p: run_golden.load_manifest(run_golden.manifest_path(run_golden.GOLDEN_DIR, p))["cases"] for p in o.phases.split(",")}
    mirrors = gles_shard(o.backend, phases, k, n) if o.backend != "vulkan" else {}
    cases_of = {p: m.cases for p, m in mirrors.items()} or shard(phases, k, n)
    runner = None
    known = json.loads(backend.known_file.read_text(encoding="utf-8"))["known"]
    if o.host:
        cases_of = listed(cases_of, known)
    else:
        outside = [f for p, m in mirrors.items() for f in write_partners(p, m, o.out / "partners" / p)]
        try:
            device = android_run.Device(android_run.find_adb())
            push_inputs(device, cases_of)
            device.push(o.shader_dir)
            for f in [o.out / "partners", *outside] if mirrors else []:
                device.push(f)
        except android_run.RunError as e:
            print(f"android_golden: {e}", file=sys.stderr)
            android_app.annotate("error", "android_golden.py failed", str(e))
            return e.code
        runner = OnDevice(device, o.build, o.shader_dir, backend)
        runner.install()
    take_over(cases_of, mirrors)
    total, problems, adapters, images = {}, [], set(), []
    for phase, cases in cases_of.items():
        out = o.out / phase
        if runner:
            runner.adapters.clear()
        code = run_golden.run(SimpleNamespace(build_dir=str(o.build), config="Debug", phase=phase, out_dir=str(out), jobs=o.jobs,
                                              mirror="gles" if mirrors else None,
                                              partner_dir=str(o.out / "partners" / phase) if mirrors else None))
        if code not in (0, 1):
            problems.append(f"{phase}: run_golden ended with {code}")
            continue
        results = json.loads((out / "results.json").read_text(encoding="utf-8"))
        if runner:
            runner.without_one_step(results, known, out)
        counts, bad = verdict(results, known, backend.known_file.name)
        by_name, flips = {c["name"]: c for c in cases}, {c["name"]: c.get("flipWithoutOneStep") for c in results["cases"]}
        for i, text in enumerate(bad):
            case = by_name.get(text.split(":")[0], {})
            png = out / "render" / f"{case.get('name')}.png"
            rest = flips.get(case.get("name"))
            if "ref" in case and png.is_file() and (rest is None or rest > case.get("thresholdFlip", run_golden.GOLDEN_DEFAULT_FLIP)):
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
    title = f"golden cases of {o.backend} on {where}"
    android_app.annotate("error" if problems else "notice", title, "\n".join(
        [summary, *(["adapter: " + ", ".join(sorted(adapters))] if runner else []), *problems[:8]]))
    for i in range(8, len(problems), 8):  # one annotation holds 4096 characters, one step shows 10 of them
        android_app.annotate("error", title, "\n".join(problems[i:i + 8]))
    for i in range(0, len(images), 40):
        android_app.annotate("notice", f"images of the known cases on {where}", "\n".join(images[i:i + 40]))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    try:
        sys.exit(main(sys.argv[1:]))
    except Exception:
        android_app.annotate("error", "android_golden.py failed", traceback.format_exc()[-3000:])
        raise
