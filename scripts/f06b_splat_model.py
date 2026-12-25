"""Analytic model of KHR_gaussian_splatting (plan F6b Task 1): the reference images of the F6b golden gate.

glTF-Sample-Viewer 1.2.0 departs from the extension README in ways that change pixels (docs/superpowers/plans/
2026-12-22-f06b-splatting.md, "Findings"), so the gate compares the renderer with this renderer, written only from the
README at KhronosGroup/glTF da88a3bbbe168cc728eddf71fa5e1915cc2c0629 (extensions/2.0/Khronos/KHR_gaussian_splatting/
README.md) and the plan's Global Constraints. Standard library only, float64 except the sort key. Each step names its
README section:

  [Splat Reconstruction]  Sigma = M C C^T M^T, M = the upper 3x3 of the node's world matrix.
  [Splat Projection]      Sigma' = J W Sigma W^T J^T in pixels, + 0.3 px^2 on the diagonal (plan: the training
                          rasterizer's low-pass term, the one addition to the README).
  [Splat Lighting]        the SH direction normalize(mean - camera), rotated by the inverse of the node's rotation.
  [Calculating color from Spherical Harmonics]  the constants of the README, + 0.5, negative components clamped to 0.
  [Splat Composition]     alpha = opacity * exp(-d^2 / 2), cut at d > 3 (Mahalanobis); back to front by the camera
                          distance. All blending between splats happens in the splats' own colour space.

Sort key (plan, "Sort order"): d2 in float32 with every operation rounded, key = 0x7FFFFFFF - asuint(d2), ties by the
element index (instance order, then file order), so the order is the renderer's bit for bit.

Composite (plan Task 3): adjacent splat primitives (back to front by the distance to their world bounds centre) of one
colour space form a run; a run's premultiplied sum (C, A) goes over the image; a lin_rec709_display run is converted
with C / A -> pow(1 / 2.2) first. The image has the 8 bits of the renderer's target at every composite (_composite).
Splat primitives only: meshes and points of a file are not drawn, except the boxes and the pane that scene_image() is
given for the probes of the scene cases.

sample_viewer=True reproduces what @khronosgroup/gltf-viewer 1.2.0 does instead (dist/gltf-viewer.module.js, splat.vert,
splat.frag, splat_composite.frag, libs/mkkellogg-sort.worker.js): one layer per primitive, a sort by view depth in 32768
bins, a quad of +-3 sigma along the screen axes without the ellipse cut, alpha capped at 0.99 and dropped below 1 / 255,
splats whose 3 sigma exceeds half the smaller viewport side dropped, and a composite that decodes the premultiplied
colour and multiplies it by alpha again.

Camera: the first camera node of the file, else (the Khronos files) the port of engine/scene/FitCamera.cpp.

Usage:
    python scripts/f06b_splat_model.py --case one_splat --out one_splat.png --probes one_splat.json
        [--width 512] [--height 512] [--background 0.25,0.5,0.75] [--time 0] [--sample-viewer]
    python scripts/f06b_splat_model.py --values --out tests/unit/renderer/data/f06b_model_values.json
    python scripts/f06b_splat_model.py --golden tests/golden [--check]
--golden writes the model images ref/f06b/<case>.model.png and f06b/model_cases.json: the model cases, the scene cases with
probes and the Vulkan / D3D11 comparisons of the golden phase f06b (plan F6b Task 3). --check compares instead of writing.
--case is a fixture of tests/assets/f06b, a Khronos file of tests/assets/gltf-splat-tests (both without extension), or a
path. --probes writes at least four {name, x, y, rgba, tol} probes in flat regions of the image, for cases.json.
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
ASSETS = REPO / "tests" / "assets"
EXT = "KHR_gaussian_splatting"
PREFIX = EXT + ":"
SRGB, LINEAR = "srgb_rec709_display", "lin_rec709_display"
CUTOFF2 = 9.0           # README "3 sigma cut-off (Mahalanobis distance of 3 units)"
LOW_PASS = 0.3          # px^2 on the diagonal of Sigma' (plan Global Constraints)
FLT_MIN = 1.17549435e-38
FLT_MAX = 3.4028234663852886e38
NO_KEY = 0xFFFFFFFF
GAMMA = 2.2             # shaders/post/tonemap.hlsl linearTosRGB
DEFAULT_BACKGROUND = (0.25, 0.5, 0.75)

# README "Calculating color from Spherical Harmonics" / Appendix A: (constant, polynomial of the unit direction).
SH0 = 0.2820947917738781
SH_BASIS = (
    (SH0, lambda x, y, z: 1.0),
    (-0.4886025119029199, lambda x, y, z: y),
    (0.4886025119029199, lambda x, y, z: z),
    (-0.4886025119029199, lambda x, y, z: x),
    (1.092548430592079, lambda x, y, z: x * y),
    (-1.092548430592079, lambda x, y, z: y * z),
    (0.3153915652525200, lambda x, y, z: 2.0 * z * z - x * x - y * y),
    (-1.092548430592079, lambda x, y, z: x * z),
    (0.5462742152960395, lambda x, y, z: x * x - y * y),
    (-0.5900435899266435, lambda x, y, z: y * (3.0 * x * x - y * y)),
    (2.890611442640554, lambda x, y, z: x * y * z),
    (-0.4570457994644657, lambda x, y, z: y * (4.0 * z * z - x * x - y * y)),
    (0.3731763325901154, lambda x, y, z: z * (2.0 * z * z - 3.0 * x * x - 3.0 * y * y)),
    (-0.4570457994644657, lambda x, y, z: x * (4.0 * z * z - x * x - y * y)),
    (1.445305721320277, lambda x, y, z: z * (x * x - y * y)),
    (-0.5900435899266435, lambda x, y, z: x * (x * x - 3.0 * y * y)),
)


# --- small linear algebra: 4x4 matrices are row-major tuples of 16 --------------------------------------------------

IDENTITY = (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0)


def mul(a, b):
    return tuple(sum(a[r * 4 + k] * b[k * 4 + c] for k in range(4)) for r in range(4) for c in range(4))


def upper(m):
    return ((m[0], m[1], m[2]), (m[4], m[5], m[6]), (m[8], m[9], m[10]))


def transform(m, p):
    return tuple(m[r * 4] * p[0] + m[r * 4 + 1] * p[1] + m[r * 4 + 2] * p[2] + m[r * 4 + 3] for r in range(3))


def mul3(a, b):
    return tuple(tuple(sum(a[r][k] * b[k][c] for k in range(3)) for c in range(3)) for r in range(3))


def transposed(a):
    return tuple(zip(*a))


def det3(a):
    return (a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
            a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]))


def inverse3(a):
    d = det3(a)
    return tuple(tuple((a[(c + 1) % 3][(r + 1) % 3] * a[(c + 2) % 3][(r + 2) % 3] -
                        a[(c + 1) % 3][(r + 2) % 3] * a[(c + 2) % 3][(r + 1) % 3]) / d for c in range(3))
                 for r in range(3))


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def normalize(a):
    n = math.sqrt(dot(a, a))
    return (a[0] / n, a[1] / n, a[2] / n) if n > 0.0 else (0.0, 0.0, 0.0)


def rotation_matrix(q):
    """The 3x3 rotation of a glTF quaternion (x, y, z, w), as the README's C without the scale."""
    x, y, z, w = q
    return ((1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)),
            (2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)),
            (2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)))


