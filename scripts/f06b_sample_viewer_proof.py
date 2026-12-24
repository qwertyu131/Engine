"""Proof that Sample-Viewer 1.2.0 differs from the KHR_gaussian_splatting README only as listed (plan F6b Task 3, "Sanity
rule"; Task 6 Step 5): f06b_splat_model.py in its Sample-Viewer mode against 1.2.0 renders with a colour background.

Usage (from the repository root; the renders need the installed Firefox, they are not committed):
    node tools/refgen/render.mjs --renderer 1.2.0 --background 0.25,0.5,0.75 --out build/f06b_sv_color --models
        Blending,Depths,RotationsX,RotationsY,RotationsZ,Scales,ScaledScales,ShGrid,MixedDegrees,Animated,MeshInSplats
    python scripts/f06b_sample_viewer_proof.py --refs build/f06b_sv_color --out build/f06b_sv_proof
        --golden build/win-msvc/tools/golden/Debug/golden.exe [--log tests/golden/f06b/sample_viewer_proof.txt]

Limits: mean FLIP <= 0.02 for each of the ten files without a mesh. MeshInSplats also shows a mesh, which the model does
not draw, so its FLIP is printed and not limited; instead no channel may differ by more than 5 / 255 outside the rectangle
of the mesh on the image. (SplatsInMesh is not needed: it passes its own sanity gate.)
Exit codes: 0 within the limits, 1 not, 2 usage / IO error or the wrong kind of reference. Stdlib only.
"""
from __future__ import annotations

import argparse
import importlib.util
import json
import math
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]


