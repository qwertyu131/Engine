#!/usr/bin/env python3
"""TEMPORARY (plan F12 Task 12): renders of f08 sg.<n>.vulkan with one freedom of the drivers taken out at a time.

    probe.py --build-dir <dir> --out-dir <dir> --write      renders the inputs on this adapter into scripts/ci/sg0probe/in
    probe.py --build-dir <dir> --out-dir <dir>              renders here and compares with them (annotations)
"""
import argparse, base64, collections, json, os, sys, zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import golden_lavapipe as lavapipe
import golden_anisotropy as ga

rg = lavapipe.run_golden
VARIANTS = {  # name: environment
    "base": {}, "srgb": {"ENG_PROBE_SRGB": "exact"}, "hdr32": {"ENG_PROBE_HDR32": "1"},
    "both": {"ENG_PROBE_SRGB": "exact", "ENG_PROBE_HDR32": "1"},
    "both-lod0": {"ENG_PROBE_SRGB": "exact", "ENG_PROBE_HDR32": "1", "ENG_PROBE_MAXLOD": "0"},
    "mesa": {"ENG_PROBE_SRGB": "mesa"}, "mesa-hdr32": {"ENG_PROBE_SRGB": "mesa", "ENG_PROBE_HDR32": "1"},
}
ALL = {"ENG_PROBE_SRGB": "exact", "ENG_PROBE_UNORM": "1", "ENG_PROBE_HDR32": "1"}
VARIANTS |= {"all32": ALL, "all32-lod0": {**ALL, "ENG_PROBE_MAXLOD": "0"}, "maxlod2": {"ENG_PROBE_MAXLOD": "2"}}
# lavapipe variant, its flags of Mesa, the RTX variant it is compared with
PAIRS = [("base", "no_aos_sampling", "base"), ("base", "no_quad_lod", "base"), ("base", "rho_approx", "base"), ("all32", "", "all32"),
         ("all32", "no_quad_lod", "all32"), ("all32-lod0", "", "all32-lod0"), ("both-lod0", "no_aos_sampling", "both-lod0"),
         ("maxlod2", "", "base")]
CASES = ["sg.0"]


def sweep_case():
    return {"name": "sweep", "backend": "vulkan", "scene": str(HERE / "sweep.gltf"), "width": 256, "height": 256, "pngChannels": 3,
            "gltfCamera": 0, "cvars": ["r.TAA.Enable=0", "r.Bloom.Quality=0", "r.ScreenPercentage=100", "r.AO.Mode=Material",
                                       "r.Tonemap=None", "r.Texture.MaxAnisotropy=1"]}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--only")
    a = ap.parse_args()
    out = Path(a.out_dir).resolve()
    out.mkdir(parents=True, exist_ok=True)
    headless = rg.find_exe(Path(a.build_dir), "apps/headless", "headless", "Debug")
    golden = rg.find_exe(Path(a.build_dir), "tools/golden", "golden", "Debug")
    ins = HERE / "in"
    ins.mkdir(exist_ok=True)

    def render(case, png, env):
        old = dict(os.environ)
        os.environ.update(env)
        try:
            r = rg.render_case(headless, case, png)
        finally:
            os.environ.clear()
            os.environ.update(old)
        if r.failure:
            print("\n".join(lavapipe.annotations("error", "probe", [f"{png.name}: {r.failure}: {r.stderr[-600:]}"])))
            sys.exit(1)

    cases = {n: ga.load_case(f"f08:{n}.vulkan") for n in CASES}
    for c in cases.values():
        c["cvars"] = c["cvars"] + ["r.Texture.MaxAnisotropy=1"]
    if a.write:
        render(sweep_case(), ins / "sweep.png", {})
        for n, c in cases.items():
            for v, env in VARIANTS.items():
                if not a.only or a.only in f"{n}.{v}":
                    render(c, ins / f"{n}.{v}.png", env)
        return
    render(sweep_case(), out / "sweep.png", {})
    (w, h, x), (_, _, y) = (rg.decode_png(p.read_bytes()) for p in (out / "sweep.png", ins / "sweep.png"))
    centre = [((r * 16 + 8) * w + c * 16 + 8) * 4 for r in range(16) for c in range(16)]
    lines = ["sweep, texel: here - inputs: " + " ".join(f"{s}:{x[p] - y[p]:+d}" for s, p in enumerate(centre) if x[p] != y[p]),
             "sweep, the values here: " + base64.b64encode(bytes(x[p] for p in centre)).decode()]
    rendered, masks = {}, []
    for n, c in cases.items():
        for v, extra, ref in PAIRS:
            if not (ins / f"{n}.{ref}.png").is_file():
                continue
            key = f"{n}.{v}{'.' + extra if extra else ''}"
            png = out / f"{key}.png"
            if key not in rendered:
                render(c, png, {**VARIANTS[v], **({"GALLIVM_PERF": extra} if extra else {})})
                rendered[key] = 1
            rp = ins / f"{n}.{ref}.png"
            (w, h, x), (_, _, y) = (rg.decode_png(p.read_bytes()) for p in (png, rp))
            step = collections.Counter()
            big = collections.Counter()
            mask = bytearray(w * h)
            for p in range(0, len(x), 4):
                if x[p:p + 4] == y[p:p + 4]:
                    step["equal"] += 1
                    continue
                d = [x[p + k] - y[p + k] for k in range(3)]
                m = max(map(abs, d))
                if m == 1:
                    step["one"] += 1
                    for k in range(3):
                        if d[k]:
                            step["RGB"[k] + ("+" if d[k] > 0 else "-")] += 1
                else:
                    mask[p // 4] = min(255, m)
                for limit in (2, 8, 16, 64):
                    big[limit] += m > limit
            f, rest = (lavapipe.mean_flip(golden, png, rp, ignore_one_step=i) for i in (False, True))
            lines.append(f"{key} against RTX {ref}: FLIP {f:.5f}, {rest:.5f} without one-step; equal {step['equal']}, one step "
                         f"{step['one']} ({' '.join(f'{k}{step[k]}' for k in ('R+', 'R-', 'G+', 'G-', 'B+', 'B-'))}), over 2: {big[2]}, "
                         f"over 8: {big[8]}, over 16: {big[16]}, over 64: {big[64]}")
            if n == "sg.0" and key in ("sg.0.all32", "sg.0.all32-lod0"):
                masks.append((key, base64.b64encode(zlib.compress(bytes(min(9, m) for m in mask), 9)).decode()))
    print("\n".join(lavapipe.annotations("notice", "probe", lines)))
    for kind, (key, text) in zip(("warning", "error", "notice"), masks):
        parts = [text[i:i + 3400] for i in range(0, len(text), 3400)]
        for i, part in enumerate(parts[:9]):
            print(f"::{kind} title=mask {key} {i + 1}/{len(parts)}::{part}")


main()
