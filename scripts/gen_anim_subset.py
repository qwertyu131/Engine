"""Animated reference subset of glTF-Sample-Assets (plan F4 Task 6, spec §7.3, §14 K-C).

Usage:
    python scripts/gen_anim_subset.py [--check]          writes / checks tests/golden/f04/anim_subset.json
    python scripts/gen_anim_subset.py --refgen-times     prints the refgen --times value "<Model>=t1,t2;..."
    python scripts/gen_anim_subset.py --refgen-models    prints the refgen --models value (the included models)
    python scripts/gen_anim_subset.py --cases [--check]   writes / checks the anim cases of tests/golden/f04/cases.json

Included: every model of tests/assets/glTF-Sample-Assets/Models (the pinned commit of tests/assets/assets.lock.json)
whose plain variant (glTF, else glTF-Binary) has animations, skins or morph targets, uses no extension outside F3's
ALLOWED (scripts/gen_core_subset.py) plus KHR_animation_pointer and KHR_meshopt_compression, and whose
KHR_animation_pointer channels all resolve to a target that is not Off (the Off rules of engine/scene/Animation.cpp
resolvePointer, mirrored in off_extension()).
Deferred ("needs <ext>, F6"): a model whose plain variant uses an extension the engine renders from F6
(engine/asset/Extensions.cpp LaterPhase entries), or one with an Off pointer. Plan F6 Task 3: the deferred F4 animated
assets of plan F6 Task 9 (TASK9_DEFERRED) stay deferred once their extensions render (TASK9_REASON): Task 9 moves them
into the set with their references. Extensions outside the registry (e.g.
KHR_materials_scatter, docs/gltf-extensions.md) are ignored with a warning by the loader (§7.2) and are not a reason.
Excluded with a reason: EXCLUDED below. Not in the set: models with skins / morph targets but no animation
(MorphPrimitivesTest: F3 covers it; refgen refuses t = 0).

Timestamps: T = the largest duration (gltfAnimation.maxTime: the largest input accessor max) of the default played set
(gltf.js nonDisjointAnimations); times = {0.3 T, 0.7 T}, rounded to 3 decimals. A time within 0.005 s of a key of a STEP
sampler of the default set (compared with the time wrapped by that animation's duration, t % d) is moved by +0.013 s
until it is not. The time text (3 decimals) is the refgen --times value, the reference file name <Model>@<t>.png and
the case "time". EXTRA_TIMES adds times beyond the rule (models[].extraTimes, Task 6 review: BoxAnimated 0.600, where
its rule references equal the t = 0 image); NOTES records reference pairs that cannot tell the rule times apart.

Cases (--cases) per included model and time, names anim.<case>.t<t>.<leg>:
  vulkan, d3d11   r.ReferenceMode=1, pngChannels 3, 512 x 512, vs tests/golden/ref/sample-viewer-anim/<Model>@<t>.png,
                  "set": "anim", threshold 0.05;
  d3d11-fl10_0    for models with skins or morph targets, plus AnimatedCube as a control: d3d11FeatureLevel 10_0 vs the
                  same reference, threshold 0.10, "K-C T0 FALLBACK sanity vs Sample-Viewer", "set": "anim-t0";
  fl10_0_vs_fl11  compare case: the T0 render vs the FL11 d3d11 render <= 0.01, "K-C T0 regression vs own T1".
Per-case thresholds, reasons and expectedFail entries are kept from the existing cases.json; "include" is kept.

Stdlib only.
"""
from __future__ import annotations

import argparse
import base64
import json
import re
import struct
import sys
from pathlib import Path
from urllib.parse import unquote

REPO = Path(__file__).resolve().parents[1]
MODELS = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models"
OUT = REPO / "tests" / "golden" / "f04" / "anim_subset.json"
CASES = REPO / "tests" / "golden" / "f04" / "cases.json"
REF_DIR = REPO / "tests" / "golden" / "ref" / "sample-viewer-anim"
LOCK = REPO / "tests" / "assets" / "assets.lock.json"
EXTENSIONS_CPP = REPO / "engine" / "asset" / "Extensions.cpp"

F3_ALLOWED = {"KHR_draco_mesh_compression", "EXT_meshopt_compression", "KHR_mesh_quantization", "KHR_texture_basisu",
              "EXT_texture_webp", "KHR_lights_punctual"}  # scripts/gen_core_subset.py ALLOWED