def trs(t, q, s):
    r = rotation_matrix(q)
    return (r[0][0] * s[0], r[0][1] * s[1], r[0][2] * s[2], t[0], r[1][0] * s[0], r[1][1] * s[1], r[1][2] * s[2], t[1],
            r[2][0] * s[0], r[2][1] * s[1], r[2][2] * s[2], t[2], 0.0, 0.0, 0.0, 1.0)


def f32(x: float) -> float:
    """x rounded to float32 (overflow -> infinity)."""
    try:
        return struct.unpack("<f", struct.pack("<f", x))[0]
    except OverflowError:
        return math.copysign(math.inf, x)


# --- glTF ------------------------------------------------------------------------------------------------------------

_COMPONENTS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
_FORMAT = {5120: "b", 5121: "B", 5122: "h", 5123: "H", 5125: "I", 5126: "f"}
_NORM = {5120: 127.0, 5121: 255.0, 5122: 32767.0, 5123: 65535.0}


class Gltf:
    """A .gltf (data URIs or files beside it) or .glb: .doc is the JSON."""

    def __init__(self, path: Path):
        data = Path(path).read_bytes()
        binary = b""
        if data[:4] == b"glTF":
            size = struct.unpack_from("<I", data, 12)[0]
            self.doc = json.loads(data[20:20 + size])
            at = 20 + size
            if at + 8 <= len(data):
                binary = data[at + 8:at + 8 + struct.unpack_from("<I", data, at)[0]]
        else:
            self.doc = json.loads(data)
        self.buffers = []
        for b in self.doc.get("buffers", []):
            uri = b.get("uri")
            if uri is None:
                self.buffers.append(binary)
            elif uri.startswith("data:"):
                self.buffers.append(base64.b64decode(uri.split(",", 1)[1]))
            else:
                self.buffers.append((Path(path).parent / uri).read_bytes())

    def accessor(self, index: int) -> list[tuple]:
        """The elements as tuples of floats (normalized integers decoded, sparse values applied)."""
        a = self.doc["accessors"][index]
        n = _COMPONENTS[a["type"]]
        fmt = "<" + str(n) + _FORMAT[a["componentType"]]
        size = struct.calcsize(fmt)
        out = [(0.0,) * n] * a["count"]
        if "bufferView" in a:
            v = self.doc["bufferViews"][a["bufferView"]]
            buf = self.buffers[v["buffer"]]
            at, stride = v.get("byteOffset", 0) + a.get("byteOffset", 0), v.get("byteStride", size)
            out = [struct.unpack_from(fmt, buf, at + i * stride) for i in range(a["count"])]
        if "sparse" in a:
            s = a["sparse"]
            iv, vv = (self.doc["bufferViews"][s[k]["bufferView"]] for k in ("indices", "values"))
            ifmt = "<" + _FORMAT[s["indices"]["componentType"]]
            for k in range(s["count"]):
                i = struct.unpack_from(ifmt, self.buffers[iv["buffer"]], iv.get("byteOffset", 0) +
                                       s["indices"].get("byteOffset", 0) + k * struct.calcsize(ifmt))[0]
                out[i] = struct.unpack_from(fmt, self.buffers[vv["buffer"]], vv.get("byteOffset", 0) +
                                            s["values"].get("byteOffset", 0) + k * size)
        if a.get("normalized"):
            d = _NORM[a["componentType"]]
            out = [tuple(max(c / d, -1.0) for c in e) for e in out]
        return out


class Cloud:
    """One splat primitive with the loader's value rules (engine/asset/Splats.cpp)."""

    def __init__(self, gltf: Gltf, prim: dict):
        att = prim["attributes"]
        space = prim["extensions"][EXT]["colorSpace"]
        self.color_space = SRGB if space == SRGB else LINEAR
        position = gltf.accessor(att["POSITION"])
        order = [int(i[0]) for i in gltf.accessor(prim["indices"])] if "indices" in prim else range(len(position))
        rotation = gltf.accessor(att[PREFIX + "ROTATION"])
        scale = gltf.accessor(att[PREFIX + "SCALE"])
        opacity = gltf.accessor(att[PREFIX + "OPACITY"])
        self.degree = 0
        while self.degree < 3 and f"{PREFIX}SH_DEGREE_{self.degree + 1}_COEF_0" in att:
            self.degree += 1
        sh = [gltf.accessor(att[f"{PREFIX}SH_DEGREE_{l}_COEF_{n}"])
              for l in range(self.degree + 1) for n in range(2 * l + 1)]
        self.position, self.rotation, self.scale, self.opacity, self.sh = [], [], [], [], []
        kept = []
        for i in order:
            values = [*position[i], *rotation[i], *scale[i], *opacity[i], *(c for s in sh for c in s[i])]
            if all(math.isfinite(v) for v in values):
                q = rotation[i]
                n = math.sqrt(sum(c * c for c in q))
                self.position.append(tuple(min(max(c, -1e15), 1e15) for c in position[i]))
                self.rotation.append(tuple(c / n for c in q) if n >= 1e-6 else (0.0, 0.0, 0.0, 1.0))
                self.scale.append(tuple(min(max(c, 0.0), 1e15) for c in scale[i]))
                self.opacity.append(min(max(opacity[i][0], 0.0), 1.0))
                self.sh.append([tuple(min(max(c, -65504.0), 65504.0) for c in s[i]) for s in sh])
                kept.append(self.position[-1])
            else:  # dropped
                self.position.append((0.0, 0.0, 0.0))
                self.rotation.append((0.0, 0.0, 0.0, 1.0))
                self.scale.append((0.0, 0.0, 0.0))
                self.opacity.append(0.0)
                self.sh.append([(0.0, 0.0, 0.0)] * len(sh))
        lo, hi = ([f(p[k] for p in kept) for k in range(3)] if kept else [0.0] * 3 for f in (min, max))
        self.center = tuple((a + b) * 0.5 for a, b in zip(lo, hi))
        self.centroid = tuple(sum(p[k] for p in self.position) / max(len(self.position), 1) for k in range(3))

    def covariance(self, i: int):
        """[Splat Reconstruction] C C^T with C = R diag(scale)."""
        r, s = rotation_matrix(self.rotation[i]), self.scale[i]
        c = tuple(tuple(r[a][b] * s[b] for b in range(3)) for a in range(3))
        return mul3(c, transposed(c))


