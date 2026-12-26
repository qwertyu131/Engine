#!/usr/bin/env python3
"""Measurement of the conventions of EXT_lights_image_based (plan F8, Task 9, Step 1).

The extension stores nine spherical harmonics coefficients per colour next to the prefiltered cube they belong to.
The texts do not say how a texel of that cube becomes radiance, or which constants are part of the coefficients. This
script computes the coefficients from the cube of the Khronos sample EnvironmentTest under each candidate and prints
the relative error against the file. Nothing here is fitted.

  plan grid       the combinations the plan lists; the acceptance rule applies to these only
  outside grid    combinations that were added after the plan grid had failed. They were chosen with the data in
                  view, so a small error is a hint and not a proof

Exit code 0 when exactly one combination of the plan grid passes the rule, 1 when none does.

usage: python scripts/f08_ibl_model.py [model.gltf]
"""
from __future__ import annotations

import json
import math
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_golden import decode_png  # noqa: E402

MODEL = ROOT / "tests/assets/glTF-Sample-Assets/Models/EnvironmentTest/glTF-IBL/EnvironmentTest.gltf"
MAX_ERROR = 0.05
MARGIN = 4.0

# Real spherical harmonics up to band 2 in the order l00, l1-1, l10, l11, l2-2, l2-1, l20, l21, l22.
K = [math.sqrt(1 / (4 * math.pi))] + [math.sqrt(3 / (4 * math.pi))] * 3 + [
    math.sqrt(15 / (4 * math.pi)), math.sqrt(15 / (4 * math.pi)), math.sqrt(5 / (16 * math.pi)),
    math.sqrt(15 / (4 * math.pi)), math.sqrt(15 / (16 * math.pi))]
# Cosine lobe per band: radiance coefficients times A are irradiance coefficients.
A = [math.pi] + [2 * math.pi / 3] * 3 + [math.pi / 4] * 5


def basis(x: float, y: float, z: float) -> list[float]:
    p = (1.0, y, z, x, x * y, y * z, 3 * z * z - 1, x * z, x * x - y * y)
    return [k * v for k, v in zip(K, p)]


def direction(face: int, s: float, t: float) -> tuple[float, float, float]:
    """Direction of a texel; s runs right and t runs down, faces +X -X +Y -Y +Z -Z (the usual cube layout)."""
    return [(1, -t, -s), (-1, -t, s), (s, 1, t), (s, -1, -t), (s, -t, 1), (-s, -t, -1)][face]


def linear(v: float) -> float:
    return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4


def project(faces: list[tuple[int, int, bytes]], decode, mirror: str) -> list[list[float]]:
    """Radiance coefficients of a cube; the solid angle of a texel is that of its centre."""
    size = faces[0][0]
    out = [[0.0] * 3 for _ in range(9)]
    for face, (_, _, px) in enumerate(faces):
        memo: dict[tuple[int, int], float] = {}
        for y in range(size):
            t = 2 * (y + 0.5) / size - 1
            for x in range(size):
                s = 2 * (x + 0.5) / size - 1
                weight = 4 / (size * size) / (1 + s * s + t * t) ** 1.5
                d = direction(face, -s if mirror == "horizontal" else s, -t if mirror == "vertical" else t)
                n = math.sqrt(1 + s * s + t * t)
                b = basis(d[0] / n, d[1] / n, d[2] / n)
                o = (y * size + x) * 4
                a = max(px[o + 3], 1)
                for k in range(3):
                    key = (px[o + k], a)
                    v = memo.get(key)
                    if v is None:
                        v = memo[key] = decode(px[o + k] / 255, a / 255)
                    v *= weight
                    for i in range(9):
                        out[i][k] += v * b[i]
    return out


def relative_error(model: list[list[float]], target: list[list[float]]) -> float:
    num = sum((m - t) ** 2 for a, b in zip(model, target) for m, t in zip(a, b))
    return math.sqrt(num / sum(t * t for row in target for t in row))


def scaled(coefficients: list[list[float]], factors: list[float]) -> list[list[float]]:
    return [[f * v for v in row] for f, row in zip(factors, coefficients)]


def load(path: Path) -> tuple[list[list[tuple[int, int, bytes]]], list[list[float]], set[str]]:
    doc = json.loads(path.read_text(encoding="utf-8"))
    light = doc["extensions"]["EXT_lights_image_based"]["lights"][0]
    buffers = [(path.parent / b["uri"]).read_bytes() for b in doc["buffers"]]
    chunks: set[str] = set()

    def image(index: int) -> tuple[int, int, bytes]:
        view = doc["bufferViews"][doc["images"][index]["bufferView"]]
        start = view.get("byteOffset", 0)
        data = buffers[view["buffer"]][start:start + view["byteLength"]]
        pos = 8
        while pos + 8 <= len(data):
            n, kind = struct.unpack(">I4s", data[pos:pos + 8])
            chunks.add(kind.decode("ascii"))
            pos += 12 + n
        return decode_png(data)
    return [[image(i) for i in mip] for mip in light["specularImages"]], light["irradianceCoefficients"], chunks


def main(argv: list[str]) -> int:
    mips, target, chunks = load(Path(argv[1]) if len(argv) > 1 else MODEL)
    print("sizes", [m[0][0] for m in mips], "PNG chunks", sorted(chunks))
    irradiance = A
    over_pi = [a / math.pi for a in A]

    decodes = {"rgb / a": lambda c, a: c / a, "linear(rgb) / a": lambda c, a: linear(c) / a}
    rows = []
    for name, fn in decodes.items():
        for mirror in ("none", "horizontal", "vertical"):
            radiance = project(mips[0], fn, mirror)
            for scale, factors in (("E", irradiance), ("E/pi", over_pi)):
                rows.append((relative_error(scaled(radiance, factors), target), name, mirror, scale))
    rows.sort()
    print("\nplan grid, mip 0 (relative error, decode, mirror, scale)")
    for r in rows:
        print("  %.4f  %-16s %-10s %s" % r)
    passed = rows[0][0] <= MAX_ERROR and rows[1][0] >= MARGIN * rows[0][0]
    print("rule: best <= %.2f and next >= %.0f x best: %s" % (MAX_ERROR, MARGIN, "PASS" if passed else "FAIL"))

    print("\noutside grid, chosen after the plan grid was seen; coefficients = f * K * A * radiance, mirror vertical")
    more = {"linear(rgb) / a": decodes["linear(rgb) / a"],
            "linear(linear(rgb) / a)": lambda c, a: linear(linear(c) / a),
            "linear(linear(rgb)) / linear(a)": lambda c, a: linear(linear(c)) / linear(a)}
    for name, fn in more.items():
        for mip in (0, 1, 2):
            radiance = project(mips[mip], fn, "vertical")
            for f in (1.0, 2.0):
                model = scaled(radiance, [f * k * a for k, a in zip(K, A)])
                print("  %.4f  %-32s mip %d  f = %g" % (relative_error(model, target), name, mip, f))
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