ALLOWED = F3_ALLOWED | {"KHR_animation_pointer", "KHR_meshopt_compression"}
EXCLUDED: dict[str, str] = {
    "VirtualCity": "F3 expectedFail (tests/golden/f03/cases.json): a texture used as both baseColor (sRGB) and "
                   "occlusion (linear); not an animation cause",
}
BACKENDS = ("vulkan", "d3d11")
T0_CONTROL = "AnimatedCube"  # no skin / morph: the T0 leg's control
SET_ANIM, SET_T0 = "anim", "anim-t0"
THRESHOLD, REASON = 0.05, "plan F4 Task 6 default gate vs Sample-Viewer at the same timestamp (mean FLIP <= 0.05)"
T0_THRESHOLD, T0_REASON = 0.10, "K-C T0 FALLBACK sanity vs Sample-Viewer (mean FLIP <= 0.10)"
CMP_THRESHOLD, CMP_REASON = 0.01, "K-C T0 regression vs own T1: the FL10_0 render vs the FL11 render (<= 0.01)"
STEP_NEAR, STEP_MOVE = 0.005, 0.013
# Plan F6 Task 9 ("Deferred F4 animated assets"): these join the animated subset in Task 9, not when an earlier F6 task
# flips the last extension they need (plan F6 Task 3 flips KHR_node_visibility: CubeVisibility, LightVisibility).
TASK9_DEFERRED = {"AnimationPointerUVs", "PotOfCoalsAnimationPointer", "CubeVisibility", "LightVisibility",
                  "ChronographWatch", "CommercialRefrigerator", "DiffuseTransmissionPlant", "IridescentDishWithOlives",
                  "ScatterAnemone", "ScatterPlant"}
TASK9_REASON = "renders from plan F6 Task 9 (a deferred F4 animated asset whose extensions render since F6 Task 3)"
# Task 6 review: times beyond the {0.3 T, 0.7 T} rule, with the reason, and notes on reference pairs that cannot tell
# the two rule times apart. Both are written into anim_subset.json (models[].extraTimes / models[].note).
EXTRA_TIMES: dict[str, list[str]] = {"BoxAnimated": ["0.600"]}
NOTES: dict[str, str] = {
    "BoxAnimated": "the 0.3 T / 0.7 T references (1.112, 2.596) are sha256-identical to the t = 0 reference "
                   "sample-viewer/BoxAnimated.png (the animated inner box is outside the rest-pose fit frame at both "
                   "times), so those cases cannot detect an animation regression; extra time 0.600 s, where the inner "
                   "box rises into the frame, is added (Task 6 review)",
    "MeshoptCubeTest": "the 0.3 T and 0.7 T references are sha256-identical (the animation mirrors around T / 2); "
                       "there is no t = 0 reference (outside the F3 subset)",
    "RecursiveSkeletons": "the 0.3 T and 0.7 T references are sha256-identical (the animation mirrors around T / 2); "
                          "both differ from the t = 0 reference sample-viewer/RecursiveSkeletons.png",
}
CASE_CHARS = re.compile(r"[^A-Za-z0-9_.-]")


def rel(p: Path) -> str:
    return p.relative_to(REPO).as_posix()


def later_phase_extensions() -> dict[str, str]:
    """name -> phase of the LaterPhase entries of engine/asset/Extensions.cpp (the engine's extension registry)."""
    text = EXTENSIONS_CPP.read_text(encoding="utf-8")
    return {m.group(1): m.group(2) for m in re.finditer(r'Entry\{"([^"]+)", \{S::LaterPhase, "([^"]+)"', text)}


class Gltf:
    """The JSON of a .gltf / .glb and access to its buffers (for STEP sampler keys)."""

    def __init__(self, path: Path):
        self.path = path
        data = path.read_bytes()
        self.bin = None
        if path.suffix.lower() == ".glb":
            (jlen,) = struct.unpack_from("<I", data, 12)
            self.doc = json.loads(data[20:20 + jlen].decode("utf-8"))
            off = 20 + jlen
            if off + 8 <= len(data):
                (blen,) = struct.unpack_from("<I", data, off)
                self.bin = data[off + 8:off + 8 + blen]
        else:
            self.doc = json.loads(data.decode("utf-8-sig"))

    def extensions(self) -> list[str]:
        return sorted(set(self.doc.get("extensionsUsed", [])) | set(self.doc.get("extensionsRequired", [])))

    def buffer(self, index: int) -> bytes:
        b = self.doc["buffers"][index]
        uri = b.get("uri")
        if uri is None:
            if self.bin is None:
                raise SystemExit(f"gen_anim_subset: {rel(self.path)}: buffer {index} has no data")
            return self.bin
        if uri.startswith("data:"):
            return base64.b64decode(uri.split(",", 1)[1])
        return (self.path.parent / unquote(uri)).read_bytes()

    def scalar_floats(self, accessor: int) -> list[float]:
        a = self.doc["accessors"][accessor]
        where = f"{rel(self.path)}: accessor {accessor}"
        if a.get("type") != "SCALAR" or a.get("componentType") != 5126 or "sparse" in a or "bufferView" not in a:
            raise SystemExit(f"gen_anim_subset: {where}: a STEP sampler input must be a plain FLOAT SCALAR accessor")
        view = self.doc["bufferViews"][a["bufferView"]]
        if any(e in view.get("extensions", {}) for e in ("EXT_meshopt_compression", "KHR_meshopt_compression")):
            raise SystemExit(f"gen_anim_subset: {where}: STEP sampler keys in a meshopt-compressed bufferView "
                             f"(not decoded here)")
        data = self.buffer(view["buffer"])
        stride = view.get("byteStride", 4)
        base = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        return [struct.unpack_from("<f", data, base + i * stride)[0] for i in range(a["count"])]