# --- animation, node hierarchy --------------------------------------------------------------------------------------

def _sample(times, values, interpolation: str, t: float, rotation: bool):
    if t <= times[0]:
        return values[0]
    if t >= times[-1]:
        return values[-1]
    k = max(i for i in range(len(times)) if times[i] <= t)
    if interpolation == "STEP":
        return values[k]
    a, b, u = values[k], values[k + 1], (t - times[k]) / (times[k + 1] - times[k])
    if not rotation:
        return tuple(x + (y - x) * u for x, y in zip(a, b))
    d = sum(x * y for x, y in zip(a, b))
    if d < 0.0:
        b, d = tuple(-y for y in b), -d
    if d > 0.9999999:
        q = tuple(x + (y - x) * u for x, y in zip(a, b))
    else:
        w = math.acos(d)
        q = tuple((x * math.sin((1 - u) * w) + y * math.sin(u * w)) / math.sin(w) for x, y in zip(a, b))
    n = math.sqrt(sum(c * c for c in q))
    return tuple(c / n for c in q)


def posed_nodes(gltf: Gltf, time: float | None) -> list[dict]:
    """Copies of the nodes with every animation applied at `time` (looped over each animation's length, LINEAR and STEP);
    time None = the rest pose. KHR_animation_pointer: node visibility only."""
    nodes = [dict(n) for n in gltf.doc.get("nodes", [])]
    for n in nodes:
        n["visible"] = n.get("extensions", {}).get("KHR_node_visibility", {}).get("visible", True)
    if time is None:
        return nodes
    for anim in gltf.doc.get("animations", []):
        length = max(gltf.accessor(s["input"])[-1][0] for s in anim["samplers"])
        t = math.fmod(time, length) if length > 0 else 0.0
        for ch in anim["channels"]:
            s, target = anim["samplers"][ch["sampler"]], ch["target"]
            interpolation = s.get("interpolation", "LINEAR")
            if interpolation == "CUBICSPLINE":
                raise ValueError("CUBICSPLINE is not modelled")
            value = _sample([k[0] for k in gltf.accessor(s["input"])], gltf.accessor(s["output"]), interpolation, t,
                            target["path"] == "rotation")
            if target["path"] == "pointer":
                parts = target["extensions"]["KHR_animation_pointer"]["pointer"].split("/")
                if parts[1] != "nodes" or parts[3:] != ["extensions", "KHR_node_visibility", "visible"]:
                    raise ValueError("animation pointer not modelled: " + "/".join(parts))
                nodes[int(parts[2])]["visible"] = value[0] != 0.0
            else:
                nodes[target["node"]][target["path"]] = value
    return nodes


def local_matrix(node: dict):
    if "matrix" in node:
        return tuple(node["matrix"][c * 4 + r] for r in range(4) for c in range(4))
    return trs(node.get("translation", (0, 0, 0)), node.get("rotation", (0, 0, 0, 1)), node.get("scale", (1, 1, 1)))


def world_nodes(gltf: Gltf, nodes: list[dict]):
    """(node index, world matrix, visible) of the default scene, depth first."""
    scenes = gltf.doc.get("scenes", [])
    out = []
    stack = [(n, IDENTITY, True) for n in reversed(scenes[gltf.doc.get("scene", 0)].get("nodes", []) if scenes else [])]
    while stack:
        i, parent, visible = stack.pop()
        world, visible = mul(parent, local_matrix(nodes[i])), visible and nodes[i]["visible"]
        out.append((i, world, visible))
        stack.extend((c, world, visible) for c in reversed(nodes[i].get("children", [])))
    return out


def instance_matrices(gltf: Gltf, node: dict):
    ext = node.get("extensions", {}).get("EXT_mesh_gpu_instancing")
    if not ext:
        return [IDENTITY]
    a = {k: gltf.accessor(v) for k, v in ext["attributes"].items()}
    count = min(len(v) for v in a.values())
    return [trs(a["TRANSLATION"][i] if "TRANSLATION" in a else (0, 0, 0),
                a["ROTATION"][i] if "ROTATION" in a else (0, 0, 0, 1), a["SCALE"][i] if "SCALE" in a else (1, 1, 1))
            for i in range(count)]


# --- camera ----------------------------------------------------------------------------------------------------------

class Camera:
    """A perspective camera; aspect None = the image's. zfar 0 = infinite."""

    def __init__(self, position, target, up=(0.0, 1.0, 0.0), yfov=math.pi / 4, znear=0.01, zfar=0.0, aspect=None):
        self.position, self.target, self.up = tuple(position), tuple(target), tuple(up)
        self.yfov, self.znear, self.zfar, self.aspect = yfov, znear, zfar, aspect

    def view(self):
        """Right-handed look-at, the camera looks down -Z (engine/scene/Math.h lookAt)."""
        z = normalize(sub(self.position, self.target))
        x = normalize(cross(self.up, z))
        y = cross(z, x)
        return (*x, -dot(x, self.position), *y, -dot(y, self.position), *z, -dot(z, self.position), 0.0, 0.0, 0.0, 1.0)


