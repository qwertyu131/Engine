"""F6b KHR_gaussian_splatting test fixtures (plan F6b Task 1) under tests/assets/f06b/.

Usage:
    python scripts/make_f06b_assets.py                 # (re)writes every fixture
    python scripts/make_f06b_assets.py --check         # exit 1 if a committed fixture differs from what this writes
    python scripts/make_f06b_assets.py --bench build/f06b_bench    # writes bench_1m.glb (about 236 MB, never committed) and bench_1m_spin.gltf

Every fixture has its own camera node (the last one): the golden cases render through it (--gltf-camera 0) and
scripts/f06b_splat_model.py computes the reference image with it. Each is at most 64 KiB, many_10k.glb at most 1 MiB.

    one_splat               one anisotropic, rotated splat
    sh1, sh2, sh3           5 x 5 splats with distinct coefficients up to that degree, seen from an oblique camera
    quantized               three clouds with every integer attribute type of the README table (snorm8 / snorm16 rotation,
                            unorm8 / uint8 / unorm16 / uint16 scale, unorm8 / unorm16 opacity)
    quantized_float         its float32 twin: the decoded values
    lin_colorspace          lin_rec709_display splats that overlap
    srgb_and_lin            one cloud in each colour space, the linear one in front
    two_clouds_interleaved  two nodes whose splats alternate in depth (one sorted run)
    cloud_glass_cloud       a BLEND quad between two clouds
    opaque_overlap          an opaque box halfway inside a cloud
    node_anim               translation, rotation, non-uniform scale (2 s) and an animated KHR_node_visibility node
    instanced               EXT_mesh_gpu_instancing, 5 instances with translation, rotation and scale
    required                extensionsRequired
    close_splat             a splat larger than the view, a small one on it, one behind the camera
    many_10k                10,000 random splats
    indexed_sparse          three splats through an index list (2, 0, 0, 1) and a sparse opacity accessor
    sh3_order.json          the 16 coefficients of the last splat of sh3 in README order, for the loader test
    bad/                    hostile data (Review Focus 1). bad/expected.json lists each file with what the loader must do:
                              "exit": 2 with "message" in the error, or "warning": the text of a warning of a file that
                              loads; "validator" is what the pinned glTF-Validator (2.0.0-dev.3.10) reports. For this
                              extension the README's MUST rules decide, not the validator (plan F6b Task 1 Step 3): it
                              does not know KHR_gaussian_splatting.

--bench: 1,000,000 splats, SH degree 3, seed 6: flat log-normal splats on the surfaces of 40 spheres. The average
overdraw at its camera (the sum of the 3 sigma quad areas / 2560 x 1440) is scaled into 20..30, or the script fails, so the
performance budget is measured on a fixed load. Standard library only; the committed files use random.random() alone.
"""
from __future__ import annotations

import argparse
import array
import base64
import importlib.util
import json
import math
import random
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "tests" / "assets" / "f06b"
GENERATOR = "scripts/make_f06b_assets.py"
EXT = "KHR_gaussian_splatting"
PREFIX = EXT + ":"
SRGB, LINEAR = "srgb_rec709_display", "lin_rec709_display"
SH0 = 0.2820947917738781
MAX_BYTES, MAX_BYTES_MANY = 64 * 1024, 1024 * 1024
BYTE, UBYTE, SHORT, USHORT, UINT, FLOAT = 5120, 5121, 5122, 5123, 5125, 5126
_FORMAT = {BYTE: "b", UBYTE: "B", SHORT: "h", USHORT: "H", UINT: "I", FLOAT: "f"}
_COMPONENTS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
_NORM = {BYTE: 127, UBYTE: 255, SHORT: 32767, USHORT: 65535}
NAN, INF = float("nan"), float("inf")
BENCH_COUNT, BENCH_SIZE, BENCH_OVERDRAW = 1_000_000, (2560, 1440), (20.0, 30.0)


def axis_angle(axis, degrees: float) -> tuple[float, float, float, float]:
    n = math.sqrt(sum(c * c for c in axis))
    s = math.sin(math.radians(degrees) / 2) / n
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(math.radians(degrees) / 2))


def look_at(eye, target) -> tuple[float, float, float, float]:
    """The rotation of a camera node at `eye` that looks at `target` (up +Y): yaw, then pitch."""
    d = [t - e for t, e in zip(target, eye)]
    yaw, pitch = math.atan2(-d[0], -d[2]) / 2, math.atan2(d[1], math.hypot(d[0], d[2])) / 2
    sy, cy, sp, cp = math.sin(yaw), math.cos(yaw), math.sin(pitch), math.cos(pitch)
    return (cy * sp, sy * cp, -sy * sp, cy * cp)


def sh0(color) -> tuple[float, ...]:
    """The degree 0 coefficients of a colour."""
    return tuple((c - 0.5) / SH0 for c in color)


def splat(position, scale, color=(0.8, 0.8, 0.8), opacity=0.9, rotation=(0.0, 0.0, 0.0, 1.0), sh=()) -> dict:
    if isinstance(scale, (int, float)):
        scale = (scale,) * 3
    return {"position": position, "scale": scale, "rotation": rotation, "opacity": opacity, "sh": [sh0(color), *sh]}