def plain_file(model_dir: Path) -> Path | None:
    for variant, ext in (("glTF", ".gltf"), ("glTF-Binary", ".glb")):
        d = model_dir / variant
        if d.is_dir():
            files = sorted(p for p in d.iterdir() if p.suffix.lower() == ext)
            if files:
                return files[0]
    return None


def pointer_of(ch: dict) -> str | None:
    t = ch.get("target", {})
    if t.get("path") != "pointer":
        return None
    return t.get("extensions", {}).get("KHR_animation_pointer", {}).get("pointer")


# Plan F6 Task 2: the base textureInfos whose KHR_texture_transform pointers resolve (MaterialUv*).
BASE_TEXTURES = (("pbrMetallicRoughness", "baseColorTexture"), ("pbrMetallicRoughness", "metallicRoughnessTexture"),
                 ("normalTexture",), ("occlusionTexture",), ("emissiveTexture",))


def off_extension(pointer: str, later: dict[str, str] | None = None) -> str | None:
    """engine/scene/Animation.cpp resolvePointer's Off rules: the extension a recognised pointer needs (rendered from
    F6), else None. Segments split at '/' then unescaped (~1 -> '/', ~0 -> '~'). Plan F6 Task 3: emissive strength,
    ior and node visibility pointers resolve (a kind or Unsupported), never Off. Plan F6 Task 7 (the model caught up
    with Tasks 2-6): a base texture's KHR_texture_transform resolves (Task 2), and a material extension that is no
    LaterPhase entry of Extensions.cpp (`later`, default: read it) renders, so its values and its textures'
    transforms resolve (or are Unsupported, e.g. retroreflection), never Off; a LaterPhase material extension is Off
    with its name, any other texture transform Off "KHR_texture_transform"."""
    if later is None:
        later = later_phase_extensions()
    seg = [s.replace("~1", "/").replace("~0", "~") for s in pointer.split("/")[1:]]
    if len(seg) >= 4 and seg[2] == "extensions" and (
            (seg[0] == "materials" and seg[3] in ("KHR_materials_emissive_strength", "KHR_materials_ior")) or
            (seg[0] == "nodes" and seg[3] == "KHR_node_visibility")):
        return None
    if len(seg) >= 4 and seg[0] == "materials" and seg[2] == "extensions" and seg[3].startswith("KHR_materials_"):
        return seg[3] if seg[3] in later else None
    if seg and seg[0] == "materials" and len(seg) >= 3:
        for base in BASE_TEXTURES:
            n = len(base)
            if tuple(seg[2:2 + n]) == base and seg[2 + n:4 + n] == ["extensions", "KHR_texture_transform"]:
                return None
    for i in range(len(seg) - 1):
        if seg[i] == "extensions" and seg[i + 1] == "KHR_texture_transform":
            return "KHR_texture_transform"
    return None


def channel_property(doc: dict, ch: dict) -> str:
    """gltf.js computeDisjointAnimations getAnimationProperty (as engine/scene/Animation.cpp propertyOf)."""
    t = ch.get("target", {})
    path = t.get("path")
    if path == "pointer":
        return pointer_of(ch) or ""
    node = t.get("node")
    n = str(node) if node is not None else "undefined"
    if path in ("translation", "rotation", "scale"):
        return f"/nodes/{n}/{path}"
    if node is not None and "weights" in doc["nodes"][node]:
        return f"/nodes/{n}/weights"
    mesh = doc["nodes"][node].get("mesh") if node is not None else None
    return f"/meshes/{mesh if mesh is not None else 'undefined'}/weights"