def fit_camera(gltf: Gltf, aspect: float, yfov: float = 0.785398163) -> Camera:
    """engine/scene/FitCamera.cpp over the extents of Scene.cpp instantiate (rest pose, the POSITION accessors' min / max
    of every mesh primitive: world box -> centre +- half diagonal)."""
    nodes = posed_nodes(gltf, None)
    lo, hi = [math.inf] * 3, [-math.inf] * 3
    for i, world, _ in world_nodes(gltf, nodes):
        if "mesh" not in nodes[i]:
            continue
        for inst in instance_matrices(gltf, nodes[i]):
            m = mul(world, inst)
            for prim in gltf.doc["meshes"][nodes[i]["mesh"]]["primitives"]:
                a = gltf.doc["accessors"][prim["attributes"]["POSITION"]]
                if "min" in a and "max" in a and not a.get("normalized"):
                    mn, mx = a["min"], a["max"]
                else:
                    p = gltf.accessor(prim["attributes"]["POSITION"])
                    mn, mx = ([f(e[k] for e in p) for k in range(3)] for f in (min, max))
                corners = [transform(m, (x, y, z)) for x in (mn[0], mx[0]) for y in (mn[1], mx[1])
                           for z in (mn[2], mx[2])]
                bmin, bmax = ([f(c[k] for c in corners) for k in range(3)] for f in (min, max))
                centre = [(a_ + b_) / 2 for a_, b_ in zip(bmin, bmax)]
                radius = math.dist(bmax, centre)
                lo = [min(l, c - radius) for l, c in zip(lo, centre)]
                hi = [max(h, c + radius) for h, c in zip(hi, centre)]
    if not all(map(math.isfinite, lo + hi)):
        lo, hi = [0.0] * 3, [0.0] * 3
    axis = max(hi[0] - lo[0], hi[1] - lo[1])
    distance = max(axis / 2 / math.tan(yfov * aspect / 2), axis / 2 / math.tan(yfov / 2))
    if not (distance > 0.0 and math.isfinite(distance)):
        distance = 1.0
    target = [(a + b) / 2 for a, b in zip(lo, hi)]
    longest = 10.0 * math.dist(lo, hi) or 10.0 * distance
    zfar = distance + longest * 0.6
    return Camera((target[0], target[1], target[2] + distance), target, (0.0, 1.0, 0.0), yfov,
                  max(distance - longest * 0.6, zfar / 10000.0), zfar)


def scene_camera(gltf: Gltf, aspect: float, time: float = 0.0) -> Camera:
    """The file's first camera node (Renderer::sceneCamera), else fit_camera."""
    nodes = posed_nodes(gltf, time)
    for i, world, _ in world_nodes(gltf, nodes):
        if "camera" in nodes[i]:
            c = gltf.doc["cameras"][nodes[i]["camera"]]["perspective"]
            position = (world[3], world[7], world[11])
            forward, up = normalize((-world[2], -world[6], -world[10])), normalize((world[1], world[5], world[9]))
            return Camera(position, tuple(p + f for p, f in zip(position, forward)), up, c["yfov"], c["znear"],
                          c.get("zfar", 0.0), c.get("aspectRatio"))
    return fit_camera(gltf, aspect)


# --- one splat -------------------------------------------------------------------------------------------------------

def camera_distance2(world, p, camera_position) -> float:
    """The squared camera distance in float32, every operation rounded in the plan's order. `world` row-major."""
    def axis(r):
        m, q = [f32(v) for v in world[r * 4:r * 4 + 4]], [f32(v) for v in p]
        s = f32(f32(m[0] * q[0]) + f32(m[1] * q[1]))
        return f32(f32(f32(s + f32(m[2] * q[2])) + m[3]) - f32(camera_position[r]))
    d = [axis(r) for r in range(3)]
    return f32(f32(f32(d[0] * d[0]) + f32(d[1] * d[1])) + f32(d[2] * d[2]))


def splat_key(world, p, camera_position) -> int:
    d2 = camera_distance2(world, p, camera_position)
    if not math.isfinite(d2):
        return NO_KEY
    return 0x7FFFFFFF - struct.unpack("<I", struct.pack("<f", d2 if d2 >= FLT_MIN else 0.0))[0]


def sh_color(coefficients, direction):
    """The splat colour for the unit direction (local space): SH sum + 0.5, negative components clamped to 0."""
    c = [0.5, 0.5, 0.5]
    for (k, basis), rgb in zip(SH_BASIS, coefficients):
        w = k * basis(*direction)
        for i in range(3):
            c[i] += w * rgb[i]
    return tuple(max(v, 0.0) for v in c)


def project_covariance(sigma, view, mean_view, fx, fy):
    """[Splat Projection] (xx, xy, yy) of Sigma' in pixels, y down. mean_view looks down -Z; fx, fy in pixels."""
    x, y, z = mean_view
    j = ((-fx / z, 0.0, fx * x / (z * z)), (0.0, fy / z, -fy * y / (z * z)))
    w = upper(view)
    t = tuple(tuple(sum(j[r][k] * w[k][c] for k in range(3)) for c in range(3)) for r in range(2))
    ts = tuple(tuple(sum(t[r][k] * sigma[k][c] for k in range(3)) for c in range(3)) for r in range(2))
    return (sum(ts[0][k] * t[0][k] for k in range(3)) + LOW_PASS, sum(ts[0][k] * t[1][k] for k in range(3)),
            sum(ts[1][k] * t[1][k] for k in range(3)) + LOW_PASS)


class Projected:
    """A splat on the image: mean (pixels, y down), Sigma' (xx, xy, yy), opacity, colour (splat space)."""

    __slots__ = ("mean", "cov", "opacity", "color")

    def __init__(self, mean, cov, opacity, color):
        self.mean, self.cov, self.opacity, self.color = mean, cov, opacity, color


class Item:
    """A visible splat primitive instance."""

    def __init__(self, cloud: Cloud, world, camera: Camera):
        self.cloud, self.world = cloud, world
        m = upper(world)
        lengths = [math.sqrt(sum(m[r][c] ** 2 for r in range(3))) for c in range(3)]
        self.drawable = all(0.0 < v < math.inf for v in lengths) and abs(det3(m)) >= 1e-20
        self.sh_rotation = (inverse3(tuple(tuple(m[r][c] / lengths[c] for c in range(3)) for r in range(3)))
                            if self.drawable else None)
        d = sub(transform(world, cloud.center), camera.position)
        self.distance = math.sqrt(dot(d, d))

    def project(self, i: int, camera: Camera, view, width: int, height: int) -> Projected | None:
        if not self.drawable or self.cloud.opacity[i] == 0.0:
            return None
        mean = transform(self.world, self.cloud.position[i])
        v = transform(view, mean)
        if -v[2] < camera.znear or (camera.zfar and -v[2] > camera.zfar):
            return None
        f = 1.0 / math.tan(camera.yfov / 2)
        fx, fy = f / (camera.aspect or width / height) * width / 2, f * height / 2
        m = upper(self.world)
        sigma = mul3(mul3(m, self.cloud.covariance(i)), transposed(m))
        direction = normalize(sub(mean, camera.position))
        local = tuple(dot(row, direction) for row in self.sh_rotation)
        return Projected((width / 2 - fx * v[0] / v[2], height / 2 + fy * v[1] / v[2]),
                         project_covariance(sigma, view, v, fx, fy), self.cloud.opacity[i],
                         sh_color(self.cloud.sh[i], normalize(local)))