class Doc:
    """A glTF document under construction."""

    def __init__(self):
        self.data = bytearray()
        self.doc: dict = {"asset": {"version": "2.0", "generator": GENERATOR}, "scene": 0, "scenes": [{"nodes": []}],
                          "nodes": [], "meshes": [], "accessors": [], "bufferViews": []}

    def accessor(self, elements, type_: str, component: int = FLOAT, normalized: bool = False, vertex: bool = True,
                 minmax: bool = False) -> int:
        """Appends the elements (tuples or scalars, already in the component type); vertex data is padded to 4 bytes."""
        n = _COMPONENTS[type_]
        rows = [e if isinstance(e, (tuple, list)) else (e,) for e in elements]
        fmt = "<" + str(n) + _FORMAT[component]
        size = struct.calcsize(fmt)
        stride = (size + 3) & ~3 if vertex else size
        while len(self.data) % 4:
            self.data.append(0)
        view = {"buffer": 0, "byteOffset": len(self.data), "byteLength": stride * len(rows)}
        if vertex:
            view["target"] = 34962
            if stride != size:
                view["byteStride"] = stride
        for r in rows:
            self.data += struct.pack(fmt, *r).ljust(stride, b"\0")
        self.doc["bufferViews"].append(view)
        a = {"bufferView": len(self.doc["bufferViews"]) - 1, "componentType": component, "count": len(rows), "type": type_}
        if normalized:
            a["normalized"] = True
        if minmax:
            stored = [struct.unpack(fmt, struct.pack(fmt, *r)) for r in rows]
            a["min"] = [min(r[k] for r in stored) for k in range(n)]
            a["max"] = [max(r[k] for r in stored) for k in range(n)]
        self.doc["accessors"].append(a)
        return len(self.doc["accessors"]) - 1

    def quantized(self, elements, type_: str, component: int, normalized: bool) -> int:
        d = _NORM[component] if normalized else 1
        return self.accessor([tuple(round(c * d) for c in (e if isinstance(e, tuple) else (e,))) for e in elements], type_,
                             component, normalized)

    def cloud(self, splats: list[dict], color_space: str = SRGB, rotation: int = FLOAT, scale=(FLOAT, False),
              opacity: int = FLOAT) -> int:
        """A mesh with one splat primitive; the component types of ROTATION, SCALE (type, normalized) and OPACITY."""
        def attribute(values, type_, component, normalized=True):
            return (self.accessor(values, type_) if component == FLOAT
                    else self.quantized(values, type_, component, normalized))
        finite = all(math.isfinite(c) for s in splats for c in s["position"])
        att = {"POSITION": self.accessor([s["position"] for s in splats], "VEC3", minmax=finite),
               PREFIX + "ROTATION": attribute([s["rotation"] for s in splats], "VEC4", rotation),
               PREFIX + "SCALE": attribute([s["scale"] for s in splats], "VEC3", *scale),
               PREFIX + "OPACITY": attribute([s["opacity"] for s in splats], "SCALAR", opacity)}
        k = 0
        while k < len(splats[0]["sh"]):
            degree = math.isqrt(k)
            att[f"{PREFIX}SH_DEGREE_{degree}_COEF_{k - degree * degree}"] = self.accessor([s["sh"][k] for s in splats],
                                                                                         "VEC3")
            k += 1
        self.use(EXT)
        self.doc["meshes"].append({"primitives": [{
            "attributes": att, "mode": 0,
            "extensions": {EXT: {"kernel": "ellipse", "colorSpace": color_space}}}]})
        return len(self.doc["meshes"]) - 1

    def surface(self, positions, indices, color, blend: bool = False, double_sided: bool = False) -> int:
        """A mesh of triangles with an unlit material."""
        self.use("KHR_materials_unlit")
        material: dict = {"pbrMetallicRoughness": {"baseColorFactor": list(color), "metallicFactor": 0.0},
                          "extensions": {"KHR_materials_unlit": {}}}
        if blend:
            material["alphaMode"] = "BLEND"
        if double_sided:
            material["doubleSided"] = True
        self.doc.setdefault("materials", []).append(material)
        index = self.accessor(indices, "SCALAR", USHORT, vertex=False)
        self.doc["bufferViews"][-1]["target"] = 34963
        self.doc["meshes"].append({"primitives": [{"attributes": {"POSITION": self.accessor(positions, "VEC3", minmax=True)},
                                                   "indices": index, "material": len(self.doc["materials"]) - 1}]})
        return len(self.doc["meshes"]) - 1

    def use(self, *names: str) -> None:
        used = self.doc.setdefault("extensionsUsed", [])
        used.extend(n for n in names if n not in used)

    def node(self, **node) -> int:
        self.doc["nodes"].append(node)
        self.doc["scenes"][0]["nodes"].append(len(self.doc["nodes"]) - 1)
        return len(self.doc["nodes"]) - 1

    def camera(self, eye=(0.0, 0.0, 5.0), target=(0.0, 0.0, 0.0), yfov: float = 0.8, znear: float = 0.1,
               zfar: float = 100.0) -> "Doc":
        self.doc["cameras"] = [{"type": "perspective", "perspective": {"yfov": yfov, "znear": znear, "zfar": zfar}}]
        self.node(name="camera", camera=0, translation=list(eye), rotation=list(look_at(eye, target)))
        return self

    @property
    def prim(self) -> dict:
        return self.doc["meshes"][0]["primitives"][0]

    @property
    def ext(self) -> dict:
        return self.prim["extensions"][EXT]

    def gltf(self) -> bytes:
        doc = dict(self.doc)
        doc["buffers"] = [{"byteLength": len(self.data), "uri": "data:application/octet-stream;base64," +
                           base64.b64encode(bytes(self.data)).decode()}]
        return (json.dumps(doc, indent=1) + "\n").encode()

    def glb(self) -> bytes:
        while len(self.data) % 4:
            self.data.append(0)
        doc = {**self.doc, "buffers": [{"byteLength": len(self.data)}]}
        text = json.dumps(doc, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        return b"".join([struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(self.data)),
                         struct.pack("<I4s", len(text), b"JSON"), text,
                         struct.pack("<I4s", len(self.data), b"BIN\0"), bytes(self.data)])


# --- valid fixtures --------------------------------------------------------------------------------------------------

