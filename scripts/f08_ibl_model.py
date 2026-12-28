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

--probes prints the probes of the goldens ibl.asset.EnvironmentTest.* (tests/golden/f08/cases.json): what the camera of
the sample must see when the light is read by the rule the plan owner chose (plan, Task 9 Step 1, answer A), computed here
from the file alone. The pixels are the ones where the model itself is smooth.

usage: python scripts/f08_ibl_model.py [model.gltf]
       python scripts/f08_ibl_model.py --probes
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


class Cube:
    """The specular cube as answer A reads it: linear(rgb) / a, every face image upside down."""

    def __init__(self, mips: list[list[tuple[int, int, bytes]]]) -> None:
        self.mips = mips

    def texel(self, mip: int, face: int, x: int, y: int) -> list[float]:
        size, _, px = self.mips[mip][face]
        x, y = min(max(x, 0), size - 1), min(max(y, 0), size - 1)  # no filtering over an edge
        o = ((size - 1 - y) * size + x) * 4
        return [linear(px[o + k] / 255) * 255 / max(px[o + 3], 1) for k in range(3)]

    def level(self, mip: int, d: list[float]) -> list[float]:
        axis = max(range(3), key=lambda i: abs(d[i]))
        face = 2 * axis + (d[axis] < 0)
        m = abs(d[axis])
        s, t = next((s, t) for s, t in [[(-d[2], -d[1]), (d[2], -d[1]), (d[0], d[2]), (d[0], -d[2]), (d[0], -d[1]),
                                         (-d[0], -d[1])][face]])
        size = self.mips[mip][0][0]
        u, v = (s / m + 1) / 2 * size - 0.5, (t / m + 1) / 2 * size - 0.5
        x, y = math.floor(u), math.floor(v)
        fx, fy = u - x, v - y
        c = [self.texel(mip, face, x + i, y + j) for j in (0, 1) for i in (0, 1)]
        return [(c[0][k] * (1 - fx) + c[1][k] * fx) * (1 - fy) + (c[2][k] * (1 - fx) + c[3][k] * fx) * fy for k in range(3)]

    def sample(self, d: list[float], roughness: float) -> list[float]:
        lod = roughness * (len(self.mips) - 1)
        a = min(int(lod), len(self.mips) - 1)
        b = min(a + 1, len(self.mips) - 1)
        return [p + (q - p) * (lod - a) for p, q in zip(self.level(a, d), self.level(b, d))]


def rotated(q: list[float], v: list[float]) -> list[float]:
    x, y, z, w = q
    t = [2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])]
    return [v[0] + w * t[0] + y * t[2] - z * t[1], v[1] + w * t[1] + z * t[0] - x * t[2], v[2] + w * t[2] + x * t[1] - y * t[0]]


def lookup(q: list[float], d: list[float]) -> list[float]:
    """Where a world direction meets the cube: turned by the light's rotation, then z negated, because the frame of a cube
    map is left-handed and that of glTF right-handed (plan F8 Task 9, handedness)."""
    v = rotated(q, d)
    return [v[0], v[1], -v[2]]


def dot(a: list[float], b: list[float]) -> float:
    return sum(p * q for p, q in zip(a, b))


def unit(v: list[float]) -> list[float]:
    n = math.sqrt(dot(v, v))
    return [x / n for x in v]


def split_sum(ndotv: float, roughness: float, samples: int = 1024) -> tuple[float, float]:
    """Scale and bias of F0 in the split sum (GGX, height-correlated Smith)."""
    a = roughness * roughness
    v = [math.sqrt(1 - ndotv * ndotv), 0.0, ndotv]
    scale = bias = 0.0
    for i in range(samples):
        phi, xi = 2 * math.pi * i / samples, int(f"{i:032b}"[::-1], 2) / 2 ** 32
        cos = math.sqrt((1 - xi) / (1 + (a * a - 1) * xi))
        sin = math.sqrt(1 - cos * cos)
        h = [sin * math.cos(phi), sin * math.sin(phi), cos]
        vdoth = max(dot(v, h), 0.0)
        ndotl = 2 * vdoth * h[2] - v[2]
        if ndotl <= 0:
            continue
        smith = 0.5 / (ndotl * math.sqrt(ndotv * ndotv * (1 - a * a) + a * a) + ndotv * math.sqrt(ndotl * ndotl * (1 - a * a) + a * a))
        w = 4 * smith * ndotl * vdoth / h[2]
        f = (1 - vdoth) ** 5
        scale += (1 - f) * w
        bias += f * w
    return scale / samples, bias / samples


