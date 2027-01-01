#!/usr/bin/env python3
"""One measurement of plan F11 Task 10: frames over their limit in OpenGL ES, next to the emulator's Vulkan. Goes with the next commit."""
import base64
import json
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(REPO / "scripts"), str(REPO / "scripts" / "ci")]
import android_app  # noqa: E402
import android_golden as ag  # noqa: E402
import android_run  # noqa: E402
import run_golden as rg  # noqa: E402

build, shaders, out = REPO / "build/android-vulkan-x64", REPO / "build/shaders-packs", REPO / "twins"
headless, golden = build / "apps/headless/Debug/headless", build / "tools/golden/Debug/golden"
pins = rg.load_pins(rg.PINS_FILE, added=True)
frames = []
for phase, names in {"f05": ["sg.all.3.d3d11", "ini.shadow_low.d3d11", "sg.TextureQuality0.d3d11"], "f08": ["sg.0.d3d11"]}.items():
    manifest = rg.manifest_path(rg.GOLDEN_DIR, phase)
    cases = {c["name"]: c for c in rg.load_manifest(manifest)["cases"]}
    for n in names:
        if n not in cases:
            n = n.replace("d3d11", "vulkan")
        c = cases[n]
        cv = (pins if phase in rg.PINNED_PHASES else []) + c.get("cvars", [])
        frames.append((n.rsplit(".", 1)[0], {**c, "cvars": cv}, (manifest.parent / c["ref"]).resolve()))
name, case, ref = frames[0]
frames.append((name + ".af1", {**case, "cvars": case["cvars"] + ["r.Texture.MaxAnisotropy=1"]}, None))
device = android_run.Device(android_run.find_adb())
device.push(shaders)
device.push(REPO / "tests/golden")
for f in ag.inputs([c for _, c, _ in frames]):
    device.push(f)


def flip(a, b):
    result = out / "r.json"
    device.run(golden, ["compare", "--test", str(a), "--ref", str(b), "--out-diff", str(out / "d.png"), "--json", str(result)],
               push=[a], pull=[result])
    return f"{json.loads(result.read_text())['flipMean']:.5f}" if result.is_file() else None


lines, out_lines = [], []
out.mkdir(exist_ok=True)
for name, case, ref in frames:
    png = {}
    for backend in ("vulkan", "gles"):
        png[backend] = out / f"{name}.{backend}.png"
        code, log = device.run(headless, rg.headless_command(headless, {**case, "backend": backend}, png[backend])[1:] +
                               ["--shader-dir", str(shaders), "--asset-dir", str(REPO / "tests/assets")], pull=[png[backend]], timeout=900)
        if code or not png[backend].is_file():
            lines.append(f"{name} {backend}: exit {code} {log[-300:]}")
            continue
        w, h, px = rg.read_rgba(png[backend])
        at = lambda x, y: tuple(px[(y * w + x) * 4:(y * w + x) * 4 + 3])  # noqa: E731
        lines.append(f"{name} {backend}: against the reference {flip(png[backend], ref) if ref else '-'}, (19, 283) {at(19, 283)}, "
                     f"(383, 131) {at(383, 131)}")
        if name.startswith("sg.all.3"):
            grid = b"".join(bytes(at(x, y)) for y in range(4, h, 18) for x in range(4, w, 18))
            out_lines.append(f"{name} {backend} {base64.b64encode(grid).decode()}")
    if all(p.is_file() for p in png.values()):
        lines.append(f"{name}: gles against vulkan {flip(png['gles'], png['vulkan'])}")
android_app.annotate("notice", "twins", "\n".join(lines))
for text in out_lines:
    for i in range(0, len(text), 3000):
        android_app.annotate("notice", f"twins picture {i // 3000}", text[i:i + 3000])
