#!/usr/bin/env python3
"""Temporary (plan F12 Task 8): causes of golden differences on lavapipe. Renders cases with a changed environment or cvar and
writes the mean FLIP, or the render itself (difference to the reference, lzma, base64 in annotations). Removed again."""
import base64
import json
import lzma
import os
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts"))
import run_golden as rg  # noqa: E402

BUILD = REPO / "build" / "linux-clang"
HEADLESS, GOLDEN = rg.find_exe(BUILD, "apps/headless", "headless", "Debug"), rg.find_exe(BUILD, "tools/golden", "golden", "Debug")
OUT = REPO / "golden-out"
OUT.mkdir(exist_ok=True)


def case_of(key):
    phase, _, name = key.partition(":")
    path = rg.manifest_path(rg.GOLDEN_DIR, phase)
    case = next(c for c in rg.load_manifest(path)["cases"] if c["name"] == name)
    if phase in rg.PINNED_PHASES:
        case["cvars"] = rg.load_pins(rg.PINS_FILE, added=True) + case.get("cvars", [])
    return case, (path.parent / case["ref"]).resolve()


def render(key, cvars=(), env=()):
    case, ref = case_of(key)
    png = OUT / f"{case['name']}.{len(list(OUT.iterdir()))}.png"
    cmd = rg.headless_command(HEADLESS, {**case, "cvars": case.get("cvars", []) + list(cvars)}, png)
    p = subprocess.run(cmd, env={**os.environ, **dict(e.split("=", 1) for e in env)}, capture_output=True, text=True)
    if p.returncode:
        print(p.stdout[-2000:], p.stderr[-2000:])
    return png, ref


def flip(png, ref):
    r = OUT / "r.json"
    r.unlink(missing_ok=True)
    subprocess.run([str(GOLDEN), "compare", "--test", str(png), "--ref", str(ref), "--out-diff", str(OUT / "d.png"), "--json", str(r)],
                   stdout=subprocess.DEVNULL)
    return json.loads(r.read_text())["flipMean"] if r.is_file() else None


if sys.argv[1] == "numbers":  # numbers <key>... -- <variant>...; a variant is NAME=value (environment) or r.X=value (cvar), or base
    keys, variants = sys.argv[2:sys.argv.index("--")], sys.argv[sys.argv.index("--") + 1:]
    lines = []
    for key in keys:
        for v in variants:
            parts = [] if v == "base" else v.split("+")
            png, ref = render(key, [x for x in parts if x.startswith("r.")], [x for x in parts if not x.startswith("r.")])
            lines.append(f"{key} {v}: {flip(png, ref)} {(rg.file_sha256(png) or '-')[:12]}")
            print(lines[-1], flush=True)
    print("::notice title=experiment numbers::" + "%0A".join(lines))
else:  # image <planes> <key> [cvar...]
    planes = ["RGB".index(p) for p in sys.argv.pop(2)]
    png, ref = render(sys.argv[2], sys.argv[3:])
    (_, _, a), (_, _, b) = rg.decode_png(png.read_bytes()), rg.decode_png(ref.read_bytes())
    data = base64.b64encode(lzma.compress(b"".join(bytes((x - y) & 255 for x, y in zip(a[c::4], b[c::4])) for c in planes),
                                          preset=9)).decode()
    parts = [data[i:i + 3900] for i in range(0, len(data), 3900)]
    print(len(data), len(parts), flush=True)
    for i, part in enumerate(parts[:30]):
        kind = ("notice", "warning", "error")[i // 10]
        print(f"::{kind} title=image {' '.join(sys.argv[2:])} {i + 1} of {len(parts)}::{part}", flush=True)
