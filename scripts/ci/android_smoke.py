#!/usr/bin/env python3
"""Renders a few golden cases on an Android device or emulator and compares them there (plan F11 Task 2).

    python3 scripts/ci/android_smoke.py --build build/android-vulkan-x64 --shader-dir build/shaders-spirv --out android-smoke

Every case is rendered twice: with the best Vulkan the device has, and capped at Vulkan 1.1, where the engine uses render
passes (plan F11 Task 5). The two images must be equal byte for byte.

The cases, commands, references, thresholds and probes are the ones of tests/golden, unchanged; one case per mechanism of the
renderer. Every case prints one line; <out>/results.json has all of them, next to the images.
Exit code: 0 = every case renders without a validation message, within its threshold and with its probes, or is over its
threshold for the reason KNOWN gives; 1 = not; 2 = usage.
"""
import argparse
import json
import re
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts"))
import android_run  # noqa: E402
import run_golden  # noqa: E402

CASES = {
    "f02": ["triangle.vulkan", "textured-cube.vulkan", "pbr-spheres.vulkan"],
    "f03": ["DamagedHelmet.vulkan", "AlphaBlendModeTest.vulkan"],
    "f04": ["anim.AnimatedColorsCube.t0.900.vulkan", "anim.BrainStem.t24.416.vulkan"],
    "f06": ["CubeVisibility.t0.000.vulkan"],
    "f06b": ["MixedDegrees.sanity"],
    "f08": ["hdr.force.DamagedHelmet.vulkan", "taa.DamagedHelmet.n16.vulkan", "cluster.512.shadow.vulkan"],
}

# Over the threshold for a found reason, until the adapter rules of plan F12 Task 8 exist. Allowed is only this: every pixel
# within 1 of 255. It counts as "known", not as passed, and passing the threshold is a failure too (then the entry goes).
KNOWN = {"triangle.vulkan": "clear colour 0.1 is 25.5 of 255: this driver rounds it to 26, the reference's hardware to 25"}
APP_MODEL = "tests/assets/glTF-Sample-Assets/Models/BoomBox"  # in the viewer's APK (plan F11 Task 7): CC0, no animation
VALIDATION = "VK_LAYER_KHRONOS_validation"  # in headless' line about the device when the layer is on


def select(cases=None):
    """[(phase, case, reference file)] with the pins of the phases that F8 must not change."""
    out = []
    for phase, names in (cases or CASES).items():
        path = run_golden.manifest_path(run_golden.GOLDEN_DIR, phase)
        found = {c["name"]: c for c in run_golden.load_manifest(path)["cases"]}
        for name in names:
            case = dict(found[name])
            if phase in run_golden.PINNED_PHASES:
                case["cvars"] = run_golden.load_pins(run_golden.PINS_FILE, True) + case.get("cvars", [])
            out.append((phase, case, (path.parent / case["ref"]).resolve()))
    return out


def pushed(cases):
    """The files that the cases read: the folder of each model, or one file from a folder with many models."""
    out = {REPO / "tests" / "assets" / d for d in ("environments", "f02")}  # f02: the texture of the built-in cube
    for _, case, ref in cases:
        out.add(ref)
        if not case["scene"].startswith("builtin:"):
            scene = REPO / case["scene"]
            out.add(scene.parent if "Models" in scene.parts or scene.suffix == ".gltf" else scene)
    return sorted(out)


