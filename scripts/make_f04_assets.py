"""F4 animation test fixtures (plan F4 Task 2; later tasks add theirs) under tests/assets/f04/.

Usage:
    python scripts/make_f04_assets.py            # (re)writes every fixture
    python scripts/make_f04_assets.py --check    # exit 1 if a committed fixture differs from what this writes

Layout:
    bad/       hostile animation / skin data (plan F4 Review Focus 1). Each makes the loader exit 2 with a message;
               bad/expected.json lists every fixture with the message substring the test requires and the pinned
               glTF-Validator's verdict (every bad/ fixture is a validator error).
    *.gltf     valid files the loader must load (with a warning where a cap or a malformed pointer applies):
               skin_no_ibm (a skin without inverseBindMatrices: identity, renders), anim_keys_over_cap (a 5-key
               sampler: dropped with LoadOptions::maxAnimationKeys = 4), anim_no_target (a channel with neither a
               node nor a pointer: info, ignored), morph_two_targets (2 targets, mesh weights (1, 1), no animation:
               the r.Asset.MaxMorphTargets = 1 facade case), anim_rotation_short (a rotation output stored as
               normalized SHORT VEC4: loads, decoded to float), scale_flip (plan F4 Task 3: an animated x scale
               1 -> 0 -> -1 over t = 0..2); plan F4 Task 4: skin8 (JOINTS_1 / WEIGHTS_1), skin100 (100 joints), morph12
               (12 targets), morph_uv_color (TEXCOORD_0 / COLOR_0 deltas), shared_mesh_two_skins (one mesh, two skins);
               skin8 / skin100 cast a shadow on a wall (--probes prints their golden probe pixels); plan F4 Task 5:
               pointer_light, pointer_camera, pointer_material, pointer_unsupported (KHR_animation_pointer targets); plan F4 Task 7:
               layered_rig (a skinned two-animation rig for animation layers with bone masks), fox-x10 (the
               animation bench scene: 10 Fox copies, buffers / images by relative URI into glTF-Sample-Assets).

Every fixture is one triangle (POSITION (0,0,0) (1,0,0) (0,1,0), uint16 indices 0 1 2) on node 0 plus the data of the
case, all in one data-URI buffer (NaN / Inf keys live in the binary payload: JSON has no NaN). Stdlib only.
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
OUT = REPO / "tests" / "assets" / "f04"

POSITIONS = [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0)]
GENERATOR = "scripts/make_f04_assets.py"


def f32(values) -> bytes:
    return b"".join(struct.pack("<f", v) for v in values)


def dumps(doc: dict) -> bytes:
    return (json.dumps(doc, indent=1, ensure_ascii=False) + "\n").encode("utf-8")


class Doc:
    """One triangle on node 0; add() appends a blob as a bufferView + accessor and returns the accessor index."""

    def __init__(self):
        self.data = bytearray()
        self.views: list[dict] = []
        self.accessors: list[dict] = []
        pos = self.add(f32([c for p in POSITIONS for c in p]), "VEC3", 3, 5126, target=34962,
                       minmax=([0.0, 0.0, 0.0], [1.0, 1.0, 0.0]))
        idx = self.add(struct.pack("<3H", 0, 1, 2), "SCALAR", 3, 5123, target=34963)
        self.prim = {"attributes": {"POSITION": pos}, "indices": idx}
        self.doc: dict = {"asset": {"version": "2.0", "generator": GENERATOR}, "scene": 0,
                          "scenes": [{"nodes": [0]}], "nodes": [{"name": "tri", "mesh": 0}],
                          "meshes": [{"primitives": [self.prim]}]}

    def add(self, blob: bytes, type_: str, count: int, component: int = 5126, target: int | None = None,
            minmax: tuple[list, list] | None = None, normalized: bool = False) -> int:
        while len(self.data) % 4:
            self.data.append(0)
        view = {"buffer": 0, "byteOffset": len(self.data), "byteLength": len(blob)}
        if target:
            view["target"] = target
        self.data.extend(blob)
        self.views.append(view)
        acc = {"bufferView": len(self.views) - 1, "componentType": component, "count": count, "type": type_}
        if minmax:
            acc["min"], acc["max"] = minmax
        if normalized:
            acc["normalized"] = True
        self.accessors.append(acc)
        return len(self.accessors) - 1

    def times(self, ts: list[float]) -> int:
        finite = [t for t in ts if math.isfinite(t)]
        mm = ([min(finite)], [max(finite)]) if finite else None
        return self.add(f32(ts), "SCALAR", len(ts), minmax=mm)

    def values(self, vs: list[float], type_: str) -> int:
        n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[type_]
        return self.add(f32(vs), type_, len(vs) // n)

    def animation(self, samplers: list[dict], channels: list[dict], name: str = "anim") -> None:
        self.doc.setdefault("animations", []).append({"name": name, "samplers": samplers, "channels": channels})

    def bytes(self) -> bytes:
        while len(self.data) % 4:
            self.data.append(0)
        d = dict(self.doc)
        d["buffers"] = [{"byteLength": len(self.data),
                         "uri": "data:application/octet-stream;base64," + base64.b64encode(bytes(self.data)).decode()}]
        d["bufferViews"] = self.views
        d["accessors"] = self.accessors
        return dumps(d)


def translation_anim(doc: Doc, times: list[float], values: list[float], interpolation: str = "LINEAR",
                     out_type: str = "VEC3", path: str = "translation") -> None:
    i = doc.times(times)
    o = doc.values(values, out_type)
    doc.animation([{"input": i, "output": o, "interpolation": interpolation}],
                  [{"sampler": 0, "target": {"node": 0, "path": path}}])


def skinned(doc: Doc, joints: list[tuple[int, int, int, int]], joint_count: int, ibm: bool) -> None:
    """Node 0 = the skinned triangle (JOINTS_0 / WEIGHTS_0 below), nodes 1.. = joint_count joints under the root."""
    j = doc.add(b"".join(struct.pack("<4H", *v) for v in joints), "VEC4", 3, 5123, target=34962)
    w = doc.add(f32([1.0, 0.0, 0.0, 0.0] * 3), "VEC4", 3, target=34962)
    doc.prim["attributes"]["JOINTS_0"] = j
    doc.prim["attributes"]["WEIGHTS_0"] = w
    skin = {"joints": list(range(1, 1 + joint_count))}
    if ibm:
        ident = [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0]
        skin["inverseBindMatrices"] = doc.add(f32(ident * joint_count), "MAT4", joint_count)
    doc.doc["skins"] = [skin]
    doc.doc["nodes"][0]["skin"] = 0
    # a chain joint0 -> joint1 -> ... (one common root, glTF-Validator SKIN_NO_COMMON_ROOT otherwise)
    doc.doc["nodes"] += [{"name": f"joint{k}", "translation": [0.0, 0.0, 0.0]} for k in range(joint_count)]
    for k in range(joint_count - 1):
        doc.doc["nodes"][1 + k]["children"] = [2 + k]
    doc.doc["scenes"][0]["nodes"] = [0, 1]


ROTATION_SHORT = [(0, 0, 0, 32767), (0, 0, -32768, 0), (23170, 0, 0, 23170)]


def rotation_short(doc: Doc, normalized: bool) -> None:
    """Node 0: a 3-key LINEAR rotation channel whose output is SHORT VEC4 (ROTATION_SHORT)."""
    i = doc.times([0.0, 0.5, 1.0])
    o = doc.add(b"".join(struct.pack("<4h", *q) for q in ROTATION_SHORT), "VEC4", 3, 5122, normalized=normalized)
    doc.animation([{"input": i, "output": o}], [{"sampler": 0, "target": {"node": 0, "path": "rotation"}}])


def fixtures() -> dict[str, bytes]:
    """Relative path under tests/assets/f04 -> file bytes."""
    files: dict[str, bytes] = {}
    expected: list[dict] = []

    def bad(name: str, doc: Doc, message: str, focus: str, validator: str) -> None:
        files[f"bad/{name}"] = doc.bytes()
        expected.append({"file": name, "message": message, "reviewFocus": focus, "validator": validator})

    # --- bad/ (Review Focus 1) ---------------------------------------------------------------------------------
    d = Doc()
    i = d.add(f32([0.0, 0.0, 1.0, 1.0]), "VEC2", 2)
    o = d.values([0.0] * 6, "VEC3")
    d.animation([{"input": i, "output": o}], [{"sampler": 0, "target": {"node": 0, "path": "translation"}}])
    bad("anim_input_not_scalar.gltf", d, "input must be SCALAR", "input accessor is VEC2",
        "ANIMATION_SAMPLER_INPUT_ACCESSOR_INVALID_FORMAT")

    d = Doc()
    translation_anim(d, [0.0, 1.0, 1.0], [0.0] * 9)
    bad("anim_input_not_increasing.gltf", d, "input times must be strictly increasing",
        "non-increasing key times (a repeated key)", "ACCESSOR_ANIMATION_INPUT_NON_INCREASING")

    d = Doc()
    translation_anim(d, [-1.0, 1.0], [0.0] * 6)
    bad("anim_input_negative.gltf", d, "input time < 0", "a negative key time", "ACCESSOR_ANIMATION_INPUT_NEGATIVE")

    d = Doc()
    translation_anim(d, [0.0, float("nan")], [0.0] * 6)
    bad("anim_input_nan.gltf", d, "non-finite value", "a NaN key time", "ACCESSOR_INVALID_FLOAT")

    d = Doc()
    translation_anim(d, [0.0, 1.0], [0.0, 0.0, 0.0, float("inf"), 0.0, 0.0])
    bad("anim_output_inf.gltf", d, "non-finite value", "an Inf output value", "ACCESSOR_INVALID_FLOAT")

    d = Doc()
    translation_anim(d, [0.0, 1.0, 2.0], [0.0] * 6)
    bad("anim_output_count.gltf", d, "output has 2 elements, expected 3", "LINEAR: 3 keys, 2 outputs",
        "ANIMATION_SAMPLER_OUTPUT_ACCESSOR_INVALID_COUNT")

    d = Doc()
    translation_anim(d, [0.0, 1.0], [0.0] * 6, interpolation="CUBICSPLINE")
    bad("anim_output_count_cubic.gltf", d, "output has 2 elements, expected 6",
        "CUBICSPLINE: 2 keys need 2 x 3 outputs", "ANIMATION_SAMPLER_OUTPUT_ACCESSOR_INVALID_COUNT")

    d = Doc()
    t = d.add(f32([0.1, 0.0, 0.0] * 3), "VEC3", 3, minmax=([0.1, 0.0, 0.0], [0.1, 0.0, 0.0]))
    d.prim["targets"] = [{"POSITION": t}, {"POSITION": t}]
    d.doc["meshes"][0]["weights"] = [0.0, 0.0]
    translation_anim(d, [0.0, 1.0], [0.0, 0.5, 1.0], out_type="SCALAR", path="weights")
    bad("anim_output_count_weights.gltf", d, "output has 3 elements, expected 4",
        "weights: 2 keys x 2 morph targets, 3 outputs", "ANIMATION_SAMPLER_OUTPUT_ACCESSOR_INVALID_COUNT")

    d = Doc()
    translation_anim(d, [0.0, 1.0], [0.0] * 6, path="rotation")
    bad("anim_rotation_vec3.gltf", d, "rotation output must be VEC4", "a rotation output that is VEC3",
        "ANIMATION_SAMPLER_OUTPUT_ACCESSOR_INVALID_FORMAT")

    # Component types (glTF 2.0 section 3.11, f04.t02 review round 3): the input must be FLOAT; a translation / scale
    # output FLOAT; rotation / weights FLOAT or a normalized BYTE / UNSIGNED_BYTE / SHORT / UNSIGNED_SHORT. The pinned
    # validator reports both below as errors (measured; also with KHR_mesh_quantization, which leaves animation alone).
    d = Doc()
    i = d.add(struct.pack("<2H", 0, 1), "SCALAR", 2, 5123, minmax=([0], [1]))  # increasing, so only the type is wrong
    o = d.values([0.0] * 6, "VEC3")
    d.animation([{"input": i, "output": o}], [{"sampler": 0, "target": {"node": 0, "path": "translation"}}])
    bad("anim_input_not_float.gltf", d, "input must be FLOAT", "an UNSIGNED_SHORT input with increasing keys",
        "ANIMATION_SAMPLER_INPUT_ACCESSOR_INVALID_FORMAT")

    d = Doc()
    i = d.times([0.0, 1.0])
    o = d.add(struct.pack("<6b", 1, 1, 1, 2, 2, 2), "VEC3", 2, 5120)
    d.animation([{"input": i, "output": o}], [{"sampler": 0, "target": {"node": 0, "path": "scale"}}])
    bad("anim_scale_byte.gltf", d, "scale output must be FLOAT", "a scale output stored as non-normalized BYTE VEC3",
        "ANIMATION_SAMPLER_OUTPUT_ACCESSOR_INVALID_FORMAT")

    # The rotation data of the valid anim_rotation_short.gltf below, but not normalized: integer SHORT is not a
    # rotation output type (only normalized integers are).
    d = Doc()
    rotation_short(d, normalized=False)
    bad("anim_rotation_short_not_normalized.gltf", d, "rotation output must be FLOAT or a normalized",
        "a rotation output stored as non-normalized SHORT VEC4", "ANIMATION_SAMPLER_OUTPUT_ACCESSOR_INVALID_FORMAT")

    d = Doc()
    translation_anim(d, [0.0, 1.0], [0.0] * 6)
    d.accessors[-2]["count"] = 2 ** 31  # the input accessor: 2^31 keys in an 8-byte view
    d.accessors[-2].pop("min"), d.accessors[-2].pop("max")
    bad("anim_count_2e31.gltf", d, "accessor 2", "a 2^31 key count (input accessor past its bufferView)",
        "ACCESSOR_TOO_LONG")

    d = Doc()
    skinned(d, [(0, 0, 0, 0), (1, 0, 0, 0), (2, 0, 0, 0)], 2, ibm=True)
    bad("skin_joints_oob.gltf", d, "node 0: JOINTS index 2 >= skin 0 joint count 2",
        "a JOINTS_0 value (weight 1) past the skin's 2 joints", "ACCESSOR_JOINTS_INDEX_OOB")

    # The same with the out-of-range index (5) at weight 0: the validator still reports ACCESSOR_JOINTS_INDEX_OOB (it
    # checks every JOINTS value), so the loader rejects it too; no index >= the joint count can reach the GPU.
    d = Doc()
    skinned(d, [(0, 0, 0, 0), (1, 5, 0, 0), (1, 0, 0, 0)], 2, ibm=True)
    bad("skin_joints_oob_zero_weight.gltf", d, "node 0: JOINTS index 5 >= skin 0 joint count 2",
        "a JOINTS_0 value past the skin's 2 joints whose weight is 0", "ACCESSOR_JOINTS_INDEX_OOB")

    # KHR_animation_pointer: a pointer without the leading '/' and one with a '~' escape other than ~0 / ~1. The
    # validator rejects both (PATTERN_MISMATCH against the extension schema's pointer pattern), so the loader does
    # too (plan F4 Task 2 validator parity; the plan's "warning, channel ignored" is kept for pointers the validator
    # accepts but no property matches: Task 5's "cannot animate <pointer>").
    for name, ptr, msg in (("anim_pointer_no_slash.gltf", "nodes/0/translation", "must start with '/'"),
                           ("anim_pointer_bad_escape.gltf", "/nodes/0~2/scale", "bad '~' escape")):
        d = Doc()
        d.doc["extensionsUsed"] = ["KHR_animation_pointer"]
        i = d.times([0.0, 1.0])
        o = d.values([0.0, 0.0, 0.0, 1.0, 1.0, 1.0], "VEC3")
        d.animation([{"input": i, "output": o}], [
            {"sampler": 0, "target": {"path": "pointer", "extensions": {"KHR_animation_pointer": {"pointer": ptr}}}}])
        bad(name, d, msg, f"KHR_animation_pointer pointer '{ptr}'", "PATTERN_MISMATCH")

    files["bad/expected.json"] = dumps({
        "comment": "Generated by scripts/make_f04_assets.py: every bad/ fixture, the substring of the exit-2 message "
                   "the loader must give, and the error code the pinned glTF-Validator reports for it.",
        "fixtures": expected})

    # --- valid files -----------------------------------------------------------------------------------------
    d = Doc()
    skinned(d, [(0, 0, 0, 0), (1, 0, 0, 0), (1, 0, 0, 0)], 2, ibm=False)
    d.doc["nodes"][2]["translation"] = [2.0, 0.0, 0.0]  # joint1 moves vertices 1 and 2 by +2 in x
    files["skin_no_ibm.gltf"] = d.bytes()

    # Two morph targets, mesh weights (1, 1), no animation: target 0 moves vertex 1 by (+1, 0, 0), target 1 moves
    # vertex 2 by (+1, 0, 0). Both: (0,0) (2,0) (1,1); with r.Asset.MaxMorphTargets = 1 only target 0: (0,0) (2,0) (0,1).
    d = Doc()
    t0 = d.add(f32([0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0]), "VEC3", 3, minmax=([0.0, 0.0, 0.0], [1.0, 0.0, 0.0]))
    t1 = d.add(f32([0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0]), "VEC3", 3, minmax=([0.0, 0.0, 0.0], [1.0, 0.0, 0.0]))
    d.prim["targets"] = [{"POSITION": t0}, {"POSITION": t1}]
    d.doc["meshes"][0]["weights"] = [1.0, 1.0]
    files["morph_two_targets.gltf"] = d.bytes()

    d = Doc()
    translation_anim(d, [0.0, 0.25, 0.5, 0.75, 1.0], [0.0] * 15)
    i = d.times([0.0, 1.0])
    o = d.values([0.0, 0.0, 0.0, 1.0, 0.0, 0.0], "VEC3")
    d.doc["animations"][0]["samplers"].append({"input": i, "output": o})
    d.doc["animations"][0]["channels"].append({"sampler": 1, "target": {"node": 0, "path": "scale"}})
    files["anim_keys_over_cap.gltf"] = d.bytes()



    d = Doc()
    i = d.times([0.0, 1.0])
    o = d.values([0.0, 0.0, 0.0, 1.0, 0.0, 0.0], "VEC3")
    d.animation([{"input": i, "output": o}], [{"sampler": 0, "target": {"path": "translation"}},
                                              {"sampler": 0, "target": {"node": 0, "path": "translation"}}])
    files["anim_no_target.gltf"] = d.bytes()

    # A rotation output stored as normalized SHORT VEC4 (glTF 2.0 section 3.11 allows it): 3 keys, decoded by
    # max(v / 32767, -1): (0, 0, 0, 1), (0, 0, -1, 0) (-32768 clamps to -1), (23170 / 32767, 0, 0, 23170 / 32767).
    d = Doc()
    rotation_short(d, normalized=True)
    files["anim_rotation_short.gltf"] = d.bytes()

    # Plan F4 Task 3, Review Focus 3: the triangle's node scale goes LINEAR from (1, 1, 1) at t = 0 to (-1, 1, 1) at
    # t = 2 (default material: single-sided). t = 1: x scale 0, a singular world matrix (nothing drawn); t = 2: mirrored
    # to x in [-1, 0] (negative determinant: the winding flips, the front face stays visible).
    d = Doc()
    translation_anim(d, [0.0, 2.0], [1.0, 1.0, 1.0, -1.0, 1.0, 1.0], path="scale")
    files["scale_flip.gltf"] = d.bytes()
    task4_fixtures(files)
    task5_fixtures(files)
    task7_fixtures(files)
    return files


# --- plan F4 Task 4 fixtures -------------------------------------------------------------------------------------------
# Scenes with several meshes / nodes (Scene4). The skin8 / skin100 shadow layout copies tests/assets/f03/lights (plan
# F3 Task 7): a wall x, y in [-2, 2] at z = 0 facing +Z, one directional light rotated about Y by -35 deg (direction
# (0.574, 0, -0.819)), so an occluder at z = 0.8 shadows the wall 0.8 x 0.574 / 0.819 = 0.561 further in +x. The
# skinned quad spans x in [-1, -0.5], y in [-0.25, 0.25] at z = 0.8 at rest; its two right vertices follow one joint
# whose translation goes LINEAR (0, 0, 0) -> (2, 0, 0) over t = 0..2, so at t = 1 the quad spans x in [-1, 0.5] and its
# shadow x in [-0.44, 1.06] (rest: [-0.44, 0.06]). The wall point (0.75, 0, 0) is shadowed only by the posed quad; the
# wall point (0.75, 1, 0) (same normal, same light) stays lit. Probe pixels: fit_camera_pixel() below (--probes).


class Scene4:
    def __init__(self):
        self.data = bytearray()
        self.views: list[dict] = []
        self.accessors: list[dict] = []
        self.doc: dict = {"asset": {"version": "2.0", "generator": GENERATOR}, "scene": 0, "scenes": [{"nodes": []}],
                          "nodes": [], "meshes": []}
        self.boxes: list[tuple[int, list, list]] = []  # (node, min, max) of mesh primitives (fit camera)

    def add(self, blob: bytes, type_: str, count: int, component: int = 5126, target: int | None = None,
            minmax: tuple[list, list] | None = None) -> int:
        while len(self.data) % 4:
            self.data.append(0)
        view = {"buffer": 0, "byteOffset": len(self.data), "byteLength": len(blob)}
        if target:
            view["target"] = target
        self.data.extend(blob)
        self.views.append(view)
        acc = {"bufferView": len(self.views) - 1, "componentType": component, "count": count, "type": type_}
        if minmax:
            acc["min"], acc["max"] = minmax
        self.accessors.append(acc)
        return len(self.accessors) - 1

    def vec(self, values: list[tuple], type_: str, target: int | None = 34962, minmax: bool = False) -> int:
        flat = [c for v in values for c in v]
        mm = None
        if minmax:
            n = len(values[0])
            mm = ([min(v[k] for v in values) for k in range(n)], [max(v[k] for v in values) for k in range(n)])
        return self.add(f32(flat), type_, len(values), target=target, minmax=mm)

    def u16x4(self, values: list[tuple]) -> int:
        return self.add(b"".join(struct.pack("<4H", *v) for v in values), "VEC4", len(values), 5123, target=34962)

    def mesh(self, positions: list[tuple], indices: list[int], material: int | None = None, attrs: dict | None = None,
             targets: list[dict] | None = None, weights: list[float] | None = None, name: str = "mesh") -> int:
        prim = {"attributes": {"POSITION": self.vec(positions, "VEC3", minmax=True),
                               "NORMAL": self.vec([(0.0, 0.0, 1.0)] * len(positions), "VEC3")},
                "indices": self.add(struct.pack(f"<{len(indices)}H", *indices), "SCALAR", len(indices), 5123,
                                    target=34963)}
        prim["attributes"].update(attrs or {})
        if material is not None:
            prim["material"] = material
        if targets:
            prim["targets"] = targets
        m = {"name": name, "primitives": [prim]}
        if weights is not None:
            m["weights"] = weights
        self.doc["meshes"].append(m)
        self.last_positions = positions
        return len(self.doc["meshes"]) - 1

    def node(self, n: dict, root: bool = True) -> int:
        self.doc["nodes"].append(n)
        idx = len(self.doc["nodes"]) - 1
        if root:
            self.doc["scenes"][0]["nodes"].append(idx)
        if "mesh" in n:
            pos = [m for m in [self.doc["meshes"][n["mesh"]]]][0]
            acc = self.accessors[pos["primitives"][0]["attributes"]["POSITION"]]
            self.boxes.append((idx, acc["min"], acc["max"]))
        return idx

    def material(self, m: dict) -> int:
        self.doc.setdefault("materials", []).append(m)
        return len(self.doc["materials"]) - 1

    def animation(self, samplers: list[dict], channels: list[dict], name: str = "anim") -> None:
        self.doc.setdefault("animations", []).append({"name": name, "samplers": samplers, "channels": channels})

    def bytes(self) -> bytes:
        while len(self.data) % 4:
            self.data.append(0)
        d = dict(self.doc)
        d["buffers"] = [{"byteLength": len(self.data),
                         "uri": "data:application/octet-stream;base64," + base64.b64encode(bytes(self.data)).decode()}]
        d["bufferViews"] = self.views
        d["accessors"] = self.accessors
        return dumps(d)


def quad(x0: float, x1: float, y0: float, y1: float, z: float) -> tuple[list[tuple], list[int]]:
    """4 vertices (bottom-left, bottom-right, top-left, top-right) facing +Z, two counter-clockwise triangles."""
    return [(x0, y0, z), (x1, y0, z), (x0, y1, z), (x1, y1, z)], [0, 1, 2, 2, 1, 3]


IDENTITY = [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0]
LIGHT_ROT = [0.0, math.sin(math.radians(-35.0) / 2), 0.0, math.cos(math.radians(-35.0) / 2)]


def joint_chain(s: Scene4, count: int, moving: int) -> list[int]:
    """`count` joints in a chain under one root (glTF-Validator: a common root); joint `moving` gets a translation
    animation (0, 0, 0) -> (2, 0, 0) over t = 0..2 (LINEAR)."""
    first = len(s.doc["nodes"])
    for k in range(count):
        n = {"name": f"joint{k}"}
        if k + 1 < count:
            n["children"] = [first + k + 1]
        s.node(n, root=(k == 0))
    i = s.add(f32([0.0, 2.0]), "SCALAR", 2, minmax=([0.0], [2.0]))
    o = s.add(f32([0.0, 0.0, 0.0, 2.0, 0.0, 0.0]), "VEC3", 2)
    s.animation([{"input": i, "output": o}], [{"sampler": 0, "target": {"node": first + moving, "path": "translation"}}])
    return list(range(first, first + count))


def shadow_skin_doc(joint_count: int, eight: bool) -> bytes:
    s = Scene4()
    s.doc["extensionsUsed"] = ["KHR_lights_punctual"]
    s.doc["extensions"] = {"KHR_lights_punctual": {"lights": [
        {"name": "sun", "type": "directional", "color": [1.0, 0.95, 0.9], "intensity": 4.0}]}}
    wall = s.material({"name": "wall", "pbrMetallicRoughness": {"baseColorFactor": [0.8, 0.8, 0.8, 1.0],
                                                                "metallicFactor": 0.0, "roughnessFactor": 1.0}})
    red = s.material({"name": "skinned", "pbrMetallicRoughness": {"baseColorFactor": [0.8, 0.3, 0.2, 1.0],
                                                                  "metallicFactor": 0.0, "roughnessFactor": 0.6}})
    wp, wi = quad(-2.0, 2.0, -2.0, 2.0, 0.0)
    s.node({"name": "wall", "mesh": s.mesh(wp, wi, wall, name="wall")})
    qp, qi = quad(-1.0, -0.5, -0.25, 0.25, 0.8)
    moving = joint_count - 1 if not eight else 5
    if eight:
        # Left vertices: WEIGHTS_0 on joint 0; right vertices: WEIGHTS_1 only (JOINTS_1 = 5, the moving joint).
        # Zero-weight slots name joint 0 (glTF-Validator ACCESSOR_JOINTS_USED_ZERO_WEIGHT otherwise).
        one, zero = (1.0, 0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 0.0)
        attrs = {"JOINTS_0": s.u16x4([(0, 0, 0, 0)] * 4),
                 "WEIGHTS_0": s.vec([one, zero, one, zero], "VEC4"),
                 "JOINTS_1": s.u16x4([(0, 0, 0, 0), (5, 0, 0, 0)] * 2),
                 "WEIGHTS_1": s.vec([zero, one, zero, one], "VEC4")}
    else:
        attrs = {"JOINTS_0": s.u16x4([(0, 0, 0, 0), (moving, 0, 0, 0)] * 2),
                 "WEIGHTS_0": s.vec([(1.0, 0.0, 0.0, 0.0)] * 4, "VEC4")}
    mesh = s.mesh(qp, qi, red, attrs=attrs, name="skinned quad")
    s.node({"name": "light", "rotation": LIGHT_ROT, "extensions": {"KHR_lights_punctual": {"light": 0}}})
    skinned = s.node({"name": "skinned quad", "mesh": mesh, "skin": 0})
    joints = joint_chain(s, joint_count, moving)
    s.doc["skins"] = [{"joints": joints, "inverseBindMatrices": s.add(f32(IDENTITY * joint_count), "MAT4",
                                                                       joint_count)}]
    del skinned
    return s.bytes()


def fit_camera_pixel(boxes: list[tuple[list, list]], point: tuple, size: int = 256) -> tuple[int, int]:
    """engine/scene/FitCamera.cpp (Sample-Renderer resetView) for a scene of untransformed primitive boxes, then the
    pixel (floor) of a world point in a size x size target: the probe coordinates of tests/golden/f04/deform_cases.json."""
    lo, hi = [math.inf] * 3, [-math.inf] * 3
    for mn, mx in boxes:
        c = [(mn[k] + mx[k]) / 2 for k in range(3)]
        r = math.sqrt(sum(((mx[k] - mn[k]) / 2) ** 2 for k in range(3)))
        for k in range(3):
            lo[k] = min(lo[k], c[k] - r)
            hi[k] = max(hi[k], c[k] + r)
    yfov = math.pi / 4
    dist = max(hi[0] - lo[0], hi[1] - lo[1]) / 2 / math.tan(yfov / 2)
    target = [(lo[k] + hi[k]) / 2 for k in range(3)]
    eye_z = target[2] + dist
    depth = eye_z - point[2]
    t = 1 / math.tan(yfov / 2)
    nx = (point[0] - target[0]) * t / depth
    ny = (point[1] - target[1]) * t / depth
    return int(math.floor((nx * 0.5 + 0.5) * size)), int(math.floor((0.5 - ny * 0.5) * size))


def png_rgba(width: int, height: int, pixels: list[tuple[int, int, int, int]]) -> bytes:
    import zlib
    raw = b"".join(b"\0" + b"".join(bytes(p) for p in pixels[y * width:(y + 1) * width]) for y in range(height))

    def chunk(tag: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def task4_fixtures(files: dict[str, bytes]) -> None:
    files["skin8.gltf"] = shadow_skin_doc(8, eight=True)
    files["skin100.gltf"] = shadow_skin_doc(100, eight=False)

    # morph12: a quad x, y in [0, 1]; 12 targets each move the two right vertices by (+0.1, 0, 0); one weights channel
    # LINEAR from all 0 (t = 0) to all 1 (t = 2): at t = 1 the right edge is at x = 1 + 12 x 0.1 x 0.5 = 1.6.
    s = Scene4()
    qp, qi = quad(0.0, 1.0, 0.0, 1.0, 0.0)
    targets = []
    for _ in range(12):
        targets.append({"POSITION": s.vec([(0.0, 0.0, 0.0), (0.1, 0.0, 0.0)] * 2, "VEC3", minmax=True)})
    s.node({"name": "morph12", "mesh": s.mesh(qp, qi, targets=targets, weights=[0.0] * 12, name="morph12")})
    i = s.add(f32([0.0, 2.0]), "SCALAR", 2, minmax=([0.0], [2.0]))
    o = s.add(f32([0.0] * 12 + [1.0] * 12), "SCALAR", 24)
    s.animation([{"input": i, "output": o}], [{"sampler": 0, "target": {"node": 0, "path": "weights"}}])
    files["morph12.gltf"] = s.bytes()

    # morph_uv_color: mesh A (x in [-1.1, -0.1]) has COLOR_0 white and one target with a COLOR_0 delta (-1, 0, -1)
    # (VEC3); mesh B (x in [0.1, 1.1]) samples a 2 x 1 texture (left texel red, right texel blue, nearest / clamp) at
    # TEXCOORD_0 (0.25, 0.5) and has one target with a TEXCOORD_0 delta (+0.5, 0). Mesh weights 1: A is green, B blue.
    s = Scene4()
    img = png_rgba(2, 1, [(255, 0, 0, 255), (0, 0, 255, 255)])
    s.doc["images"] = [{"uri": "data:image/png;base64," + base64.b64encode(img).decode()}]
    s.doc["samplers"] = [{"magFilter": 9728, "minFilter": 9728, "wrapS": 33071, "wrapT": 33071}]
    s.doc["textures"] = [{"source": 0, "sampler": 0}]
    plain = s.material({"name": "vertex colour", "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 1.0}})
    tex = s.material({"name": "uv", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0.0,
                                                             "roughnessFactor": 1.0}})
    ap, ai = quad(-1.1, -0.1, 0.0, 1.0, 0.0)
    a_attrs = {"COLOR_0": s.vec([(1.0, 1.0, 1.0, 1.0)] * 4, "VEC4")}
    a_targets = [{"COLOR_0": s.vec([(-1.0, 0.0, -1.0)] * 4, "VEC3")}]
    s.node({"name": "colour", "mesh": s.mesh(ap, ai, plain, attrs=a_attrs, targets=a_targets, weights=[1.0],
                                             name="colour morph")})
    bp, bi = quad(0.1, 1.1, 0.0, 1.0, 0.0)
    b_attrs = {"TEXCOORD_0": s.vec([(0.25, 0.5)] * 4, "VEC2")}
    b_targets = [{"TEXCOORD_0": s.vec([(0.5, 0.0)] * 4, "VEC2")}]
    s.node({"name": "uv", "mesh": s.mesh(bp, bi, tex, attrs=b_attrs, targets=b_targets, weights=[1.0],
                                         name="uv morph")})
    files["morph_uv_color.gltf"] = s.bytes()

    # shared_mesh_two_skins (Review Focus 4): one skinned quad mesh (x, y in [0, 1], every vertex on joint 0) drawn by
    # two nodes with two skins. Skin A = [jointA] (translation (-2, 0, 0)); skin B = [jointB, jointA] (jointB translation
    # (1, 0, 1), jointA shared). Identity inverse bind matrices: node A draws the quad at x in [-2, -1], node B at
    # x in [1, 2] (z 1); nothing is drawn at its rest place x in [0, 1].
    s = Scene4()
    qp, qi = quad(0.0, 1.0, 0.0, 1.0, 0.0)
    attrs = {"JOINTS_0": s.u16x4([(0, 0, 0, 0)] * 4), "WEIGHTS_0": s.vec([(1.0, 0.0, 0.0, 0.0)] * 4, "VEC4")}
    mesh = s.mesh(qp, qi, attrs=attrs, name="shared skinned quad")
    s.node({"name": "drawn with skin A", "mesh": mesh, "skin": 0})
    s.node({"name": "drawn with skin B", "mesh": mesh, "skin": 1})
    rig = len(s.doc["nodes"])
    s.node({"name": "rig", "children": [rig + 1, rig + 2]})
    s.node({"name": "jointA", "translation": [-2.0, 0.0, 0.0]}, root=False)
    s.node({"name": "jointB", "translation": [1.0, 0.0, 1.0]}, root=False)
    ibm1 = s.add(f32(IDENTITY), "MAT4", 1)
    ibm2 = s.add(f32(IDENTITY * 2), "MAT4", 2)
    s.doc["skins"] = [{"joints": [rig + 1], "inverseBindMatrices": ibm1},
                      {"joints": [rig + 2, rig + 1], "inverseBindMatrices": ibm2}]
    files["shared_mesh_two_skins.gltf"] = s.bytes()


def task4_probes() -> dict[str, tuple[int, int]]:
    """Probe pixels (256 x 256, fit camera) of the skin8 / skin100 golden cases (tests/golden/f04/deform_cases.json)."""
    boxes = [([-2.0, -2.0, 0.0], [2.0, 2.0, 0.0]), ([-1.0, -0.25, 0.8], [-0.5, 0.25, 0.8])]
    return {"shadowed wall (0.75, 0, 0)": fit_camera_pixel(boxes, (0.75, 0.0, 0.0)),
            "lit wall (0.75, 1, 0)": fit_camera_pixel(boxes, (0.75, 1.0, 0.0)),
            "posed quad (0.3, 0, 0.8)": fit_camera_pixel(boxes, (0.3, 0.0, 0.8))}


# --- plan F4 Task 5 fixtures (KHR_animation_pointer) ---------------------------------------------------------------------
# A white quad x, y in [-1, 1] at z = 0 facing +Z (metallic 0, roughness 1) and one pointer animation. Every sampler
# holds its last value from t = 1 to t = 2 (3 keys), so t = 1 is not the wrap point (t % maxTime: maxTime = 2).


def pointer_doc(material: dict | None = None) -> Scene4:
    s = Scene4()
    s.doc["extensionsUsed"] = ["KHR_animation_pointer"]
    mat = s.material(material or {"name": "white", "pbrMetallicRoughness": {
        "baseColorFactor": [1.0, 1.0, 1.0, 1.0], "metallicFactor": 0.0, "roughnessFactor": 1.0}})
    qp, qi = quad(-1.0, 1.0, -1.0, 1.0, 0.0)
    s.node({"name": "quad", "mesh": s.mesh(qp, qi, mat, name="quad")})
    return s


def pointer_anim(s: Scene4, pointers: list[str], values: list[float], type_: str) -> None:
    """One sampler (keys 0, 1, 2; `values` = 3 elements of `type_`) per pointer channel."""
    i = s.add(f32([0.0, 1.0, 2.0]), "SCALAR", 3, minmax=([0.0], [2.0]))
    n = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[type_]
    o = s.add(f32(values), type_, len(values) // n)
    s.animation([{"input": i, "output": o}],
                [{"sampler": 0, "target": {"path": "pointer",
                                           "extensions": {"KHR_animation_pointer": {"pointer": p}}}} for p in pointers])


def task5_fixtures(files: dict[str, bytes]) -> None:
    # pointer_light: a directional light along -Z (node without rotation), intensity LINEAR 0 (t = 0) -> 10 (t = 1),
    # 10 until t = 2: t = 0.1 gives 1, t = 1 gives 10.
    s = pointer_doc()
    s.doc["extensionsUsed"] = ["KHR_lights_punctual", "KHR_animation_pointer"]
    s.doc["extensions"] = {"KHR_lights_punctual": {"lights": [{"name": "sun", "type": "directional",
                                                               "intensity": 1.0}]}}
    s.node({"name": "light", "translation": [0.0, 0.0, 2.0], "extensions": {"KHR_lights_punctual": {"light": 0}}})
    pointer_anim(s, ["/extensions/KHR_lights_punctual/lights/0/intensity"], [0.0, 10.0, 10.0], "SCALAR")
    files["pointer_light.gltf"] = s.bytes()

    # pointer_camera: camera 0 at (0, 0, 5) looking down -Z, yfov LINEAR 0.4 (t = 0) -> 1.2 (t = 1); the quad's width on
    # screen scales with 1 / tan(yfov / 2): 0.2027 / 0.6841 = 0.30 (t = 1 vs t = 0). The quad is x in [-0.5, 0.5].
    s = Scene4()
    s.doc["extensionsUsed"] = ["KHR_animation_pointer"]
    mat = s.material({"name": "white", "pbrMetallicRoughness": {"baseColorFactor": [1.0, 1.0, 1.0, 1.0],
                                                                "metallicFactor": 0.0, "roughnessFactor": 1.0}})
    qp, qi = quad(-0.5, 0.5, -0.5, 0.5, 0.0)
    s.node({"name": "quad", "mesh": s.mesh(qp, qi, mat, name="quad")})
    s.doc["cameras"] = [{"type": "perspective", "perspective": {"yfov": 0.4, "znear": 0.1, "zfar": 100.0}}]
    s.node({"name": "camera", "translation": [0.0, 0.0, 5.0], "camera": 0})
    pointer_anim(s, ["/cameras/0/perspective/yfov"], [0.4, 1.2, 1.2], "SCALAR")
    files["pointer_camera.gltf"] = s.bytes()

    # pointer_material: baseColorFactor LINEAR red (t = 0) -> green (t = 1).
    s = pointer_doc()
    pointer_anim(s, ["/materials/0/pbrMetallicRoughness/baseColorFactor"],
                 [1.0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0, 1.0, 0.0, 1.0, 0.0, 1.0], "VEC4")
    files["pointer_material.gltf"] = s.bytes()

    # pointer_unsupported: two channels with the same pointer to a property no renderer animates (a node's "name"):
    # Sample-Renderer's "Cannot animate" (once), here the warning "cannot animate <pointer>" once; and one Off pointer
    # (KHR_materials_emissive_strength, rendered from F6: an info line and a SceneInfo::features entry). The quad renders.
    s = pointer_doc()
    pointer_anim(s, ["/nodes/0/name", "/nodes/0/name",
                     "/materials/0/extensions/KHR_materials_emissive_strength/emissiveStrength"], [0.0, 1.0, 2.0], "SCALAR")
    files["pointer_unsupported.gltf"] = s.bytes()


# --- plan F4 Task 7 fixtures (animation layers) --------------------------------------------------------------------------
# layered_rig: a skinned chain root -> hips -> {leg_L, leg_R} and hips -> spine -> {arm_L, arm_R}, one box per bone
# (root has none), every vertex on its bone with weight 1, in one mesh drawn by node 0 ("body", skin 0). Rest pose
# (joint world positions): hips (0, 1, 0), legs (+-0.2, 0.9, 0) hanging down 0.8, spine (0, 1.1, 0) up 0.7, arms
# (+-0.33, 1.75, 0) hanging down 0.6. Inverse bind matrices = the inverse rest worlds (translations).
#   animation 0 "walk" (LINEAR, keys 0, 0.25, 0.5, 0.75, 1): about X, leg_L 0 / +30 / 0 / -30 / 0 deg, leg_R the
#     opposite, arm_L 0 / -20 / 0 / +20 / 0 deg, arm_R the opposite (period 1 s);
#   animation 1 "attack" (LINEAR, keys 0, 0.25, 0.5): arms about X 0 / -90 / 0 deg (pointing +Z at t = 0.25), legs about
#     Z 0 / +-45 / 0 deg (outwards). At t = 0.25 no attack value equals a walk value.
RIG_BONES = [  # name, parent (index into this list, -1 = scene root), local translation, box (min, max) in joint space
    ("root", -1, (0.0, 0.0, 0.0), None),
    ("hips", 0, (0.0, 1.0, 0.0), ((-0.3, -0.1, -0.15), (0.3, 0.1, 0.15))),
    ("leg_L", 1, (0.2, -0.1, 0.0), ((-0.08, -0.8, -0.08), (0.08, 0.0, 0.08))),
    ("leg_R", 1, (-0.2, -0.1, 0.0), ((-0.08, -0.8, -0.08), (0.08, 0.0, 0.08))),
    ("spine", 1, (0.0, 0.1, 0.0), ((-0.25, 0.0, -0.12), (0.25, 0.7, 0.12))),
    ("arm_L", 4, (0.33, 0.65, 0.0), ((-0.06, -0.6, -0.06), (0.06, 0.0, 0.06))),
    ("arm_R", 4, (-0.33, 0.65, 0.0), ((-0.06, -0.6, -0.06), (0.06, 0.0, 0.06))),
]


def quat_axis(axis: int, degrees: float) -> list[float]:
    h = math.radians(degrees) / 2
    q = [0.0, 0.0, 0.0, math.cos(h)]
    q[axis] = math.sin(h)
    return q


def box_faces(lo: tuple, hi: tuple) -> tuple[list[tuple], list[tuple], list[int]]:
    """24 vertices (4 per face, outward normals) and 36 counter-clockwise indices of an axis-aligned box."""
    pos, nrm, idx = [], [], []
    for axis in range(3):
        for sign in (-1.0, 1.0):
            u, v = (axis + 1) % 3, (axis + 2) % 3
            if sign < 0:
                u, v = v, u
            base = len(pos)
            for du, dv in ((0, 0), (1, 0), (0, 1), (1, 1)):
                p = [0.0, 0.0, 0.0]
                p[axis] = hi[axis] if sign > 0 else lo[axis]
                p[u] = hi[u] if du else lo[u]
                p[v] = hi[v] if dv else lo[v]
                pos.append(tuple(p))
                n = [0.0, 0.0, 0.0]
                n[axis] = sign
                nrm.append(tuple(n))
            idx += [base, base + 1, base + 2, base + 2, base + 1, base + 3]
    return pos, nrm, idx


def layered_rig() -> bytes:
    s = Scene4()
    mat = s.material({"name": "grey", "pbrMetallicRoughness": {"baseColorFactor": [0.8, 0.8, 0.8, 1.0],
                                                               "metallicFactor": 0.0, "roughnessFactor": 0.8}})
    worlds = []
    for name, parent, t, _ in RIG_BONES:
        base = worlds[parent] if parent >= 0 else (0.0, 0.0, 0.0)
        worlds.append(tuple(base[k] + t[k] for k in range(3)))
    pos, nrm, joints, idx = [], [], [], []
    for j, (_, _, _, box) in enumerate(RIG_BONES):
        if box is None:
            continue
        w = worlds[j]
        bp, bn, bi = box_faces(tuple(box[0][k] + w[k] for k in range(3)), tuple(box[1][k] + w[k] for k in range(3)))
        idx += [len(pos) + i for i in bi]
        pos += bp
        nrm += bn
        joints += [(j, 0, 0, 0)] * len(bp)
    prim = {"attributes": {"POSITION": s.vec(pos, "VEC3", minmax=True), "NORMAL": s.vec(nrm, "VEC3"),
                           "JOINTS_0": s.u16x4(joints),
                           "WEIGHTS_0": s.vec([(1.0, 0.0, 0.0, 0.0)] * len(pos), "VEC4")},
            "indices": s.add(struct.pack(f"<{len(idx)}H", *idx), "SCALAR", len(idx), 5123, target=34963),
            "material": mat}
    s.doc["meshes"].append({"name": "body", "primitives": [prim]})
    s.node({"name": "body", "mesh": 0, "skin": 0})
    first = len(s.doc["nodes"])
    for j, (name, parent, t, _) in enumerate(RIG_BONES):
        n: dict = {"name": name}
        if any(t):
            n["translation"] = list(t)
        children = [first + c for c, b in enumerate(RIG_BONES) if b[1] == j]
        if children:
            n["children"] = children
        s.node(n, root=parent < 0)
    ibm = []
    for w in worlds:
        ibm += [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, -w[0], -w[1], -w[2], 1.0]
    s.doc["skins"] = [{"joints": list(range(first, first + len(RIG_BONES))),
                       "inverseBindMatrices": s.add(f32(ibm), "MAT4", len(RIG_BONES)), "skeleton": first}]
    node = {name: first + j for j, (name, _, _, _) in enumerate(RIG_BONES)}

    def rotations(name: str, times: list[float], axis: int, degrees: list[float]) -> tuple[dict, dict]:
        i = s.add(f32(times), "SCALAR", len(times), minmax=([times[0]], [times[-1]]))
        o = s.add(f32([c for d in degrees for c in quat_axis(axis, d)]), "VEC4", len(degrees))
        return {"input": i, "output": o}, {"target": {"node": node[name], "path": "rotation"}}

    for anim, keys, tracks in (
            ("walk", [0.0, 0.25, 0.5, 0.75, 1.0],
             [("leg_L", 0, [0, 30, 0, -30, 0]), ("leg_R", 0, [0, -30, 0, 30, 0]),
              ("arm_L", 0, [0, -20, 0, 20, 0]), ("arm_R", 0, [0, 20, 0, -20, 0])]),
            ("attack", [0.0, 0.25, 0.5],
             [("arm_L", 0, [0, -90, 0]), ("arm_R", 0, [0, -90, 0]),
              ("leg_L", 2, [0, 45, 0]), ("leg_R", 2, [0, -45, 0])])):
        samplers, channels = [], []
        for name, axis, degrees in tracks:
            smp, ch = rotations(name, keys, axis, [float(d) for d in degrees])
            ch["sampler"] = len(samplers)
            samplers.append(smp)
            channels.append(ch)
        s.animation(samplers, channels, name=anim)
    return s.bytes()


FOX_DIR = "../glTF-Sample-Assets/Models/Fox/glTF/"  # relative to tests/assets/f04


def fox_x10() -> bytes:
    """Plan F4 Task 7 bench scene: 10 copies of Fox's node hierarchy and skin in a 5 x 2 grid (60 units apart in X, 180
    in Z; Fox's POSITION box is about 25 x 79 x 155), sharing Fox's mesh, material, texture and buffer (relative URIs
    to the Sample-Assets copy, which is read here). Copy k's joint root and skinned mesh node (both scene roots, as in
    Fox) carry its grid translation (glTF-Validator warns that the mesh node's own transform does not move a skinned
    mesh: it is there for the scene bounds / fit camera), and every node / animation name gets the suffix "_c<k>". Animations: 0..9 = each copy's Survey (Fox animation 0, the
    default set: 10 entries), 10..19 = each copy's Walk (Fox animation 1; each overlaps its copy's Survey, so the default
    set stays at 10), for the layered bench (Walk full body + Survey masked to b_Spine01_02_c<k>)."""
    src = json.loads((REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models" / "Fox" / "glTF" / "Fox.gltf")
                     .read_text(encoding="utf-8"))
    per = len(src["nodes"])
    doc: dict = {"asset": {"version": "2.0", "generator": GENERATOR,
                           "copyright": src["asset"].get("copyright", "") + " (10 copies, scripts/make_f04_assets.py)"},
                 "scene": 0, "scenes": [{"nodes": []}], "nodes": [], "skins": [], "animations": []}
    for key in ("accessors", "bufferViews", "materials", "meshes", "samplers", "textures"):
        doc[key] = src[key]
    doc["buffers"] = [dict(b, uri=FOX_DIR + b["uri"]) for b in src["buffers"]]
    doc["images"] = [dict(i, uri=FOX_DIR + i["uri"]) for i in src["images"]]
    copies = 10
    roots = src["scenes"][0]["nodes"]  # Fox: the joint hierarchy root and the skinned mesh node, both untransformed
    assert all(not any(key in src["nodes"][r] for key in ("matrix", "translation", "rotation", "scale")) for r in roots)
    first = 0  # node k * per + n = copy k of Fox node n
    for k in range(copies):
        base = first + k * per
        x, z = (k % 5 - 2) * 60.0, (k // 5 - 0.5) * 180.0
        for i, n in enumerate(src["nodes"]):
            c = dict(n)
            if i in roots:  # the copy's place: on the joint root and on the mesh node (scene bounds, fit camera)
                c["translation"] = [x, 0.0, z]
                doc["scenes"][0]["nodes"].append(base + i)
            if "name" in c:
                c["name"] = f"{c['name']}_c{k}"
            if "children" in c:
                c["children"] = [base + ch for ch in c["children"]]
            if "skin" in c:
                c["skin"] = k
            doc["nodes"].append(c)
        skin = dict(src["skins"][0], joints=[base + j for j in src["skins"][0]["joints"]])
        if "skeleton" in skin:
            skin["skeleton"] = base + skin["skeleton"]
        doc["skins"].append(skin)
    for a in (0, 1):  # Survey copies, then Walk copies
        anim = src["animations"][a]
        for k in range(copies):
            base = first + k * per
            channels = [{"sampler": c["sampler"], "target": dict(c["target"], node=base + c["target"]["node"])}
                        for c in anim["channels"]]
            doc["animations"].append({"name": f"{anim['name']}_c{k}", "samplers": anim["samplers"],
                                      "channels": channels})
    return dumps(doc)


def task7_fixtures(files: dict[str, bytes]) -> None:
    files["layered_rig.gltf"] = layered_rig()
    files["fox-x10.gltf"] = fox_x10()


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if a committed fixture is stale or missing")
    ap.add_argument("--probes", action="store_true", help="print the Task 4 golden probe pixels (fit camera, 256 x 256)")
    args = ap.parse_args(argv)
    if args.probes:
        for name, (x, y) in task4_probes().items():
            print(f"{name}: x {x} y {y}")
        return 0
    files = fixtures()
    if args.check:
        stale = [rel for rel, data in files.items() if not (OUT / rel).is_file() or (OUT / rel).read_bytes() != data]
        extra = sorted(str(p.relative_to(OUT)).replace("\\", "/") for p in OUT.rglob("*")
                       if p.is_file() and str(p.relative_to(OUT)).replace("\\", "/") not in files)
        if stale or extra:
            print("make_f04_assets: stale or missing: " + ", ".join(stale) +
                  (("; not generated: " + ", ".join(extra)) if extra else "") +
                  " (run python scripts/make_f04_assets.py)", file=sys.stderr)
            return 1
        print(f"make_f04_assets: {len(files)} fixtures up to date")
        return 0
    for rel, data in files.items():
        p = OUT / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    print(f"make_f04_assets: wrote {len(files)} files under {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