def _load(name: str):
    spec = importlib.util.spec_from_file_location(name, REPO / "scripts" / f"{name}.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod  # dataclasses need the module registered
    spec.loader.exec_module(mod)
    return mod


model = _load("f06b_splat_model")
decode_png = _load("run_golden").decode_png

SPLAT_ONLY = ("Blending", "Depths", "RotationsX", "RotationsY", "RotationsZ", "Scales", "ScaledScales", "ShGrid",
              "MixedDegrees", "Animated")
MESH_CASE = "MeshInSplats"
SIZE = model.GOLDEN_SIZE
FLIP_LIMIT = 0.02
OUTSIDE_LIMIT = 5


def box_rectangle(camera, size: int, lo, hi) -> tuple[int, int, int, int]:
    """(x0, y0, x1, y1), inclusive: the pixels of the box [lo, hi] on a size x size image, with one pixel of margin for
    the multisampled edge."""
    view, f = camera.view(), size / 2 / math.tan(camera.yfov / 2)
    xs, ys = [], []
    for i in range(8):
        v = model.transform(view, tuple((hi if i >> k & 1 else lo)[k] for k in range(3)))
        xs.append(size / 2 - f * v[0] / v[2])
        ys.append(size / 2 + f * v[1] / v[2])
    return (max(math.floor(min(xs)) - 1, 0), max(math.floor(min(ys)) - 1, 0),
            min(math.floor(max(xs)) + 1, size - 1), min(math.floor(max(ys)) + 1, size - 1))


def max_difference(a: bytes, b: bytes, width: int, skip: tuple[int, int, int, int] | None = None) -> int:
    """The largest channel difference of two RGBA8 images, without the pixels of the rectangle `skip`."""
    worst = 0
    for i, (p, q) in enumerate(zip(a, b)):
        if abs(p - q) > worst:
            y, x = divmod(i // 4, width)
            if not (skip and skip[0] <= x <= skip[2] and skip[1] <= y <= skip[3]):
                worst = abs(p - q)
    return worst


def verdict(flips: dict[str, float], outside: int) -> list[str]:
    """What is over a limit or missing."""
    out = []
    for name in SPLAT_ONLY:
        if name not in flips:
            out.append(f"{name}: not compared")
        elif not flips[name] <= FLIP_LIMIT:
            out.append(f"{name}: FLIP {flips[name]:.4f} > {FLIP_LIMIT}")
    if outside > OUTSIDE_LIMIT:
        out.append(f"{MESH_CASE}: {outside} / 255 outside the mesh > {OUTSIDE_LIMIT}")
    return out


def references_problem(refs: Path) -> str | None:
    """Why `refs` holds no Sample-Viewer 1.2.0 renders on the model's background, or None."""
    try:
        s = json.loads((refs / "settings.json").read_text(encoding="utf-8"))
        version, settings = s["renderer"]["version"], s["settings"]
        if version != "1.2.0":
            return f"rendered by {version}, not 1.2.0"
        if settings["renderEnvironmentMap"] or tuple(settings["clearColor"][:3]) != model.DEFAULT_BACKGROUND:
            return "not rendered with --background " + ",".join(map(str, model.DEFAULT_BACKGROUND))
    except (OSError, ValueError, KeyError, TypeError) as e:
        return f"settings.json: {e!r}"
    return None


def render_case(name: str) -> bytes:
    return b"".join(model.render(model.Gltf(model.find_case(name)), SIZE, SIZE, sample_viewer=True))


def rows(pixels: bytes) -> list[bytes]:
    return [pixels[y * SIZE * 4:(y + 1) * SIZE * 4] for y in range(SIZE)]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--refs", type=Path, required=True)
    ap.add_argument("--golden", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--log", type=Path)
    args = ap.parse_args(argv)
    problem = references_problem(args.refs)
    if problem:
        print(f"f06b_sample_viewer_proof: {args.refs}: {problem}", file=sys.stderr)
        return 2
    names = [*SPLAT_ONLY, MESH_CASE]
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    try:
        with ProcessPoolExecutor(max_workers=8) as pool:
            images = dict(zip(names, pool.map(render_case, names)))
        refs = {}
        for name in names:
            w, h, refs[name] = decode_png((args.refs / f"{name}.png").read_bytes())
            if (w, h) != (SIZE, SIZE):
                raise ValueError(f"{name}.png is {w}x{h}, not {SIZE}x{SIZE}")
            (out / f"{name}.model.png").write_bytes(model.png(rows(images[name])))
            (out / f"{name}.ref.png").write_bytes(model.png(rows(refs[name])))  # RGBA: golden wants equal channel counts
        manifest = out / "manifest.json"
        manifest.write_text(json.dumps({"phase": "f06b-sample-viewer-proof", "cases": [
            {"name": n, "test": f"{n}.model.png", "ref": f"{n}.ref.png", "thresholdFlip": FLIP_LIMIT if n != MESH_CASE else 1.0}
            for n in names]}, indent=1), encoding="utf-8")
        (out / "results.json").unlink(missing_ok=True)
        subprocess.run([str(args.golden.resolve()), "batch", "--manifest", str(manifest), "--out", str(out)],
                       stdout=subprocess.DEVNULL)
        results = json.loads((out / "results.json").read_text(encoding="utf-8"))["cases"]
        flips = {c["name"]: c["flipMean"] for c in results if c["flipMean"] is not None}
    except (OSError, ValueError, KeyError) as e:
        print(f"f06b_sample_viewer_proof: {e}", file=sys.stderr)
        return 2
    (lo, hi, _), = {c[0]: c for c in model.SCENE_CASES}[MESH_CASE][3]
    mesh = box_rectangle(model.scene_camera(model.Gltf(model.find_case(MESH_CASE)), 1.0), SIZE, lo, hi)
    outside = max_difference(images[MESH_CASE], refs[MESH_CASE], SIZE, mesh)
    settings = json.loads((args.refs / "settings.json").read_text(encoding="utf-8"))
    lines = ["scripts/f06b_sample_viewer_proof.py: f06b_splat_model.py --sample-viewer against renders of "
             f"@khronosgroup/gltf-viewer {settings['renderer']['version']} ({settings['browser']['version']}),",
             f"background {', '.join(map(str, model.DEFAULT_BACKGROUND))}, {SIZE} x {SIZE}. Limit: mean FLIP {FLIP_LIMIT}.", ""]
    for name in SPLAT_ONLY:
        lines.append(f"{name:<13} FLIP {flips.get(name, math.nan):.4f}, largest channel difference "
                     f"{max_difference(images[name], refs[name], SIZE)} / 255")
    lines += [f"{MESH_CASE:<13} FLIP {flips.get(MESH_CASE, math.nan):.4f} (no limit: the model draws no mesh); outside the "
              f"mesh rectangle x {mesh[0]}..{mesh[2]}, y {mesh[1]}..{mesh[3]} the largest channel difference is {outside} / 255 "
              f"(limit {OUTSIDE_LIMIT})", ""]
    problems = verdict(flips, outside)
    text = "\n".join([*lines, *(f"FAIL {p}" for p in problems), *([] if problems else ["PASS"])]) + "\n"
    print(text, end="")
    if args.log:
        args.log.write_text(text, encoding="utf-8", newline="\n")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