def differences(png, ref, most=16):
    """What a FLIP value cannot say. (largest difference, text: how many pixels differ, by how much, and the worst ones)"""
    (w, h, a), (rw, rh, b) = run_golden.read_rgba(png), run_golden.read_rgba(ref)
    if (w, h) != (rw, rh) or not a:
        return 255, f"{w} x {h} pixels, the reference has {rw} x {rh}"
    found = [(i // 4, max(abs(a[i + c] - b[i + c]) for c in range(3))) for i in range(0, len(a), 4) if a[i:i + 3] != b[i:i + 3]]
    steps = {n: sum(d >= n for _, d in found) for n in (1, 3, 9, 33, 129)}
    worst = sorted(found, key=lambda f: -f[1])[:most]
    pixels = [f"({i % w}, {i // w}, {tuple(a[i * 4:i * 4 + 3])}, {tuple(b[i * 4:i * 4 + 3])})" for i, _ in worst]
    return worst[0][1] if worst else 0, (f"{len(found)} of {w * h} pixels differ; by at least {steps}; the largest "
                                         f"(x, y, image, reference): {', '.join(pixels)}")


def run_case(device, build, shader_dir, out, phase, case, ref):
    headless, golden = (build / d / "Debug" / d.name for d in (Path("apps/headless"), Path("tools/golden")))
    png, diff, js = (out / phase / f"{case['name']}{s}" for s in (".png", ".diff.png", ".json"))
    r = {"phase": phase, "name": case["name"], "state": "FAIL"}

    def cmd_for(image):
        return run_golden.headless_command(headless, case, image)[1:] + ["--shader-dir", str(shader_dir), "--asset-dir",
                                                                         str(REPO / "tests" / "assets")]

    begin = time.monotonic()
    code, log = device.run(headless, cmd_for(png), pull=[png], timeout=900)
    r.update(headless=code, seconds=round(time.monotonic() - begin, 1))
    (out / phase / f"{case['name']}.log").write_text(log, encoding="utf-8")
    adapter = re.search(r"\[info\] backend vulkan: (.*)", log)
    r["adapter"] = adapter.group(1) if adapter else None
    if code != 0:
        r["error"] = log.strip()[-1500:]
        return r
    threshold = case.get("thresholdFlip", run_golden.GOLDEN_DEFAULT_FLIP)
    old = out / phase / f"{case['name']}.vulkan-1.1.png"
    code, old_log = device.run(headless, cmd_for(old) + ["--vulkan-version", "1.1"], pull=[old], timeout=900)
    if code != 0 or "render passes" not in old_log or VALIDATION not in old_log:
        r["error"] = f"Vulkan 1.1: headless {code}: " + old_log.strip()[-1500:]
        return r
    if run_golden.read_rgba(old) != run_golden.read_rgba(png):
        r["error"] = "Vulkan 1.1 gives another image: " + differences(old, png)[1]
        return r
    code, text = device.run(golden, ["compare", "--test", str(png), "--ref", str(ref), "--out-diff", str(diff),
                                     "--threshold-flip", str(threshold), "--json", str(js)], pull=[diff, js])
    r.update(golden=code, threshold=threshold)
    if js.exists():
        r["compare"] = json.loads(js.read_text(encoding="utf-8"))
    else:
        r["error"] = text.strip()[-1500:]
    probes = run_golden.check_probes(*run_golden.read_rgba(png), case.get("probes", []))
    r["probesFailed"] = [p for p in probes if not p["pass"]]
    if VALIDATION not in log:
        r["error"] = "headless ran without the validation layer"
        return r
    known = KNOWN.get(case["name"])
    if code == 0 and not r["probesFailed"]:
        r["state"] = "FAIL" if known else "ok"
    else:
        largest, r["differences"] = differences(png, ref)
        if known and code == 1 and not r["probesFailed"] and largest <= 1:
            r.update(state="known", differences=known)
    return r


def main(argv):
    ap = argparse.ArgumentParser(prog="android_smoke.py")
    ap.add_argument("--build", type=Path)
    ap.add_argument("--shader-dir", type=Path)
    ap.add_argument("--out", type=Path)
    ap.add_argument("--list-assets", action="store_true", help="print the files and folders the cases read, then end")
    ap.add_argument("--app-model", action="store_true", help="print the model of the viewer's APK, then end")
    o = ap.parse_args(argv)
    if o.list_assets:
        print("\n".join([*(p.relative_to(REPO).as_posix() for p in pushed(select())),
                         f"{APP_MODEL}/glTF-Binary", f"{APP_MODEL}/LICENSE.md"]))
        return 0
    if o.app_model:
        print(f"{APP_MODEL}/glTF-Binary/{APP_MODEL.rsplit('/', 1)[1]}.glb")
        return 0
    if not (o.build and o.shader_dir and o.out):
        ap.error("--build, --shader-dir and --out are needed")
    build, shader_dir, out = (p.resolve() for p in (o.build, o.shader_dir, o.out))
    cases = select()
    results = []
    try:
        device = android_run.Device(android_run.find_adb())
        for p in (shader_dir, *pushed(cases)):
            device.push(p)
        for phase, case, ref in cases:
            (out / phase).mkdir(parents=True, exist_ok=True)
            r = run_case(device, build, shader_dir, out, phase, case, ref)
            results.append(r)
            flip = (r.get("compare") or {}).get("flipMean")
            print(f"{r['state']:5} {phase} {r['name']}: headless {r['headless']}, FLIP {flip} "
                  f"(limit {r.get('threshold')}), {len(r.get('probesFailed', []))} probes failed, {r['seconds']} s"
                  + "".join(f"\n     {r[k]}" for k in ("error", "differences") if k in r), flush=True)
    except android_run.RunError as e:
        print(f"android_smoke: {e}", file=sys.stderr)
        return 2
    finally:
        out.mkdir(parents=True, exist_ok=True)
        (out / "results.json").write_text(json.dumps(results, indent=1) + "\n", encoding="utf-8")
    count = {s: sum(r["state"] == s for r in results) for s in ("ok", "known", "FAIL")}
    print(f"{len(cases)} cases on {sorted({str(r['adapter']) for r in results})}: {count['ok']} within their thresholds, "
          f"{count['known']} over it for a known reason, {count['FAIL']} failed; ok and known are also equal with Vulkan 1.1")
    return 0 if count["ok"] + count["known"] == len(cases) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