def default_set(doc: dict) -> list[int]:
    taken: set[str] = set()
    out = []
    for i, a in enumerate(doc.get("animations", [])):
        props = [channel_property(doc, c) for c in a.get("channels", [])]
        if not any(p in taken for p in props):
            taken.update(props)
            out.append(i)
    return out


def duration(g: Gltf, anim: dict) -> float:
    d = 0.0
    for c in anim.get("channels", []):
        acc = g.doc["accessors"][anim["samplers"][c["sampler"]]["input"]]
        if "max" not in acc:
            raise SystemExit(f"gen_anim_subset: {rel(g.path)}: animation input accessor without max")
        d = max(d, float(acc["max"][0]))
    return d


def pick_times(longest: float, step: list[tuple[float, list[float]]]) -> list[str]:
    """{0.3 T, 0.7 T} rounded to 3 decimals; a time within STEP_NEAR of a STEP key (time wrapped by that animation's
    duration) moves by STEP_MOVE until it is not. `step` = (animation duration, keys) per STEP sampler of the set."""
    out = []
    for f in (0.3, 0.7):
        t = round(longest * f, 3)
        for _ in range(1000):
            near = False
            for d, keys in step:
                w = t % d if d > 0 else 0.0
                if any(abs(w - k) <= STEP_NEAR + 1e-12 for k in keys):
                    near = True
                    break
            if not near:
                break
            t = round(t + STEP_MOVE, 3)
        else:
            raise SystemExit(f"gen_anim_subset: no time near {f} x {longest} away from the STEP keys")
        out.append(f"{t:.3f}")
    return out


def build() -> dict:
    lock = json.loads(LOCK.read_text(encoding="utf-8"))
    later = later_phase_extensions()
    models, deferred, excluded, not_animated = [], [], [], []
    for d in sorted((p for p in MODELS.iterdir() if p.is_dir()), key=lambda p: p.name):
        f = plain_file(d)
        if f is None:
            continue
        g = Gltf(f)
        doc = g.doc
        anims = doc.get("animations", [])
        skin = bool(doc.get("skins"))
        morph = any(p.get("targets") for m in doc.get("meshes", []) for p in m.get("primitives", []))
        if not (anims or skin or morph):
            continue
        name = d.name
        ext = g.extensions()
        needs = sorted(e for e in ext if e not in ALLOWED and e in later)
        if needs:
            deferred.append({"name": name, "reason": f"needs {', '.join(needs)}, F6"})
            continue
        off = sorted({e for a in anims for c in a.get("channels", []) for p in [pointer_of(c)] if p
                      for e in [off_extension(p, later)] if e})
        if off:
            deferred.append({"name": name, "reason": f"needs {', '.join(off)} (KHR_animation_pointer Off), F6"})
            continue
        if name in TASK9_DEFERRED:
            deferred.append({"name": name, "reason": TASK9_REASON})
            continue
        if name in EXCLUDED:
            excluded.append({"name": name, "reason": EXCLUDED[name]})
            continue
        if not anims:
            not_animated.append({"name": name, "reason": "skins / morph targets without an animation: F3 covers its "
                                                         "t = 0 pose (refgen --times refuses t = 0)"})
            continue
        dset = default_set(doc)
        durations = {i: duration(g, anims[i]) for i in dset}
        longest = max(durations.values())
        step = []
        for i in dset:
            a = anims[i]
            used = sorted({c["sampler"] for c in a.get("channels", [])})
            for s in used:
                smp = a["samplers"][s]
                if smp.get("interpolation", "LINEAR") == "STEP":
                    step.append((durations[i], g.scalar_floats(smp["input"])))
        models.append({"name": name, "case": CASE_CHARS.sub("_", name), "file": rel(f), "extensions": ext,
                       "animations": len(anims), "defaultSet": dset, "duration": longest,
                       "stepSamplers": len(step), "skin": skin, "morph": morph,
                       "t0": skin or morph or name == T0_CONTROL, "times": pick_times(longest, step)})
        if name in EXTRA_TIMES:
            models[-1]["extraTimes"] = EXTRA_TIMES[name]
        if name in NOTES:
            models[-1]["note"] = NOTES[name]
    return {
        "generator": "scripts/gen_anim_subset.py",
        "comment": "Plan F4 Task 6 animated reference subset. Generated: do not edit, run the script.",
        "sampleAssetsCommit": lock["glTF-Sample-Assets"]["commit"],
        "allowedExtensions": sorted(ALLOWED),
        "models": models,
        "deferred": deferred,
        "excluded": excluded,
        "notAnimated": not_animated,
    }


