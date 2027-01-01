"""F9 fixture (plan F9 Task 9) under tests/assets/f09/.

Usage:
    python scripts/make_f09_assets.py            # (re)writes every fixture
    python scripts/make_f09_assets.py --check    # exit 1 if a committed fixture differs from what this writes

Layout:
    camera_path.gltf      Sponza (its document, buffers and images by relative URI into ../glTF-Sample-Assets/Models/Sponza/glTF/)
                          with a sun and glTF camera 0, which walks down the atrium: 4.8 m and 48 degrees to the left in 2 s,
                          both at a constant rate (LINEAR keys). scripts/upscaler_check.py compares the frame at 63 / 60 s, in the
                          middle of the walk: from frame to frame the camera moves by 4 cm and the image by about 5 pixels at 720
                          lines. Nothing else moves.
Values are rounded to six decimals, so the bytes do not depend on the machine. Stdlib only.
"""
from __future__ import annotations

import argparse
import base64
import json
import math
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "tests" / "assets" / "f09"
SPONZA = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models" / "Sponza" / "glTF" / "Sponza.gltf"
SPONZA_URI = "../glTF-Sample-Assets/Models/Sponza/glTF/"
SECONDS = 2.0
WALK = ((-8.0, 1.7, 0.6), (-3.2, 1.7, 0.6))  # the camera, in metres
YAW = (-114.0, -66.0)                        # degrees about +Y; -90 looks along +X, down the atrium


def turn_y(degrees: float) -> list[float]:
    half = math.radians(degrees) / 2
    return [0.0, round(math.sin(half), 6), 0.0, round(math.cos(half), 6)]


def camera_path() -> bytes:
    doc = json.loads(SPONZA.read_text(encoding="utf-8"))
    if "animations" in doc or "cameras" in doc or "extensions" in doc or len(doc["buffers"]) != 1:
        raise ValueError("Sponza layout changed")
    doc["asset"] = {"version": "2.0", "generator": "scripts/make_f09_assets.py",
                    "copyright": "Sponza: " + doc["asset"].get("copyright", "Crytek / McGuire / glTF-Sample-Assets")}
    for item in doc["buffers"] + doc["images"]:
        item["uri"] = SPONZA_URI + item["uri"]

    keys = [0.0, SECONDS]
    data = struct.pack("<2f6f8f", *keys, *WALK[0], *WALK[1], *turn_y(YAW[0]), *turn_y(YAW[1]))
    doc["buffers"].append({"byteLength": len(data),
                           "uri": "data:application/octet-stream;base64," + base64.b64encode(data).decode()})
    accessors = []
    for offset, length, kind in ((0, 8, "SCALAR"), (8, 24, "VEC3"), (32, 32, "VEC4")):
        doc["bufferViews"].append({"buffer": 1, "byteOffset": offset, "byteLength": length})
        accessors.append(len(doc["accessors"]))
        doc["accessors"].append({"bufferView": len(doc["bufferViews"]) - 1, "componentType": 5126, "count": 2, "type": kind})
    doc["accessors"][accessors[0]] |= {"min": [keys[0]], "max": [keys[1]]}

    sun = len(doc["nodes"])
    camera = sun + 1
    tilt = math.radians(-75.0) / 2  # -Z about +X: down, 15 degrees off the vertical
    doc["nodes"] += [{"name": "sun", "rotation": [round(math.sin(tilt), 6), 0.0, 0.0, round(math.cos(tilt), 6)],
                      "extensions": {"KHR_lights_punctual": {"light": 0}}},
                     {"name": "camera", "camera": 0, "translation": list(WALK[0]), "rotation": turn_y(YAW[0])}]
    doc["scenes"][0]["nodes"] += [sun, camera]
    doc["extensionsUsed"] = [*doc.get("extensionsUsed", []), "KHR_lights_punctual"]
    doc["extensions"] = {"KHR_lights_punctual": {"lights": [
        {"name": "sun", "type": "directional", "color": [1.0, 1.0, 1.0], "intensity": 3.0}]}}
    doc["cameras"] = [{"name": "walk", "type": "perspective", "perspective": {"yfov": 1.0, "znear": 0.1, "zfar": 100.0}}]
    doc["animations"] = [{"name": "walk", "samplers": [{"input": accessors[0], "output": accessors[1]},
                                                       {"input": accessors[0], "output": accessors[2]}],
                          "channels": [{"sampler": 0, "target": {"node": camera, "path": "translation"}},
                                       {"sampler": 1, "target": {"node": camera, "path": "rotation"}}]}]
    return (json.dumps(doc, separators=(",", ":"), ensure_ascii=False) + "\n").encode("utf-8")


def fixtures() -> dict[str, bytes]:
    return {"camera_path.gltf": camera_path()}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if a committed fixture is stale or missing")
    args = ap.parse_args(argv)
    files = fixtures()
    if args.check:
        stale = [name for name, data in files.items() if not (OUT / name).is_file() or (OUT / name).read_bytes() != data]
        if stale:
            print("make_f09_assets: stale or missing: " + ", ".join(stale) + " (run python scripts/make_f09_assets.py)", file=sys.stderr)
            return 1
        print(f"make_f09_assets: {len(files)} fixtures up to date")
        return 0
    OUT.mkdir(parents=True, exist_ok=True)
    for name, data in files.items():
        (OUT / name).write_bytes(data)
    print(f"make_f09_assets: wrote {len(files)} files under {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