def splat_items(gltf: Gltf, camera: Camera, time: float = 0.0) -> list[Item]:
    """The visible splat primitives in scene order (depth first, instances in order, primitives in order)."""
    nodes, clouds, out = posed_nodes(gltf, time), {}, []
    for i, world, visible in world_nodes(gltf, nodes):
        if "mesh" not in nodes[i]:
            continue
        for inst in instance_matrices(gltf, nodes[i]):
            for p, prim in enumerate(gltf.doc["meshes"][nodes[i]["mesh"]]["primitives"]):
                if visible and EXT in prim.get("extensions", {}):
                    key = (nodes[i]["mesh"], p)
                    if key not in clouds:
                        clouds[key] = Cloud(gltf, prim)
                    out.append(Item(clouds[key], mul(world, inst), camera))
                    out[-1].source = key  # (mesh, primitive)
    return out


# --- image -----------------------------------------------------------------------------------------------------------

def blend_splat(layer, width: int, height: int, s: Projected, sample_viewer: bool = False, hidden=None) -> None:
    """The splat over the premultiplied float layer [r, g, b, a] * width * height, evaluated at pixel centres. hidden:
    per pixel, whether something opaque lies in front of the splat's centre (None: nothing does)."""
    xx, xy, yy = s.cov
    det = xx * yy - xy * xy
    if not (det > 0.0 and math.isfinite(det)):
        return
    ex, ey = 3.0 * math.sqrt(xx), 3.0 * math.sqrt(yy)   # the bounding box of the 3 sigma ellipse
    if sample_viewer and max(ex, ey) > min(width, height) * 0.5:
        return
    x0, x1 = max(math.ceil(s.mean[0] - ex - 0.5), 0), min(math.floor(s.mean[0] + ex - 0.5), width - 1)
    y0, y1 = max(math.ceil(s.mean[1] - ey - 0.5), 0), min(math.floor(s.mean[1] + ey - 0.5), height - 1)
    a, b, c = yy / det, -xy / det, xx / det
    r, g, bl = s.color
    exp, opacity = math.exp, s.opacity
    for y in range(y0, y1 + 1):
        dy = y + 0.5 - s.mean[1]
        for x in range(x0, x1 + 1):
            dx = x + 0.5 - s.mean[0]
            m2 = a * dx * dx + 2.0 * b * dx * dy + c * dy * dy
            if hidden and hidden[y * width + x]:
                continue
            if sample_viewer:
                alpha = min(0.99, exp(-0.5 * m2) * opacity)
                if alpha < 1.0 / 255.0:
                    continue
            elif m2 > CUTOFF2:
                continue
            else:
                alpha = exp(-0.5 * m2) * opacity
            at, t = (y * width + x) * 4, 1.0 - alpha
            layer[at] = r * alpha + layer[at] * t
            layer[at + 1] = g * alpha + layer[at + 1] * t
            layer[at + 2] = bl * alpha + layer[at + 2] * t
            layer[at + 3] = alpha + layer[at + 3] * t


def runs(items: list[Item]) -> list[list[int]]:
    """Item indices per run, in draw order; inside a run in scene order (the element index of the sort)."""
    order = sorted(range(len(items)), key=lambda i: -items[i].distance)  # stable
    out: list[list[int]] = []
    for i in order:
        if out and items[out[-1][0]].cloud.color_space == items[i].cloud.color_space:
            out[-1].append(i)
        else:
            out.append([i])
    return [sorted(r) for r in out]


def splat_order(items: list[Item], run: list[int], camera: Camera) -> list[tuple[int, int]]:
    """(item, splat) of a run, back to front."""
    elements = [(i, k) for i in run for k in range(len(items[i].cloud.position))]
    return sorted(elements, key=lambda e: splat_key(items[e[0]].world, items[e[0]].cloud.position[e[1]],
                                                    camera.position))  # stable


def viewer_order(item: Item, view) -> list[int]:
    """mkkellogg-sort.worker.js: view depth x 4096 in 32768 bins, far bins first, descending index inside a bin."""
    m = mul(view, item.world)
    row = [f32(-m[8 + k]) for k in range(3)]
    d = [int(f32(f32(f32(row[0] * p[0]) + f32(row[1] * p[1])) + f32(row[2] * p[2])) * 4096.0)
         for p in item.cloud.position]
    span = max(d) - min(d)
    scale = f32(32767.0 / span) if span else 0.0
    bins = [int(f32((v - min(d)) * scale)) for v in d]
    return sorted(range(len(d)), key=lambda i: (-bins[i], -i))


def layers(gltf: Gltf, width: int, height: int, camera: Camera, time: float = 0.0, sample_viewer: bool = False):
    """The premultiplied float layers [r, g, b, a] * width * height with their colour space, in composite order."""
    items, view = splat_items(gltf, camera, time), camera.view()
    if sample_viewer:
        depth = {id(it): transform(view, transform(it.world, it.cloud.centroid))[2] for it in items}
        plan = [(it.cloud.color_space, [(it, k) for k in viewer_order(it, view)])
                for it in sorted(items, key=lambda it: depth[id(it)]) if it.drawable]
    else:
        plan = [(items[r[0]].cloud.color_space, [(items[i], k) for i, k in splat_order(items, r, camera)])
                for r in runs(items)]
    for space, elements in plan:
        layer = [0.0] * (width * height * 4)
        for item, k in elements:
            s = item.project(k, camera, view, width, height)
            if s:
                blend_splat(layer, width, height, s, sample_viewer)
        yield space, layer


def to_unorm(v: float) -> int:
    """[0, 1] -> 0..255, nearest; a tie goes down, as the RTX 3070 Ti stores the 0.5 of DEFAULT_BACKGROUND (127.5 -> 127)."""
    return min(max(math.ceil(v * 255.0 - 0.5), 0), 255)


def unorm(v: float) -> float:
    return to_unorm(v) / 255.0


def _composite(image, layer, space: str) -> None:
    """The run over the gamma-encoded image: the offscreen RGBA8_UNORM target. A fixed-function blend into it clamps the
    source colour and alpha to [0, 1], keeps them at the target's precision, and stores the result in 8 bits. `image` holds
    n / 255."""
    for at in range(0, len(layer), 4):
        a = layer[at + 3]
        if a <= 0.0:
            continue
        for k in range(3):
            c = layer[at + k]
            if space == LINEAR:
                c = (c / a) ** (1.0 / GAMMA) * a
            image[at + k] = unorm(unorm(c) + image[at + k] * (1.0 - unorm(a)))
        image[at + 3] = unorm(unorm(a) + image[at + 3] * (1.0 - unorm(a)))