def dumps(doc: dict) -> str:
    return json.dumps(doc, indent=2, ensure_ascii=False) + "\n"


def all_times(model: dict) -> list[str]:
    """The rule times {0.3 T, 0.7 T}, then the model's extra times (EXTRA_TIMES)."""
    return model["times"] + model.get("extraTimes", [])


def refgen_times(subset: dict) -> str:
    return ";".join(f"{m['name']}={','.join(all_times(m))}" for m in subset["models"])


def anim_cases(subset: dict, previous: dict[str, dict]) -> list[dict]:
    cases = []

    def keep(c: dict) -> dict:
        old = previous.get(c["name"])
        if old:
            for k in ("thresholdFlip", "thresholdReason", "expectedFail"):
                if k in old:
                    c[k] = old[k]
        return c

    for m in subset["models"]:
        for t in all_times(m):
            base = f"anim.{m['case']}.t{t}"
            ref = f"../ref/sample-viewer-anim/{m['name']}@{t}.png"
            common = {"scene": m["file"], "width": 512, "height": 512, "time": float(t), "cvars": ["r.ReferenceMode=1"],
                      "pngChannels": 3, "ref": ref}
            for b in BACKENDS:
                cases.append(keep({"name": f"{base}.{b}", "backend": b, **common, "thresholdFlip": THRESHOLD,
                                   "thresholdReason": REASON, "set": SET_ANIM}))
            if m["t0"]:
                cases.append(keep({"name": f"{base}.d3d11-fl10_0", "backend": "d3d11", **common,
                                   "d3d11FeatureLevel": "10_0", "thresholdFlip": T0_THRESHOLD,
                                   "thresholdReason": T0_REASON, "set": SET_T0}))
                cases.append(keep({"name": f"{base}.fl10_0_vs_fl11", "test": f"{base}.d3d11-fl10_0",
                                   "compareWith": f"{base}.d3d11", "thresholdFlip": CMP_THRESHOLD,
                                   "thresholdReason": CMP_REASON}))
    return cases


def cases_text(subset: dict) -> tuple[str, int]:
    manifest = json.loads(CASES.read_text(encoding="utf-8"))
    previous = {c["name"]: c for c in manifest["cases"]}
    new = dict(manifest)
    new["comment"] = ("Plan F4 golden phase. Includes the Task 3 smoke and Task 4 deform manifests; the cases below are "
                      "the Task 6 animated Sample-Viewer cases, generated by scripts/gen_anim_subset.py --cases "
                      "(thresholds, reasons and expectedFail entries are kept on regeneration).")
    new["cases"] = [c for c in manifest["cases"] if not c["name"].startswith("anim.")] + anim_cases(subset, previous)
    return json.dumps(new, indent=2, ensure_ascii=False) + "\n", len(new["cases"])


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if the committed file is stale")
    ap.add_argument("--cases", action="store_true", help="write / check the anim cases of cases.json")
    ap.add_argument("--refgen-times", action="store_true", help="print the refgen --times value")
    ap.add_argument("--refgen-models", action="store_true", help="print the refgen --models value")
    args = ap.parse_args(argv)
    subset = build()
    if args.refgen_times:
        print(refgen_times(subset))
        return 0
    if args.refgen_models:
        print(",".join(m["name"] for m in subset["models"]))
        return 0
    if args.cases:
        text, n = cases_text(subset)
        if args.check:
            if text != CASES.read_text(encoding="utf-8"):
                print("gen_anim_subset: tests/golden/f04/cases.json anim cases are stale "
                      "(run python scripts/gen_anim_subset.py --cases)", file=sys.stderr)
                return 1
            print(f"gen_anim_subset: {n} cases up to date")
            return 0
        CASES.write_text(text, encoding="utf-8", newline="\n")
        print(f"gen_anim_subset: wrote {n} cases to {CASES}")
        return 0
    text = dumps(subset)
    if args.check:
        if not OUT.is_file() or OUT.read_text(encoding="utf-8") != text:
            print("gen_anim_subset: tests/golden/f04/anim_subset.json is stale (run python scripts/gen_anim_subset.py)",
                  file=sys.stderr)
            return 1
        print(f"gen_anim_subset: {len(subset['models'])} models up to date")
        return 0
    OUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"gen_anim_subset: wrote {len(subset['models'])} models, {len(subset['deferred'])} deferred to {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