def fresnel(ndotv: float, roughness: float, f0: float) -> float:
    """Of the environment light, with multiple scattering (Fdez-Aguera 2019)."""
    a, b = split_sum(ndotv, roughness)
    single = (f0 + (max(1 - roughness, f0) - f0) * (1 - ndotv) ** 5) * a + b
    ems, average = 1 - (a + b), f0 + (1 - f0) / 21
    return single + ems * single * average / (1 - average * ems)


def scene_pixel(x: float, y: float, width: int, height: int, path: Path = MODEL) -> tuple[int, int]:
    """Where the camera of the sample sees the centre of the sphere at (x, y) of the group ENV_Spheres."""
    doc = json.loads(path.read_text(encoding="utf-8"))
    node = next(n for n in doc["nodes"] if "camera" in n)
    m, half = node["matrix"], math.tan(doc["cameras"][node["camera"]]["perspective"]["yfov"] / 2)
    group = next(n for n in doc["nodes"] if n.get("name") == "ENV_Spheres")["matrix"][12:15]
    v = [a - b for a, b in zip([x + group[0], y + group[1], group[2]], m[12:15])]
    c = [dot(m[4 * i:4 * i + 3], v) for i in range(3)]
    return (round((c[0] / -c[2] / half * height / width + 1) / 2 * width - 0.5),
            round((1 - c[1] / -c[2] / half) / 2 * height - 0.5))