def _composite_viewer(image, layer, space: str) -> None:
    """splat_composite.frag: the premultiplied colour is clamped, decoded and multiplied by alpha again (SRC_ALPHA) over
    the linear image."""
    for at in range(0, len(layer), 4):
        a = layer[at + 3]
        rgb = layer[at:at + 3]
        if max(rgb) * a < 1.0 / 255.0:
            continue
        for k in range(3):
            c = min(max(rgb[k], 0.0), 1.0)
            if space == SRGB:
                c = c ** GAMMA
            image[at + k] = c * a + image[at + k] * (1.0 - a)


def render(gltf: Gltf, width: int, height: int, camera: Camera | None = None, background=DEFAULT_BACKGROUND,
           time: float = 0.0, sample_viewer: bool = False) -> list[bytes]:
    """The image as `height` rows of RGBA8. `background`: display values (r.Background.Color)."""
    camera = camera or scene_camera(gltf, width / height, time)
    start = [c ** GAMMA for c in background] if sample_viewer else [unorm(c) for c in background]
    image = [*start, 1.0] * (width * height)
    for space, layer in layers(gltf, width, height, camera, time, sample_viewer):
        (_composite_viewer if sample_viewer else _composite)(image, layer, space)
    out = bytearray(len(image))
    for i, v in enumerate(image):
        if sample_viewer and i % 4 != 3:
            v = v ** (1.0 / GAMMA)
        out[i] = to_unorm(v)
    return [bytes(out[y * width * 4:(y + 1) * width * 4]) for y in range(height)]


# --- output ----------------------------------------------------------------------------------------------------------