ONE = splat((0.0, 0.0, 0.0), (0.6, 0.25, 0.1), (0.9, 0.4, 0.1), 0.9, axis_angle((1.0, 2.0, 3.0), 50.0))


def scene(splats: list[dict], color_space: str = SRGB, **camera) -> Doc:
    d = Doc()
    d.node(name="splats", mesh=d.cloud(splats, color_space))
    return d.camera(**camera)


def sh_splats(degree: int) -> list[dict]:
    """5 x 5 splats; every coefficient of every splat has its own value."""
    r = random.Random(degree)
    splats = []
    for i in range(25):
        color = tuple(0.35 + 0.3 * r.random() for _ in range(3))
        sh = [tuple(0.8 * r.random() - 0.4 for _ in range(3)) for _ in range((degree + 1) ** 2 - 1)]
        splats.append(splat(((i % 5 - 2) * 0.7, (i // 5 - 2) * 0.7, 0.0), 0.16, color, 0.95, sh=sh))
    return splats


def quantized(as_float: bool) -> Doc:
    """Three clouds of 4 splats, one per combination of integer types. as_float: the decoded values as float32."""
    r = random.Random(11)
    d = Doc()
    combinations = (  # name, rotation, (scale type, normalized), opacity, scale range, node scale
        ("snorm16_unorm16", SHORT, (USHORT, True), USHORT, (0.1, 0.4), 1.0),
        ("snorm8_uint8", BYTE, (UBYTE, False), UBYTE, (4, 16), 0.025),
        ("snorm16_uint16", SHORT, (USHORT, False), UBYTE, (400, 1600), 0.00025),
        ("snorm8_unorm8", BYTE, (UBYTE, True), USHORT, (0.1, 0.4), 1.0))
    for row, (name, rotation, scale, opacity, (lo, hi), node_scale) in enumerate(combinations):
        splats = []
        for i in range(4):
            q = axis_angle((r.random() - 0.5, r.random() - 0.5, r.random() - 0.5), 30.0 + 120.0 * r.random())
            splats.append({"position": ((i - 1.5) * 0.9 / node_scale, 0.0, 0.0), "rotation": q,
                           "scale": tuple(lo + (hi - lo) * r.random() for _ in range(3)),
                           "opacity": 0.5 + 0.5 * r.random(), "sh": [sh0([r.random() for _ in range(3)])]})
        if as_float:
            for s in splats:
                q = [max(round(c * _NORM[rotation]) / _NORM[rotation], -1.0) for c in s["rotation"]]
                n = math.sqrt(sum(c * c for c in q))
                s["rotation"] = tuple(c / n for c in q)
                div = _NORM[scale[0]] if scale[1] else 1
                s["scale"] = tuple(round(c * div) / div for c in s["scale"])
                s["opacity"] = round(s["opacity"] * _NORM[opacity]) / _NORM[opacity]
            mesh = d.cloud(splats)
        else:
            mesh = d.cloud(splats, SRGB, rotation, scale, opacity)
        d.node(name=name, mesh=mesh, translation=[0.0, 1.35 - 0.9 * row, 0.0], scale=[node_scale] * 3)
    return d.camera()


def node_anim() -> Doc:
    """Cloud 0 moves, turns and is scaled non-uniformly over 2 s; cloud 1 is hidden for t in [1, 1.5)."""
    d = Doc()
    shape = [splat((-0.5, 0.0, 0.0), (0.25, 0.1, 0.1), (0.9, 0.2, 0.2)), splat((0.5, 0.0, 0.0), 0.15, (0.2, 0.8, 0.3)),
             splat((0.0, 0.5, 0.3), (0.1, 0.3, 0.1), (0.2, 0.3, 0.9))]
    d.node(name="moving", mesh=d.cloud(shape), translation=[-1.0, 0.0, 0.0])
    d.use("KHR_node_visibility", "KHR_animation_pointer")
    d.node(name="blinking", mesh=d.cloud([splat((0.0, 0.0, 0.0), 0.3, (0.9, 0.8, 0.1))]), translation=[0.0, -1.2, 0.0],
           extensions={"KHR_node_visibility": {"visible": True}})

    def times(*t):
        a = d.accessor(t, "SCALAR", vertex=False, minmax=True)
        return a
    keys = times(0.0, 1.0, 2.0)
    blink = times(0.0, 1.0, 1.5, 2.0)
    half = [axis_angle((0.0, 0.0, 1.0), a) for a in (0.0, 90.0, 180.0)]
    samplers = [
        {"input": keys, "output": d.accessor([(-1.0, 0.0, 0.0), (1.0, 0.5, 0.0), (-1.0, 0.0, 0.0)], "VEC3", vertex=False)},
        {"input": keys, "output": d.accessor(half, "VEC4", vertex=False)},
        {"input": keys, "output": d.accessor([(1.0, 1.0, 1.0), (1.5, 0.7, 1.0), (1.0, 1.0, 1.0)], "VEC3", vertex=False)},
        {"input": blink, "output": d.accessor([1, 0, 1, 1], "SCALAR", UBYTE, vertex=False), "interpolation": "STEP"}]
    channels = [{"sampler": i, "target": {"node": 0, "path": p}} for i, p in enumerate(("translation", "rotation", "scale"))]
    channels.append({"sampler": 3, "target": {"path": "pointer", "extensions": {"KHR_animation_pointer": {
        "pointer": "/nodes/1/extensions/KHR_node_visibility/visible"}}}})
    d.doc["animations"] = [{"name": "node", "samplers": samplers, "channels": channels}]
    return d.camera()


def instanced() -> Doc:
    d = Doc()
    mesh = d.cloud([splat((-0.25, 0.0, 0.0), (0.3, 0.1, 0.1), (0.9, 0.5, 0.1)), splat((0.25, 0.0, 0.0), 0.12, (0.1, 0.5, 0.9))])
    d.use("EXT_mesh_gpu_instancing")
    att = {"TRANSLATION": d.accessor([((i - 2) * 0.8, 0.4 * (i % 2), 0.0) for i in range(5)], "VEC3"),
           "ROTATION": d.accessor([axis_angle((0.0, 0.0, 1.0), 36.0 * i) for i in range(5)], "VEC4"),
           "SCALE": d.accessor([(0.6 + 0.2 * i,) * 3 for i in range(5)], "VEC3")}
    d.node(name="instances", mesh=mesh, extensions={"EXT_mesh_gpu_instancing": {"attributes": att}})
    return d.camera()


def scatter(seed: int, count: int, radius: float, color, z: float = 0.0, size=(0.1, 0.25)) -> list[dict]:
    r = random.Random(seed)
    return [splat((radius * (2 * r.random() - 1), radius * (2 * r.random() - 1), z + 0.3 * (2 * r.random() - 1)),
                  tuple(size[0] + (size[1] - size[0]) * r.random() for _ in range(3)),
                  tuple(min(max(c + 0.3 * (r.random() - 0.5), 0.0), 1.0) for c in color), 0.6 + 0.4 * r.random(),
                  axis_angle((r.random() - 0.5, r.random() - 0.5, r.random() - 0.5), 360.0 * r.random()))
            for _ in range(count)]


def valid() -> dict[str, bytes]:
    files = {"one_splat.gltf": scene([ONE]).gltf()}
    for degree in (1, 2, 3):
        files[f"sh{degree}.gltf"] = scene(sh_splats(degree), eye=(1.8, 1.2, 4.0)).gltf()
    files["quantized.gltf"] = quantized(False).gltf()
    files["quantized_float.gltf"] = quantized(True).gltf()
    overlap = [splat((-0.4, 0.0, -0.5), 0.45, (0.9, 0.1, 0.05), 0.95), splat((0.4, 0.0, 0.0), 0.45, (0.05, 0.6, 0.1), 0.8),
               splat((0.0, 0.5, 0.5), 0.4, (0.1, 0.2, 0.9), 0.6)]
    files["lin_colorspace.gltf"] = scene(overlap, LINEAR).gltf()
    d = Doc()
    d.node(name="srgb", mesh=d.cloud(overlap, SRGB), translation=[-0.5, -0.3, -1.0])
    d.node(name="linear", mesh=d.cloud(overlap, LINEAR), translation=[0.5, 0.3, 1.0])
    files["srgb_and_lin.gltf"] = d.camera().gltf()
    d = Doc()
    for name, first, color in (("red", 0, (0.9, 0.1, 0.1)), ("green", 1, (0.1, 0.8, 0.1))):
        d.node(name=name, mesh=d.cloud([splat((0.5 * k - 1.25, 0.15 * k - 0.375, 0.4 * k - 1.0), 0.4, color, 0.8)
                                        for k in range(first, 6, 2)]))
    files["two_clouds_interleaved.gltf"] = d.camera().gltf()
    d = Doc()
    d.node(name="far cloud", mesh=d.cloud(scatter(1, 12, 1.0, (0.9, 0.2, 0.1), -1.5)))
    square = [(-1.0, -1.0, 0.0), (1.0, -1.0, 0.0), (1.0, 1.0, 0.0), (-1.0, 1.0, 0.0)]
    d.node(name="glass", mesh=d.surface(square, [0, 1, 2, 0, 2, 3], (0.1, 0.3, 0.9, 0.5), blend=True))
    d.node(name="near cloud", mesh=d.cloud(scatter(2, 6, 0.45, (0.1, 0.8, 0.2), 1.5, (0.05, 0.12))))
    files["cloud_glass_cloud.gltf"] = d.camera().gltf()
    d = Doc()
    d.node(name="cloud", mesh=d.cloud([splat((0.35 * x, 0.35 * y, 0.6 * z), 0.2, (0.5 + 0.2 * x, 0.5 + 0.2 * y, 0.5 + 0.4 * z), 0.7)
                                       for z in (-1, 1) for y in range(-2, 3) for x in range(-2, 3)]))
    corners = [(0.4 * x, 0.4 * y, 0.4 * z) for z in (-1, 1) for y in (-1, 1) for x in (-1, 1)]
    faces = [4, 5, 7, 4, 7, 6, 1, 0, 2, 1, 2, 3, 5, 1, 3, 5, 3, 7, 0, 4, 6, 0, 6, 2, 6, 7, 3, 6, 3, 2, 0, 1, 5, 0, 5, 4]
    d.node(name="box", mesh=d.surface(corners, faces, (0.8, 0.6, 0.1, 1.0)))
    files["opaque_overlap.gltf"] = d.camera(eye=(1.0, 0.8, 4.0)).gltf()
    files["node_anim.gltf"] = node_anim().gltf()
    files["instanced.gltf"] = instanced().gltf()
    d = scene([ONE, splat((0.9, 0.0, 0.0), 0.2, (0.1, 0.7, 0.9)), splat((-0.9, 0.0, 0.0), 0.2, (0.2, 0.9, 0.3))])
    d.doc["extensionsRequired"] = [EXT]
    files["required.gltf"] = d.gltf()
    files["close_splat.gltf"] = scene([splat((0.0, 0.0, 0.0), 0.7, (0.9, 0.6, 0.2), 0.8),
                                       splat((0.1, 0.1, 0.4), 0.04, (0.1, 0.2, 0.8), 0.95),
                                       splat((0.0, 0.0, 1.5), 0.3, (1.0, 0.0, 1.0), 1.0)], eye=(0.0, 0.0, 1.0)).gltf()
    r = random.Random(10)
    splats = []
    while len(splats) < 10000:
        p = tuple(1.8 * (2 * r.random() - 1) for _ in range(3))
        if sum(c * c for c in p) <= 1.8 * 1.8:
            splats.append(splat(p, tuple(0.01 * 4.0 ** r.random() for _ in range(3)), [r.random() for _ in range(3)],
                                0.3 + 0.7 * r.random(), axis_angle([r.random() - 0.5 for _ in range(3)], 360.0 * r.random())))
    files["many_10k.glb"] = scene(splats).glb()
    d = scene([splat((x, 0.0, 0.0), 0.2, color) for x, color in ((-1.0, (0.9, 0.2, 0.2)), (0.0, (0.2, 0.9, 0.2)),
                                                                 (1.0, (0.2, 0.2, 0.9)))])
    d.prim["indices"] = d.accessor([2, 0, 0, 1], "SCALAR", USHORT, vertex=False)
    index = d.accessor([1], "SCALAR", USHORT, vertex=False)
    d.accessor([0.25], "SCALAR", vertex=False)
    del d.doc["accessors"][index:]  # their buffer views stay, as the sparse storage
    d.doc["accessors"][d.prim["attributes"][PREFIX + "OPACITY"]]["sparse"] = {
        "count": 1, "indices": {"bufferView": len(d.doc["bufferViews"]) - 2, "componentType": USHORT},
        "values": {"bufferView": len(d.doc["bufferViews"]) - 1}}
    files["indexed_sparse.gltf"] = d.gltf()
    files["sh3_order.json"] = (json.dumps(sh_splats(3)[-1]["sh"]) + "\n").encode()
    return files


# --- bad/ ------------------------------------------------------------------------------------------------------------

# gltf_validator 2.0.0-dev.3.10 (`-o -a <file>`) does not know the extension: it reports UNSUPPORTED_EXTENSION (info) and
# one MESH_PRIMITIVE_INVALID_ATTRIBUTE error per "KHR_gaussian_splatting:*" attribute for EVERY file here, the valid
# ones included. So the README's MUST rules decide, not the validator (plan F6b Task 1 Step 3). The table holds what it
# reports beyond that (errors and warnings), measured.
VALIDATOR = {
    "accessor_out_of_range": "UNRESOLVED_REFERENCE",
    "count_mismatch": "MESH_PRIMITIVE_UNEQUAL_ACCESSOR_COUNT",
    "extension_not_object": "TYPE_MISMATCH",
    "index_out_of_range": "ACCESSOR_INDEX_OOB",
    "joints": "NODE_SKINNED_MESH_WITHOUT_SKIN (warning)",
    "opacity_nan": "ACCESSOR_INVALID_FLOAT",
    "position_inf": "MESH_PRIMITIVE_POSITION_ACCESSOR_WITHOUT_BOUNDS, ACCESSOR_INVALID_FLOAT",
    "position_missing": "MESH_PRIMITIVE_NO_POSITION (warning)",
    "position_nan": "MESH_PRIMITIVE_POSITION_ACCESSOR_WITHOUT_BOUNDS, ACCESSOR_INVALID_FLOAT",
    "rotation_nan": "ACCESSOR_INVALID_FLOAT",
    "scale_nan": "ACCESSOR_INVALID_FLOAT",
    "sh_inf": "ACCESSOR_INVALID_FLOAT",
    "skin": "NODE_SKIN_WITH_NON_SKINNED_MESH",
    "unknown_compression": "EMPTY_ENTITY",
}
DEFAULT_VALIDATOR = "nothing beyond the extension-unaware findings"


def bad() -> dict[str, bytes]:
    files: dict[str, bytes] = {}
    expected: list[dict] = []

    def three() -> list[dict]:
        return [splat((-1.0, 0.0, 0.0), 0.2, (0.9, 0.2, 0.2)), splat((0.0, 0.0, 0.0), 0.2, (0.2, 0.9, 0.2)),
                splat((1.0, 0.0, 0.0), 0.2, (0.2, 0.2, 0.9))]

    def add(name: str, doc: Doc, **outcome) -> None:
        files[f"bad/{name}.gltf"] = doc.gltf()
        expected.append({"file": f"{name}.gltf", "validator": VALIDATOR.get(name, DEFAULT_VALIDATOR), **outcome})

    def error(name: str, doc: Doc, reason: str) -> None:
        add(name, doc, exit=2, message=f"mesh 0 primitive 0: {EXT}: {reason}")

    def warn(name: str, doc: Doc, text: str) -> None:
        add(name, doc, warning=text)

    # Structure: exit 2.
    d = scene(three())
    d.prim["extensions"][EXT] = "ellipse"
    error("extension_not_object", d, "not an object")
    for key, name in (("kernel", "kernel"), ("colorSpace", "color_space")):
        d = scene(three())
        del d.ext[key]
        error(f"{name}_missing", d, f"{key} is missing")
        d = scene(three())
        d.ext[key] = 1
        error(f"{name}_not_string", d, f"{key} is not a string")
    for key, name in (("projection", "projection"), ("sortingMethod", "sorting_method")):
        d = scene(three())
        d.ext[key] = 1
        error(f"{name}_not_string", d, f"{key} is not a string")
    d = scene(three())
    d.prim["mode"] = 4
    error("mode_triangles", d, "mode is not POINTS")
    d = scene(three())
    del d.prim["mode"]
    error("mode_default", d, "mode is not POINTS")
    for name, attribute in (("position", "POSITION"), ("rotation", PREFIX + "ROTATION"), ("scale", PREFIX + "SCALE"),
                            ("opacity", PREFIX + "OPACITY"), ("sh0", PREFIX + "SH_DEGREE_0_COEF_0")):
        d = scene(three())
        del d.prim["attributes"][attribute]
        error(f"{name}_missing", d, f"attribute {attribute} is missing")
    for name, gone, reason in (("sh1_partial", ["1_COEF_1"], "SH degree 1 has 2 of 3 coefficients"),
                               ("sh3_partial", ["3_COEF_6"], "SH degree 3 has 6 of 7 coefficients"),
                               ("sh2_without_sh1", [f"1_COEF_{n}" for n in range(3)] + [f"3_COEF_{n}" for n in range(7)],
                                "SH degree 2 needs degree 1"),
                               ("sh3_without_sh2", [f"2_COEF_{n}" for n in range(5)], "SH degree 3 needs degree 2")):
        d = scene([splat(s["position"], 0.2, sh=[(0.1, 0.1, 0.1)] * 15) for s in three()])
        for g in gone:
            del d.prim["attributes"][f"{PREFIX}SH_DEGREE_{g}"]
        error(name, d, reason)
    bad_types = (  # name, attribute, elements, type, component, normalized
        ("rotation_vec3", "ROTATION", [(0.0, 0.0, 0.0)] * 3, "VEC3", FLOAT, False),
        ("rotation_short_not_normalized", "ROTATION", [(0, 0, 0, 1)] * 3, "VEC4", SHORT, False),
        ("rotation_unorm8", "ROTATION", [(0, 0, 0, 255)] * 3, "VEC4", UBYTE, True),
        ("scale_scalar", "SCALE", [0.2] * 3, "SCALAR", FLOAT, False),
        ("scale_snorm8", "SCALE", [(20, 20, 20)] * 3, "VEC3", BYTE, True),
        ("opacity_vec3", "OPACITY", [(0.5, 0.5, 0.5)] * 3, "VEC3", FLOAT, False),
        ("opacity_ubyte_not_normalized", "OPACITY", [1] * 3, "SCALAR", UBYTE, False),
        ("sh0_vec4", "SH_DEGREE_0_COEF_0", [(0.1, 0.1, 0.1, 1.0)] * 3, "VEC4", FLOAT, False),
        ("sh0_snorm16", "SH_DEGREE_0_COEF_0", [(100, 100, 100)] * 3, "VEC3", SHORT, True))
    for name, attribute, elements, type_, component, normalized in bad_types:
        d = scene(three())
        d.prim["attributes"][PREFIX + attribute] = d.accessor(elements, type_, component, normalized)
        error(name, d, f"attribute {PREFIX}{attribute}: accessor type")
    d = scene(three())
    d.prim["attributes"][PREFIX + "OPACITY"] = d.accessor([0.5, 0.5], "SCALAR")
    error("count_mismatch", d, f"attribute {PREFIX}OPACITY has 2 elements, POSITION 3")
    d = scene(three())
    d.prim["attributes"][PREFIX + "OPACITY"] = 99
    error("accessor_out_of_range", d, f"attribute {PREFIX}OPACITY: accessor 99 does not exist")
    d = scene(three())
    for a in set(d.prim["attributes"].values()):
        d.doc["accessors"][a]["count"] = 4_000_000_000
        del d.doc["accessors"][a]["bufferView"]
    add("count_4e9_no_data", d, exit=2, message="count 4000000000 without a bufferView exceeds")
    d = scene(three())
    d.prim["indices"] = d.accessor([0, 1, 3], "SCALAR", USHORT, vertex=False)
    add("index_out_of_range", d, exit=2, message="index 3 >= vertex count 3")

    # A compression extension this loader does not know: its data is not in the attributes.
    d = scene(three())
    d.use("KHR_gaussian_splatting_compression_test")
    d.ext["extensions"] = {"KHR_gaussian_splatting_compression_test": {"bufferView": 0}}
    d.prim["attributes"] = {}
    warn("unknown_compression", d, "mesh 0 primitive 0: splat data needs KHR_gaussian_splatting_compression_test, primitive skipped")

    # Unknown strings: the default.
    for key, name, used in (("kernel", "kernel", "ellipse"), ("projection", "projection", "perspective"),
                            ("sortingMethod", "sorting_method", "cameraDistance"),
                            ("colorSpace", "color_space", LINEAR)):
        d = scene(three())
        d.ext[key] = "unheard_of"
        warn(f"{name}_unknown", d, f'{EXT}: unknown {key} "unheard_of": {used} is used')

    # Values: clamped or dropped, one warning per kind with the count.
    def values(name: str, text: str, key: str, value, **cloud) -> None:
        s = three()
        s[1][key] = value
        d = Doc()
        d.node(name="splats", mesh=d.cloud(s, **cloud))
        warn(name, d.camera(), text)

    dropped = "1 splats with a non-finite value: dropped"
    values("position_nan", dropped, "position", (NAN, 0.0, 0.0))
    values("position_inf", dropped, "position", (0.0, INF, 0.0))
    values("scale_nan", dropped, "scale", (0.2, NAN, 0.2))
    values("rotation_nan", dropped, "rotation", (0.0, 0.0, NAN, 1.0))
    values("opacity_nan", dropped, "opacity", NAN)
    values("sh_inf", dropped, "sh", [(0.0, -INF, 0.0)])
    values("scale_negative", "1 splats with a negative scale: 0 is used", "scale", (0.2, -0.2, 0.2))
    values("opacity_above_one", "1 splats with an opacity outside [0, 1]: clamped", "opacity", 1.5)
    values("opacity_negative", "1 splats with an opacity outside [0, 1]: clamped", "opacity", -0.5)
    values("rotation_not_unit", "1 splats with a rotation that is not a unit quaternion: normalized", "rotation",
           (0.0, 0.0, 0.0, 2.0))
    values("rotation_snorm8_not_unit", "1 splats with a rotation that is not a unit quaternion: normalized", "rotation",
           (0.0, 0.0, 0.0, 0.5), rotation=BYTE)
    values("rotation_zero", "1 splats with a zero rotation: the identity is used", "rotation", (0.0, 0.0, 0.0, 0.0))
    values("scale_huge", "1 splats with a scale above 1e+15: clamped", "scale", (0.2, 1e30, 0.2))
    values("position_huge", "1 splats with a position above 1e+15: clamped", "position", (0.0, 0.0, -1e30))
    values("sh_huge", "1 splats with an SH coefficient above 65504: clamped", "sh", [(1e30, 0.0, 0.0)])

    # Vertex animation of splats is not defined by the extension.
    d = scene(three())
    d.prim["targets"] = [{"POSITION": d.accessor([(0.0, 1.0, 0.0)] * 3, "VEC3", minmax=True)}]
    warn("morph_targets", d, f"{EXT}: morph targets are ignored")
    d = scene(three())
    d.prim["attributes"]["JOINTS_0"] = d.accessor([(9, 0, 0, 0)] * 3, "VEC4", UBYTE)
    d.prim["attributes"]["WEIGHTS_0"] = d.accessor([(1.0, 0.0, 0.0, 0.0)] * 3, "VEC4")
    warn("joints", d, f"{EXT}: JOINTS / WEIGHTS are ignored")
    d = scene(three())
    d.doc["skins"] = [{"joints": [1]}]
    d.doc["nodes"][0]["skin"] = 0
    warn("skin", d, f"node 0: the skin is ignored by {EXT} primitives")

    files["bad/expected.json"] = (json.dumps({"generator": GENERATOR, "fixtures": expected}, indent=1) + "\n").encode()
    return files


def fixtures() -> dict[str, bytes]:
    return {**valid(), **bad()}


# --- --bench ---------------------------------------------------------------------------------------------------------

def _model():
    spec = importlib.util.spec_from_file_location("f06b_splat_model", REPO / "scripts" / "f06b_splat_model.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules.setdefault("f06b_splat_model", mod)
    spec.loader.exec_module(mod)
    return mod


def bench(path: Path, count: int = BENCH_COUNT) -> float:
    """Writes the bench scene and returns its average overdraw. ValueError outside BENCH_OVERDRAW."""
    model = _model()
    r = random.Random(6)
    rnd = r.random
    spheres = [((9.0 * (2 * rnd() - 1), 4.5 * (2 * rnd() - 1), 6.0 * (2 * rnd() - 1)), 0.8 + 1.2 * rnd(),
                [0.2 + 0.6 * rnd() for _ in range(3)]) for _ in range(40)]
    total = sum(s[1] ** 2 for s in spheres)
    width, height = BENCH_SIZE
    yfov = 0.8
    camera = model.Camera((0.0, 0.0, 22.0), (0.0, 0.0, 0.0), yfov=yfov)
    view = camera.view()
    f = height / 2 / math.tan(yfov / 2)
    position, rotation, scale, opacity = (array.array("f") for _ in range(4))
    sh = [array.array("f") for _ in range(16)]
    dets, traces = array.array("d"), array.array("d")  # of Sigma' without the low-pass term, at sigma scale 1
    for n in range(count):
        pick = rnd() * total
        for centre, radius, color in spheres:
            pick -= radius * radius
            if pick < 0.0:
                break
        z, phi = 2 * rnd() - 1, 2 * math.pi * rnd()
        s = math.sqrt(1 - z * z)
        normal = (s * math.cos(phi), s * math.sin(phi), z)
        p = tuple(c + radius * v for c, v in zip(centre, normal))
        # +Z -> the normal, after a random turn about +Z.
        half = math.sqrt((1 + z) / 2) or 1e-9
        turn = math.pi * rnd()
        ax, ay, sw, cw = -normal[1] / (2 * half), normal[0] / (2 * half), math.sin(turn), math.cos(turn)
        q = (ax * cw + ay * sw, ay * cw - ax * sw, half * sw, half * cw)
        sigma = 0.01 * math.exp(0.5 * math.sqrt(-2 * math.log(1 - rnd())) * math.cos(2 * math.pi * rnd()))
        size = (sigma, sigma * (0.3 + 0.7 * rnd()), sigma * 0.15)
        position.extend(p)
        rotation.extend(q)
        scale.extend(size)
        opacity.append(0.2 + 0.8 * rnd())
        sh[0].extend((c - 0.5) / SH0 + 0.3 * (rnd() - 0.5) for c in color)
        for k in range(1, 16):
            sh[k].extend((0.2 * (rnd() - 0.5), 0.2 * (rnd() - 0.5), 0.2 * (rnd() - 0.5)))
        rot = model.rotation_matrix(q)
        c = tuple(tuple(rot[a][b] * size[b] for b in range(3)) for a in range(3))
        xx, xy, yy = model.project_covariance(model.mul3(c, model.transposed(c)), view, model.transform(view, p), f, f)
        xx, yy = xx - model.LOW_PASS, yy - model.LOW_PASS
        dets.append(max(xx * yy - xy * xy, 0.0))
        traces.append(xx + yy)

    def overdraw(k: float) -> float:
        """Average layers per pixel with every sigma times k: a quad is 6 x 6 of its two one-sigma axes."""
        a, b, c = k ** 4, k * k * model.LOW_PASS, model.LOW_PASS ** 2
        return 36.0 * sum(math.sqrt(a * d + b * t + c) for d, t in zip(dets, traces)) / (width * height)
    lo, hi = 0.0, 1.0
    middle = sum(BENCH_OVERDRAW) / 2
    while overdraw(hi) < middle and hi < 1e6:
        lo, hi = hi, hi * 2
    for _ in range(12):
        k = (lo + hi) / 2
        lo, hi = (k, hi) if overdraw(k) < middle else (lo, k)
    k = (lo + hi) / 2
    value = overdraw(k)
    if not BENCH_OVERDRAW[0] <= value <= BENCH_OVERDRAW[1]:
        raise ValueError(f"average overdraw {value:.2f} outside {BENCH_OVERDRAW}")
    scale = array.array("f", (v * k for v in scale))

    d = Doc()
    d.doc.update(buffers=[], extensionsUsed=[EXT])
    blobs, at, att = [], 0, {}
    names = ["POSITION", PREFIX + "ROTATION", PREFIX + "SCALE", PREFIX + "OPACITY"]
    names += [f"{PREFIX}SH_DEGREE_{math.isqrt(i)}_COEF_{i - math.isqrt(i) ** 2}" for i in range(16)]
    for name, data in zip(names, [position, rotation, scale, opacity, *sh]):
        n = len(data) // count
        blob = data.tobytes()
        d.doc["bufferViews"].append({"buffer": 0, "byteOffset": at, "byteLength": len(blob), "target": 34962})
        a = {"bufferView": len(blobs), "componentType": FLOAT, "count": count, "type": {1: "SCALAR", 3: "VEC3", 4: "VEC4"}[n]}
        if name == "POSITION":
            a["min"], a["max"] = [min(data[i::3]) for i in range(3)], [max(data[i::3]) for i in range(3)]
        d.doc["accessors"].append(a)
        att[name] = len(blobs)
        blobs.append(blob)
        at += len(blob)
    d.doc["meshes"].append({"primitives": [{"attributes": att, "mode": 0,
                                            "extensions": {EXT: {"kernel": "ellipse", "colorSpace": SRGB}}}]})
    d.node(name="bench", mesh=0)
    d.camera(eye=(0.0, 0.0, 22.0), yfov=yfov)
    d.doc["buffers"] = [{"byteLength": at}]
    text = json.dumps(d.doc, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as out:
        out.write(struct.pack("<4sII", b"glTF", 2, 28 + len(text) + at) + struct.pack("<I4s", len(text), b"JSON") + text +
                  struct.pack("<I4s", at, b"BIN\0"))
        out.writelines(blobs)
    return value


def bench_spin(glb: Path) -> Path:
    """Writes <glb name>_spin.gltf next to `glb`: the same scene, its binary chunk read from the .glb, with the splat node
    turning once in 20 s about +Y. An animated bench poses every frame anew, so no frame can keep the order of the last
    one (with the still scene the CPU path sorts once)."""
    with open(glb, "rb") as f:
        head = f.read(20)
        length = struct.unpack_from("<I", head, 12)[0]
        doc = json.loads(f.read(length))
    start = 28 + length  # GLB header, JSON chunk, BIN chunk header
    for view in doc["bufferViews"]:
        view["byteOffset"] = view.get("byteOffset", 0) + start
    turn = [(0.0, math.sin(math.pi * k / 4), 0.0, math.cos(math.pi * k / 4)) for k in range(5)]
    blob = struct.pack("<5f", *(5.0 * k for k in range(5))) + b"".join(struct.pack("<4f", *q) for q in turn)
    doc["buffers"] = [{"uri": glb.name, "byteLength": glb.stat().st_size},
                      {"uri": "data:application/octet-stream;base64," + base64.b64encode(blob).decode(),
                       "byteLength": len(blob)}]
    views, accessors = len(doc["bufferViews"]), len(doc["accessors"])
    doc["bufferViews"] += [{"buffer": 1, "byteOffset": 0, "byteLength": 20}, {"buffer": 1, "byteOffset": 20, "byteLength": 80}]
    doc["accessors"] += [{"bufferView": views, "componentType": FLOAT, "count": 5, "type": "SCALAR", "min": [0.0], "max": [20.0]},
                         {"bufferView": views + 1, "componentType": FLOAT, "count": 5, "type": "VEC4"}]
    doc["animations"] = [{"name": "spin", "samplers": [{"input": accessors, "output": accessors + 1}],
                          "channels": [{"sampler": 0, "target": {"node": 0, "path": "rotation"}}]}]
    path = glb.with_name(glb.stem + "_spin.gltf")
    path.write_text(json.dumps(doc, indent=1) + "\n", encoding="utf-8", newline="\n")
    return path


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if a committed fixture is stale or missing")
    ap.add_argument("--bench", type=Path, metavar="DIR", help="write bench_1m.glb and bench_1m_spin.gltf into DIR and nothing else")
    args = ap.parse_args(argv)
    if args.bench:
        path = args.bench / "bench_1m.glb"
        try:
            value = bench(path)
        except ValueError as e:
            print(f"make_f06b_assets: {e}", file=sys.stderr)
            return 1
        print(f"make_f06b_assets: wrote {path} ({path.stat().st_size} bytes, average overdraw {value:.2f})")
        print(f"make_f06b_assets: wrote {bench_spin(path)}")
        return 0
    files = fixtures()
    present = {p.relative_to(OUT).as_posix(): p.read_bytes() for p in OUT.rglob("*") if p.is_file()} if OUT.is_dir() else {}
    if args.check:
        stale = sorted(rel for rel in files.keys() | present.keys() if files.get(rel) != present.get(rel))
        if stale:
            print("make_f06b_assets: stale, missing or not generated: " + ", ".join(stale) +
                  " (run python scripts/make_f06b_assets.py)", file=sys.stderr)
            return 1
        print(f"make_f06b_assets: {len(files)} fixtures up to date")
        return 0
    for rel, data in files.items():
        p = OUT / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    print(f"make_f06b_assets: wrote {len(files)} files under {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