def scene_probes(path: Path = MODEL, width: int = 1280, height: int = 960) -> list[dict]:
    """Background, mirror sphere (metal, roughness 0) and matte sphere (dielectric, roughness 1), no tonemap, gamma 2.2."""
    doc = json.loads(path.read_text(encoding="utf-8"))
    mips, coefficients, _ = load(path)
    cube, q = Cube(mips), doc["extensions"]["EXT_lights_image_based"]["lights"][0]["rotation"]
    node = next(n for n in doc["nodes"] if "camera" in n)
    m, half = node["matrix"], math.tan(doc["cameras"][node["camera"]]["perspective"]["yfov"] / 2)
    eye = m[12:15]
    group = next(n for n in doc["nodes"] if n.get("name") == "ENV_Spheres")["matrix"][12:15]
    buf = (path.parent / doc["buffers"][0]["uri"]).read_bytes()

    def read(index: int, kind: str) -> list[tuple]:
        a = doc["accessors"][index]
        view = doc["bufferViews"][a["bufferView"]]
        fmt = "<3f" if kind == "f" else {5123: "<H", 5125: "<I"}[a["componentType"]]
        start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        step = view.get("byteStride", struct.calcsize(fmt))
        return [struct.unpack_from(fmt, buf, start + i * step) for i in range(a["count"])]

    def triangles(mesh: int, x: float) -> list[tuple]:
        """Those of the sphere at x, in world space, with their normals."""
        p = doc["meshes"][mesh]["primitives"][0]
        pos, nrm = read(p["attributes"]["POSITION"], "f"), read(p["attributes"]["NORMAL"], "f")
        ix = [i for (i,) in read(p["indices"], "i")]
        return [([[a + b for a, b in zip(pos[i], group)] for i in t], [nrm[i] for i in t])
                for t in (ix[k:k + 3] for k in range(0, len(ix), 3)) if abs(pos[t[0]][0] - x) < 0.9]

    def ray(px: int, py: int) -> list[float]:
        x, y = ((px + 0.5) / width * 2 - 1) * half * width / height, (1 - (py + 0.5) / height * 2) * half
        return unit([m[i] * x + m[4 + i] * y - m[8 + i] for i in range(3)])

    def hit(tris: list[tuple], d: list[float]) -> list[float] | None:
        """The interpolated normal of the nearest triangle the ray meets (Moeller and Trumbore)."""
        best, normal = math.inf, None
        cross = lambda a, b: [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
        for (a, b, c), n in tris:
            e1, e2 = [y - x for x, y in zip(a, b)], [y - x for x, y in zip(a, c)]
            p = cross(d, e2)
            det = dot(e1, p)
            if abs(det) < 1e-12:
                continue
            s = [y - x for x, y in zip(a, eye)]
            u, r = dot(s, p) / det, cross(s, e1)
            v = dot(d, r) / det
            t = dot(e2, r) / det
            if u >= 0 and v >= 0 and u + v <= 1 and 0 < t < best:
                best, normal = t, unit([(1 - u - v) * i + u * j + v * k for i, j, k in zip(*n)])
        return normal

    # Metallic0 row and Dielectric0 row; the roughness texture gives 0 to the first and 1 to the last sphere.
    mirror, matte = triangles(0, -10.0), triangles(1, 10.0)

    def reflected(d: list[float], n: list[float]) -> list[float]:
        return [x - 2 * dot(d, n) * y for x, y in zip(d, n)]

    def color(what: str, px: int, py: int) -> list[float] | None:
        d = ray(px, py)
        if what == "background":
            # shaders/ibl/background.hlsl draws a cube of edge 2 from 0.1 behind its centre, as Sample-Viewer does.
            o = [0.1 * v for v in m[8:11]]
            t = min((math.copysign(1, v) - p) / v for p, v in zip(o, d) if v)
            c = cube.sample(lookup(q, [p + t * v for p, v in zip(o, d)]), 0)
        else:
            n = hit(mirror if what == "mirror sphere" else matte, d)
            if n is None:
                return None
            r = reflected(d, n)
            if what == "mirror sphere":  # F0 = 1: all of the light comes back
                c = cube.sample(lookup(q, r), 0)
            else:
                b = basis(*lookup(q, n))
                irradiance = [sum(f * row[k] for f, row in zip(b, coefficients)) / math.pi for k in range(3)]
                f = fresnel(-dot(d, n), 1.0, 0.04)
                c = [i + (s - i) * f for i, s in zip(irradiance, cube.sample(lookup(q, r), 1))]
        return [255 * min(max(v, 0.0), 1.0) ** (1 / 2.2) for v in c]

    out: list[dict] = []
    ring = [(0, 0)] + [(round(20 * math.cos(k * math.pi / 4)), round(20 * math.sin(k * math.pi / 4))) for k in range(8)]
    disc = [(x, y) for y in range(-28, 29, 4) for x in range(-28, 29, 4) if x * x + y * y <= 28 * 28]
    for what, candidates, most in (
            ("background", [(x, y) for x in range(60, width, 290) for y in (200, 800)], 10),
            ("mirror sphere", [(cx + x, cy + y) for cx, cy in [scene_pixel(-10, 1, width, height, path)] for x, y in disc], 5),
            ("matte sphere", [(cx + x, cy + y) for cx, cy in [scene_pixel(10, -1, width, height, path)] for x, y in ring], 5)):
        found = 0
        for x, y in candidates:
            if any((x - p["x"]) ** 2 + (y - p["y"]) ** 2 < 100 for p in out):
                continue
            c = color(what, x, y)
            around = [color(what, x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1)]
            if c is None or None in around or not all(8 <= v <= 250 for v in c) or \
                    any(abs(v - w) > 4 for a in around for v, w in zip(a, c)):
                continue
            out.append({"x": x, "y": y, "rgba": [round(v) for v in c] + [255], "tol": 4, "comment": what})
            found += 1
            if found == most:
                break
    return out


def main(argv: list[str]) -> int:
    if argv[1:] == ["--probes"]:
        print(json.dumps(scene_probes(), indent=1))
        return 0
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