def png(rows: list[bytes]) -> bytes:
    """An RGBA PNG with stored deflate blocks: the bytes do not depend on the zlib build."""
    import zlib
    raw = b"".join(b"\0" + r for r in rows)
    z = bytearray(b"\x78\x01")
    for i in range(0, len(raw), 65535):
        part = raw[i:i + 65535]
        z += bytes([i + 65535 >= len(raw)]) + struct.pack("<HH", len(part), len(part) ^ 0xFFFF) + part
    z += struct.pack(">I", zlib.adler32(raw))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    header = struct.pack(">IIBBBBB", len(rows[0]) // 4, len(rows), 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", bytes(z)) + chunk(b"IEND", b"")


def probes(rows: list[bytes], background, count: int = 5, tol: int = 3, known=None) -> list[dict]:
    """At least four points where the 3x3 neighbourhood is flat (each channel within tol): the strongest differences from
    the background, at least 1 / 16 of the image apart, plus one background point when there is one. known[y][x] False:
    the pixel's colour is not known, no probe has it in its neighbourhood."""
    height, width = len(rows), len(rows[0]) // 4
    bg = [to_unorm(c) for c in background]
    found, empty = [], None
    for y in range(1, height - 1):
        for x in range(1, width - 1):
            if known and not all(known[y + j][x + i] for j in (-1, 0, 1) for i in (-1, 0, 1)):
                continue
            p = rows[y][x * 4:x * 4 + 3]
            around = [rows[y + j][(x + i) * 4 + k] - p[k] for j in (-1, 0, 1) for i in (-1, 0, 1) for k in range(3)]
            if max(map(abs, around)) > tol:
                continue
            d = sum(abs(a - b) for a, b in zip(p, bg))
            if d == 0:
                empty = empty or (x, y)
            else:
                found.append((-d, y, x))
    chosen: list[tuple[int, int]] = []
    for spacing in (width / 16, width / 64, 2.0):
        for _, y, x in sorted(found):
            if len(chosen) >= count - 1:
                break
            if all(max(abs(x - a), abs(y - b)) >= spacing for a, b in chosen):
                chosen.append((x, y))
    out = [{"name": f"model splat {i}", "x": x, "y": y, "rgba": list(rows[y][x * 4:x * 4 + 4]), "tol": tol}
           for i, (x, y) in enumerate(chosen)]
    if empty:
        out.append({"name": "model background", "x": empty[0], "y": empty[1],
                    "rgba": list(rows[empty[1]][empty[0] * 4:empty[0] * 4 + 4]), "tol": tol})
    return out


# --- the golden phase f06b (plan Task 3) ------------------------------------------------------------------------------

GOLDEN_SIZE = 512
MODEL_CASES = ("one_splat", "sh1", "sh2", "sh3", "quantized", "lin_colorspace", "srgb_and_lin", "two_clouds_interleaved",
               "close_splat", "Blending", "Depths", "RotationsX", "RotationsY", "RotationsZ", "Scales", "ScaledScales",
               "ShGrid", "MixedDegrees")
UNLIT_BOX, UNLIT_PANE = (0.8, 0.6, 0.1), (0.1, 0.3, 0.9, 0.5)  # make_f06b_assets.py opaque_overlap, cloud_glass_cloud
# (case, file, time, boxes, pane, tonemapper off, what the probes check). A box is (min, max, linear unlit colour or None =
# lit: only pixels whose colour does not depend on it are probed), the pane (half size, linear unlit colour) lies in z = 0.
SCENE_CASES = (
    ("MeshInSplats", "MeshInSplats", 0.0, (((0.0,) * 3, (5.0,) * 3, None),), None, False,
     "the opaque box hides the splats behind it"),
    ("SplatsInMesh", "SplatsInMesh", 0.0, (((0.0,) * 3, (20.0,) * 3, None),), None, False,
     "only splats with their centre in front of the box are visible"),
    ("opaque_overlap", "opaque_overlap", 0.0, (((-0.4,) * 3, (0.4,) * 3, UNLIT_BOX),), None, True,
     "an opaque box halfway inside a cloud, depth-tested at the splat centres"),
    ("cloud_glass_cloud", "cloud_glass_cloud", 0.0, (), (1.0, UNLIT_PANE), True,
     "a BLEND pane covers the far cloud and not the near one"),
    ("instanced", "instanced", 0.0, (), None, False, "EXT_mesh_gpu_instancing"),
    ("required", "required", 0.0, (), None, False, "extensionsRequired"),
    ("node_anim.t0.5", "node_anim", 0.5, (), None, False, "an animated node, KHR_node_visibility on"),
    ("node_anim.t1.25", "node_anim", 1.25, (), None, False, "the same with the second node hidden"),
    ("Animated.t1", "Animated", 1.0, (), None, False, "translation, rotation and scale animations"),
    ("Animated.t3", "Animated", 3.0, (), None, False, "translation, rotation and scale animations"),
)


def rays(camera: Camera, width: int, height: int):
    """Per pixel centre, the world direction whose view depth is 1."""
    view = camera.view()
    x, y, z = view[0:3], view[4:7], view[8:11]
    ty = math.tan(camera.yfov / 2)
    tx = ty * (camera.aspect or width / height)
    for j in range(height):
        v = (1.0 - 2.0 * (j + 0.5) / height) * ty
        for i in range(width):
            u = (2.0 * (i + 0.5) / width - 1.0) * tx
            yield tuple(x[k] * u + y[k] * v - z[k] for k in range(3))


def box_depth(origin, direction, lo, hi) -> float:
    """The view depth at which the ray enters the box; infinity when it misses."""
    near, far = 0.0, math.inf
    for o, d, a, b in zip(origin, direction, lo, hi):
        if abs(d) < 1e-12:
            if not a <= o <= b:
                return math.inf
            continue
        t0, t1 = sorted(((a - o) / d, (b - o) / d))
        near, far = max(near, t0), min(far, t1)
    return near if near < far else math.inf


def scene_image(gltf: Gltf, size: int, camera: Camera, time: float, boxes, pane, lit) -> list[bytes]:
    """render() plus opaque boxes and one blended pane in the plane z = 0 (display-space blending, no tonemapper), one
    colour space only. `lit` replaces the colour of a box without one."""
    view, items = camera.view(), splat_items(gltf, camera, time)
    pixels = list(rays(camera, size, size)) if boxes or pane else []
    nearest = [math.inf] * (size * size)
    image = [*map(unorm, DEFAULT_BACKGROUND), 1.0] * (size * size)
    for lo, hi, color in boxes:
        shown = tuple(unorm(c ** (1.0 / GAMMA)) for c in color) if color else lit
        for i, d in enumerate(pixels):
            t = box_depth(camera.position, d, lo, hi)
            if t < nearest[i]:
                nearest[i] = t
                image[i * 4:i * 4 + 3] = shown
    # The pane is a blend item: the clouds farther than its centre come first (plan Task 3 "Runs").
    order = [[i for i, it in enumerate(items)]]
    if pane:
        at = math.sqrt(dot(camera.position, camera.position))
        order = [[i for i, it in enumerate(items) if it.distance > at], [i for i, it in enumerate(items) if it.distance <= at]]
    for part, run in enumerate(order):
        if part == 1:
            half, (*rgb, alpha) = pane
            for i, d in enumerate(pixels):
                t = -camera.position[2] / d[2] if d[2] else -1.0
                if 0.0 < t < nearest[i] and all(abs(camera.position[k] + d[k] * t) <= half for k in (0, 1)):
                    for k in range(3):
                        image[i * 4 + k] = unorm(rgb[k] ** (1.0 / GAMMA) * alpha + image[i * 4 + k] * (1.0 - alpha))
        layer = [0.0] * (size * size * 4)
        for i, k in splat_order(items, run, camera):
            s = items[i].project(k, camera, view, size, size)
            if s:
                depth = -transform(view, transform(items[i].world, items[i].cloud.position[k]))[2]
                blend_splat(layer, size, size, s, hidden=[t < depth for t in nearest] if boxes else None)
        _composite(image, layer, SRGB)
    out = bytes(map(to_unorm, image))
    return [out[y * size * 4:(y + 1) * size * 4] for y in range(size)]


def golden_case(name: str) -> tuple[bytes | None, list[dict]]:
    """(the model PNG of a model case, its probes); a scene case has probes only."""
    scene = {c[0]: c for c in SCENE_CASES}.get(name)
    if not scene:
        rows = render(Gltf(find_case(name)), GOLDEN_SIZE, GOLDEN_SIZE)
        return png(rows), probes(rows, DEFAULT_BACKGROUND)
    _, file, time, boxes, pane, _, _ = scene
    gltf = Gltf(find_case(file))
    camera = scene_camera(gltf, 1.0, time)
    dark, bright = (scene_image(gltf, GOLDEN_SIZE, camera, time, boxes, pane, lit)
                    for lit in ((0.0,) * 3, (1.0,) * 3)) if any(b[2] is None for b in boxes) else \
        (scene_image(gltf, GOLDEN_SIZE, camera, time, boxes, pane, None),) * 2
    known = None if dark is bright else [
        [max(abs(a - b) for a, b in zip(d[x * 4:x * 4 + 3], l[x * 4:x * 4 + 3])) <= 1 for x in range(GOLDEN_SIZE)]
        for d, l in zip(dark, bright)]
    return None, probes(dark, DEFAULT_BACKGROUND, known=known)


def golden(root: Path, check: bool) -> int:
    from concurrent.futures import ProcessPoolExecutor
    names = [*MODEL_CASES, *(c[0] for c in SCENE_CASES)]
    with ProcessPoolExecutor(max_workers=8) as pool:
        results = dict(zip(names, pool.map(golden_case, names)))
    background = ["r.Background=Color", "r.Background.Color=" + ",".join(map(str, DEFAULT_BACKGROUND))]
    files: dict[Path, bytes] = {}
    cases: list[dict] = []
    scenes = {c[0]: c for c in SCENE_CASES}
    for name in names:
        image, found = results[name]
        scene = scenes.get(name)
        path = find_case(scene[1] if scene else name)
        if len(found) < 4:
            print(f"f06b_splat_model: {name}: only {len(found)} probes", file=sys.stderr)
            return 1
        ref = f"../ref/f06b/{name}.png" if scene else f"../ref/f06b/{name}.model.png"
        if image:
            files[root / "ref" / "f06b" / f"{name}.model.png"] = image
        for backend in ("vulkan", "d3d11"):
            case = {"name": f"{name}.{backend}", "backend": backend, "scene": path.relative_to(REPO).as_posix(),
                    "width": GOLDEN_SIZE, "height": GOLDEN_SIZE,
                    "cvars": background + (["r.Tonemap=None"] if scene and scene[5] else [])}
            if path.parent.name == "f06b":
                case["gltfCamera"] = 0
            if scene and scene[2]:
                case["time"] = scene[2]
            case |= {"ref": ref, "thresholdFlip": 0.01,
                     "thresholdReason": (f"own golden ({scene[6]}); the probes come from the README model" if scene else
                                         "scripts/f06b_splat_model.py, the README's formulas (K-B for KHR_gaussian_splatting)"),
                     "probes": found, "set": "f06b-scene" if scene else "f06b-model"}
            cases.append(case)
            if not scene:  # plan F6b Task 4: the CPU path, against the same image and against the GPU path
                cases.append(case | {"name": f"{name}.{backend}.cpu", "cvars": background + ["r.Splat.ForceCpu=1"]})
                cases.append({"name": f"{name}.{backend}.cpu_vs_gpu", "test": f"{name}.{backend}.cpu",
                              "compareWith": f"{name}.{backend}", "thresholdFlip": 0.005,
                              "thresholdReason": "r.Splat.ForceCpu=1 vs the GPU sort"})
        cases.append({"name": f"{name}.cross", "test": f"{name}.vulkan", "compareWith": f"{name}.d3d11",
                      "thresholdFlip": 0.005, "thresholdReason": "Vulkan vs D3D11"})
    doc = {"phase": "f06b", "comment": "Generated by scripts/f06b_splat_model.py --golden. Do not edit.", "cases": cases}
    files[root / "f06b" / "model_cases.json"] = (json.dumps(doc, indent=1) + "\n").encode()
    # A checkout may turn the line ends of the .json into CRLF; the images are compared byte for byte.
    text = lambda p, data: data.replace(b"\r\n", b"\n") if p.suffix == ".json" else data
    stale = [p for p, data in files.items() if not p.is_file() or text(p, p.read_bytes()) != text(p, data)]
    if check:
        for p in stale:
            print(f"f06b_splat_model: {p} differs from the model", file=sys.stderr)
        return 1 if stale else 0
    for p in stale:
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(files[p])
    print(f"f06b_splat_model: {len(files)} files, {len(stale)} written, {len(cases)} cases")
    return 0


# (file, time, splat numbers over all items in scene order) of the C++ parity test (test_splat_math.cpp).
VALUE_CASES = (("sh3", 0.0, (0, 7, 12, 24)), ("quantized", 0.0, (0, 5, 10, 15)), ("instanced", 0.0, (1, 4)),
               ("node_anim", 0.5, (0, 3)), ("Scales", 0.0, (0, 3)), ("RotationsZ", 0.0, (1, 5)),
               ("ShGrid", 0.0, (0, 9)), ("lin_colorspace", 0.0, (0, 2)))


def values(size: int = 512) -> dict:
    """What the unit tests compare the engine with: `views`, single splats projected at size x size (mean and Sigma' in
    pixels, y down; the matrix column-major), and `cameras`, the fit camera of every Khronos file."""
    out: dict = {"comment": "Generated by scripts/f06b_splat_model.py --values. Do not edit.", "size": size, "views": [],
                 "cameras": {}}
    for name, time, splats in VALUE_CASES:
        gltf = Gltf(find_case(name))
        camera = scene_camera(gltf, 1.0, time)
        flat = [(it, k) for it in splat_items(gltf, camera, time) for k in range(len(it.cloud.position))]
        for n in splats:
            item, k = flat[n]
            s = item.project(k, camera, camera.view(), size, size)
            z = transform(camera.view(), transform(item.world, item.cloud.position[k]))[2]
            far, near = camera.zfar, camera.znear
            depth = (far * z / (near - far) + near * far / (near - far)) / -z if far else (-z - near) / -z
            out["views"].append({
                "file": find_case(name).relative_to(ASSETS).as_posix(), "mesh": item.source[0], "primitive": item.source[1],
                "splat": k,
                "world": [item.world[r * 4 + c] for c in range(4) for r in range(4)],
                "camera": {"position": camera.position, "target": camera.target, "up": camera.up, "yfov": camera.yfov,
                           "znear": near, "zfar": far},
                "mean": s.mean, "cov": s.cov, "depth": depth, "opacity": s.opacity, "color": s.color})
    for path in sorted((ASSETS / "gltf-splat-tests").glob("*.glb")):
        c = fit_camera(Gltf(path), 1.0)
        out["cameras"][path.stem] = {"position": c.position, "target": c.target, "yfov": c.yfov, "znear": c.znear,
                                     "zfar": c.zfar}
    return out


def find_case(name: str) -> Path:
    for p in (ASSETS / "f06b" / f"{name}.gltf", ASSETS / "f06b" / f"{name}.glb",
              ASSETS / "gltf-splat-tests" / f"{name}.glb", Path(name)):
        if p.is_file():
            return p
    raise FileNotFoundError(f"no case {name} (tests/assets/f06b, tests/assets/gltf-splat-tests, or a path)")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--case")
    ap.add_argument("--out", type=Path)
    ap.add_argument("--values", action="store_true", help="write the unit-test values (JSON) instead of an image")
    ap.add_argument("--golden", type=Path, help="write the golden phase's model images and cases under this directory")
    ap.add_argument("--check", action="store_true", help="with --golden: compare, write nothing")
    ap.add_argument("--probes", type=Path)
    ap.add_argument("--width", type=int, default=512)
    ap.add_argument("--height", type=int, default=512)
    ap.add_argument("--background", default=",".join(map(str, DEFAULT_BACKGROUND)))
    ap.add_argument("--time", type=float, default=0.0)
    ap.add_argument("--sample-viewer", action="store_true")
    args = ap.parse_args(argv)
    if args.golden:
        return golden(args.golden, args.check)
    if not args.out:
        ap.error("--out or --golden")
    if args.values:
        args.out.write_text(json.dumps(values(), indent=1) + "\n", encoding="utf-8", newline="\n")
        print(f"f06b_splat_model: wrote {args.out}")
        return 0
    if not args.case:
        ap.error("--case or --values")
    try:
        path = find_case(args.case)
    except FileNotFoundError as e:
        print(f"f06b_splat_model: {e}", file=sys.stderr)
        return 2
    background = tuple(float(c) for c in args.background.split(","))
    rows = render(Gltf(path), args.width, args.height, None, background, args.time, args.sample_viewer)
    args.out.write_bytes(png(rows))
    print(f"f06b_splat_model: wrote {args.out}")
    if args.probes:
        found = probes(rows, background)
        args.probes.write_text(json.dumps(found, indent=1) + "\n", encoding="utf-8", newline="\n")
        print(f"f06b_splat_model: wrote {len(found)} probes to {args.probes}")
        if len(found) < 4:
            print("f06b_splat_model: fewer than 4 flat probe points", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
