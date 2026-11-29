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
               1 -> 0 -> -1 over t = 0..2).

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
    return files



def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if a committed fixture is stale or missing")
    args = ap.parse_args(argv)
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
