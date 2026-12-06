"""Animated reference subset of glTF-Sample-Assets (plan F4 Task 6, spec §7.3, §14 K-C).

Usage:
    python scripts/gen_anim_subset.py [--check]          writes / checks tests/golden/f04/anim_subset.json
    python scripts/gen_anim_subset.py --refgen-times [--phase f04|f06]
                                                         prints the refgen --times value "<Model>=t1,t2;..."
    python scripts/gen_anim_subset.py --refgen-models [--phase f04|f06]
                                                         prints the refgen --models value (the included models with a
                                                         Sample-Viewer reference; --phase: of that phase only)
    python scripts/gen_anim_subset.py --cases [--check]   writes / checks the anim cases of tests/golden/f04/cases.json
                                                         and tests/golden/f06/anim_cases.json

Included: every model of tests/assets/glTF-Sample-Assets/Models (the pinned commit of tests/assets/assets.lock.json)
whose plain variant (glTF, else glTF-Binary) has animations, skins or morph targets, uses no extension outside F3's
ALLOWED (scripts/gen_core_subset.py) plus KHR_animation_pointer and KHR_meshopt_compression, or only extensions the engine
renders (no LaterPhase entry of engine/asset/Extensions.cpp).
Deferred ("needs <ext>, <phase>"): a model whose plain variant uses an extension the engine renders from a later phase
(engine/asset/Extensions.cpp LaterPhase entries). Plan F6 Task 9: resolvePointer has no Off rule any more (every pointer
resolves to a kind or is Unsupported), so no model is deferred for a pointer; the deferred F4 animated assets (F6_MODELS)
joined the set with "phase": "f06" (every other model "phase": "f04"). Extensions outside the registry (e.g.
KHR_materials_scatter, docs/gltf-extensions.md) are ignored with a warning by the loader (§7.2) and are not a reason
(Scatter* assets compare with scatter ignored on both sides).
Reference: "own" for the KHR_node_visibility models (OWN_REFERENCE: Sample-Viewer 1.1.0 has no node visibility code),
else "sample-viewer". Own models are not in the refgen lines.
Excluded with a reason: EXCLUDED below. Not in the set: models with skins / morph targets but no animation
(MorphPrimitivesTest: F3 covers it; refgen refuses t = 0).

Timestamps: T = the largest duration (gltfAnimation.maxTime: the largest input accessor max) of the default played set
(gltf.js nonDisjointAnimations); times = {0.3 T, 0.7 T}, rounded to 3 decimals. A time within 0.005 s of a key of a STEP
sampler of the default set (compared with the time wrapped by that animation's duration, t % d) is moved by +0.013 s
until it is not. The time text (3 decimals) is the refgen --times value, the reference file name <Model>@<t>.png and
the case "time". EXTRA_TIMES adds times beyond the rule (models[].extraTimes, Task 6 review: BoxAnimated 0.600, where
its rule references equal the t = 0 image); NOTES records reference pairs that cannot tell the rule times apart.

Cases (--cases) per included model and time, names anim.<case>.t<t>.<leg>; phase f04 models go to
tests/golden/f04/cases.json (unchanged by plan F6), phase f06 models to tests/golden/f06/anim_cases.json with the sets
"f06-anim" / "f06-anim-t0" (an own model: vs ../ref/f06/anim.<case>.t<t>.png at 0.01, with probes kept from the existing
file; a model in HAND_WRITTEN gets no generated case):
  vulkan, d3d11   r.ReferenceMode=1, pngChannels 3, 512 x 512, vs tests/golden/ref/sample-viewer-anim/<Model>@<t>.png,
                  "set": "anim", threshold 0.05;
  d3d11-fl10_0    for models with skins or morph targets, plus AnimatedCube as a control: d3d11FeatureLevel 10_0 vs the
                  same reference, threshold 0.10, "K-C T0 FALLBACK sanity vs Sample-Viewer", "set": "anim-t0";
  fl10_0_vs_fl11  compare case: the T0 render vs the FL11 d3d11 render <= 0.01, "K-C T0 regression vs own T1".
Per-case thresholds, reasons, expectedFail entries and probes are kept from the existing file; "include" is kept.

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
F6_CASES = REPO / "tests" / "golden" / "f06" / "anim_cases.json"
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
F6_SET_ANIM, F6_SET_T0 = "f06-anim", "f06-anim-t0"
OWN_THRESHOLD = 0.01
OWN_REASON = ("own golden (KHR_node_visibility: no Sample-Viewer 1.1.0 code; plan F6 Global Constraints): regression "
              "gate mean FLIP <= 0.01")
THRESHOLD, REASON = 0.05, "plan F4 Task 6 default gate vs Sample-Viewer at the same timestamp (mean FLIP <= 0.05)"
T0_THRESHOLD, T0_REASON = 0.10, "K-C T0 FALLBACK sanity vs Sample-Viewer (mean FLIP <= 0.10)"
CMP_THRESHOLD, CMP_REASON = 0.01, "K-C T0 regression vs own T1: the FL10_0 render vs the FL11 render (<= 0.01)"
STEP_NEAR, STEP_MOVE = 0.005, 0.013
# Plan F6 Task 9 ("Deferred F4 animated assets"): the F4 animated assets deferred to F6, now in the set with phase "f06"
# (their cases: tests/golden/f06/anim_cases.json).
F6_MODELS = {"AnimationPointerUVs", "PotOfCoalsAnimationPointer", "CubeVisibility", "LightVisibility",
             "ChronographWatch", "CommercialRefrigerator", "DiffuseTransmissionPlant", "IridescentDishWithOlives",
             "ScatterAnemone", "ScatterPlant"}
# No Sample-Viewer 1.1.0 code for KHR_node_visibility: own goldens (refgen does not render them).
OWN_REFERENCE = {"CubeVisibility", "LightVisibility"}
# Models whose anim cases are hand-written elsewhere (no generated set).
HAND_WRITTEN: dict[str, str] = {
    "CubeVisibility": "plan F6 Task 3 hand-written own-golden cases with probes in tests/golden/f06/cases.json at the "
                      "same times (t = 0, 1.513, 3.513)",
}
# Task 6 review: times beyond the {0.3 T, 0.7 T} rule, with the reason, and notes on reference pairs that cannot tell
# the two rule times apart. Both are written into anim_subset.json (models[].extraTimes / models[].note).
EXTRA_TIMES: dict[str, list[str]] = {"BoxAnimated": ["0.600"], "LightVisibility": ["1.013"]}
NOTES: dict[str, str] = {
    "BoxAnimated": "the 0.3 T / 0.7 T references (1.112, 2.596) are sha256-identical to the t = 0 reference "
                   "sample-viewer/BoxAnimated.png (the animated inner box is outside the rest-pose fit frame at both "
                   "times), so those cases cannot detect an animation regression; extra time 0.600 s, where the inner "
                   "box rises into the frame, is added (Task 6 review)",
    "MeshoptCubeTest": "the 0.3 T and 0.7 T references are sha256-identical (the animation mirrors around T / 2); "
                       "there is no t = 0 reference (outside the F3 subset)",
    "LightVisibility": "the rule times 1.513 and 3.513 both fall in a hidden STEP interval of the blinking blue spot "
                       "light (KHR_node_visibility keys every 0.5 s, visible 1 / 0 alternating from t = 0), so extra "
                       "time 1.013 s, where it is visible, is added (plan F6 Task 9); own golden with the scene's "
                       "punctual lights (r.ReferenceMode.Punctual=1: the visibility checked is that of lights)",
    "PotOfCoalsAnimationPointer": "the 0.3 T and 0.7 T references are sha256-identical, and so are this renderer's "
                                  "renders: its two channels rotate the normal texture by 0.6 pi / 1.4 pi and the "
                                  "thickness texture by 1.4 pi / 0.6 pi at 1.2 / 2.8 s, i.e. by -theta at one time and "
                                  "+theta at the other (mod 2 pi), and the result does not change the image",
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
            deferred.append({"name": name, "reason": f"needs {', '.join(needs)}, "
                                                     f"{', '.join(sorted({later[e] for e in needs}))}"})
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
        models.append({"name": name, "case": CASE_CHARS.sub("_", name), "file": rel(f),
                       "phase": "f06" if name in F6_MODELS else "f04",
                       "reference": "own" if name in OWN_REFERENCE else "sample-viewer", "extensions": ext,
                       "animations": len(anims), "defaultSet": dset, "duration": longest,
                       "stepSamplers": len(step), "skin": skin, "morph": morph,
                       "t0": skin or morph or name == T0_CONTROL, "times": pick_times(longest, step)})
        if name in EXTRA_TIMES:
            models[-1]["extraTimes"] = EXTRA_TIMES[name]
        if name in NOTES:
            models[-1]["note"] = NOTES[name]
    return {
        "generator": "scripts/gen_anim_subset.py",
        "comment": "Plan F4 Task 6 animated reference subset (plan F6 Task 9: the deferred F4 animated assets joined it "
                   "with phase f06). Generated: do not edit, run the script.",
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


def refgen_models(subset: dict, phase: str | None = None) -> list[dict]:
    """The models refgen renders: a Sample-Viewer reference, of `phase` when given."""
    return [m for m in subset["models"]
            if m["reference"] == "sample-viewer" and (phase is None or m["phase"] == phase)]


def refgen_times(subset: dict, phase: str | None = None) -> str:
    return ";".join(f"{m['name']}={','.join(all_times(m))}" for m in refgen_models(subset, phase))


def anim_cases(subset: dict, previous: dict[str, dict], phase: str = "f04") -> list[dict]:
    cases = []
    f06 = phase == "f06"
    set_anim, set_t0 = (F6_SET_ANIM, F6_SET_T0) if f06 else (SET_ANIM, SET_T0)

    def keep(c: dict) -> dict:
        old = previous.get(c["name"])
        if old:
            for k in ("thresholdFlip", "thresholdReason", "expectedFail", "probes"):
                if k in old:
                    c[k] = old[k]
        return c

    for m in subset["models"]:
        if m["phase"] != phase or m["name"] in HAND_WRITTEN:
            continue
        own = m["reference"] == "own"
        for t in all_times(m):
            base = f"anim.{m['case']}.t{t}"
            ref = f"../ref/f06/{base}.png" if own else f"../ref/sample-viewer-anim/{m['name']}@{t}.png"
            # An own-golden model with punctual lights renders them (node visibility of a light is what it checks).
            cvars = ["r.ReferenceMode=1"] + (["r.ReferenceMode.Punctual=1"]
                                             if own and "KHR_lights_punctual" in m["extensions"] else [])
            common = {"scene": m["file"], "width": 512, "height": 512, "time": float(t), "cvars": cvars,
                      "pngChannels": 3, "ref": ref}
            for b in BACKENDS:
                cases.append(keep({"name": f"{base}.{b}", "backend": b, **common,
                                   "thresholdFlip": OWN_THRESHOLD if own else THRESHOLD,
                                   "thresholdReason": OWN_REASON if own else REASON, "set": set_anim}))
            if m["t0"]:
                cases.append(keep({"name": f"{base}.d3d11-fl10_0", "backend": "d3d11", **common,
                                   "d3d11FeatureLevel": "10_0", "thresholdFlip": T0_THRESHOLD,
                                   "thresholdReason": T0_REASON, "set": set_t0}))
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


def f06_cases_text(subset: dict) -> tuple[str, int]:
    previous = {}
    if F6_CASES.is_file():
        previous = {c["name"]: c for c in json.loads(F6_CASES.read_text(encoding="utf-8")).get("cases", [])}
    cases = anim_cases(subset, previous, "f06")
    doc = {"phase": "f06",
           "comment": "Plan F6 Task 9: the deferred F4 animated assets at their F4 timestamps (tests/golden/f04/"
                      "anim_subset.json models of phase f06), generated by scripts/gen_anim_subset.py --cases "
                      "(thresholds, reasons, expectedFail entries and probes are kept on regeneration). "
                      "CubeVisibility's cases are the hand-written plan F6 Task 3 ones in cases.json; T0 own goldens "
                      "are in cases.json.",
           "cases": cases}
    return json.dumps(doc, indent=2, ensure_ascii=False) + "\n", len(cases)


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if the committed file is stale")
    ap.add_argument("--cases", action="store_true", help="write / check the anim cases of cases.json")
    ap.add_argument("--refgen-times", action="store_true", help="print the refgen --times value")
    ap.add_argument("--refgen-models", action="store_true", help="print the refgen --models value")
    ap.add_argument("--phase", choices=["f04", "f06"], help="--refgen-*: only the models of this phase")
    args = ap.parse_args(argv)
    subset = build()
    if args.refgen_times:
        print(refgen_times(subset, args.phase))
        return 0
    if args.refgen_models:
        print(",".join(m["name"] for m in refgen_models(subset, args.phase)))
        return 0
    if args.cases:
        text, n = cases_text(subset)
        text6, n6 = f06_cases_text(subset)
        if args.check:
            stale = [rel(p) for p, t in ((CASES, text), (F6_CASES, text6))
                     if not p.is_file() or t != p.read_text(encoding="utf-8")]
            if stale:
                print(f"gen_anim_subset: {', '.join(stale)} anim cases are stale "
                      "(run python scripts/gen_anim_subset.py --cases)", file=sys.stderr)
                return 1
            print(f"gen_anim_subset: {n} + {n6} cases up to date")
            return 0
        CASES.write_text(text, encoding="utf-8", newline="\n")
        F6_CASES.write_text(text6, encoding="utf-8", newline="\n")
        print(f"gen_anim_subset: wrote {n} cases to {CASES}, {n6} to {F6_CASES}")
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
