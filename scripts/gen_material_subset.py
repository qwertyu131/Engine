"""F6 material subset of glTF-Sample-Assets and its per-task golden cases (plan F6 Task 1, spec §7.2, §7.3).

Usage:
    python scripts/gen_material_subset.py [--check]             writes / checks tests/golden/f06/material_subset.json
    python scripts/gen_material_subset.py --cases --task N [--check]
                                                                writes / checks tests/golden/f06/t<N>_cases.json
    python scripts/gen_material_subset.py --refgen-models       prints the refgen --models value (every subset model)
    python scripts/gen_material_subset.py --refgen-variants     prints the refgen --variants value "<Model>=<n>,<n>;..."
    python scripts/gen_material_subset.py --refgen-punctual-models
                                                                prints the refgen --models value of the punctual models

Subset: every model of tests/assets/glTF-Sample-Assets/Models (the pinned commit of tests/assets/assets.lock.json) whose
plain variant (`glTF/*.gltf`, else `glTF-Binary/*.glb`) lists an F6 extension (F6_TASK keys or KHR_materials_variants)
in extensionsUsed / extensionsRequired, whose other extensions are F3 / F4 supported (SUPPORTED) or unknown to the loader
and ignored with a warning (IGNORED: not in the registry or archived, spec §7.2), and whose plain variant directory is at
most MAX_BYTES (64 MiB, as F3). A model with any other extension is listed under "otherExtensions" with those names.
Excluded with a reason: EXCLUDED below, and the deferred F4 animated assets (tests/golden/f04/anim_subset.json models of
phase "f06", or an older "deferred" entry): plan F6 Task 9 renders them at their F4 timestamps
(tests/golden/f06/anim_cases.json, scripts/gen_anim_subset.py), not here.

Per model:
    task       F6_TASK maps each extension to the plan task that renders it. KHR_materials_variants does not count for
               the default render. Extensions in two or more of Tasks 5, 6, 7, 8 -> 9; otherwise the largest mapped
               number; a model with variants only -> 8 (the variants task).
    reference  "own" when it uses retroreflection, node visibility or instancing (no Sample-Viewer 1.1.0 code), else
               "sample-viewer".
    punctual   it uses KHR_lights_punctual.
    variants   its KHR_materials_variants names, file order.

Cases (--cases --task N, N in 2, 3, 5..9; "set": "f06-t<N>", 512 x 512, r.ReferenceMode=1, pngChannels 3) per model of task
N: <case>.{vulkan,d3d11} vs ../ref/sample-viewer-f06/<Model>.png at 0.05; a <case>.punctual.{vulkan,d3d11} pair with
r.ReferenceMode.Punctual=1 vs ../ref/sample-viewer-f06-punctual/<Model>.png when punctual. The <case>.variant.<v>.<backend>
pairs ("variant": <name>, vs ../ref/sample-viewer-f06/<Model>@variant=<name>.png) of a model go to task max(8, task).
An "own" model's cases compare with ../ref/f06/<case without backend>.png at 0.01 instead. A model in HAND_WRITTEN gets
no generated case (its cases are hand-written in tests/golden/f06/cases.json). T0 cases are never written
here (each task adds them by hand to tests/golden/f06/cases.json). thresholdFlip, thresholdReason, expectedFail and
probes of an existing case of the same name are kept.

Stdlib only. Output is UTF-8.
"""
from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
MODELS = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models"
GOLDEN_DIR = REPO / "tests" / "golden" / "f06"
OUT = GOLDEN_DIR / "material_subset.json"
LOCK = REPO / "tests" / "assets" / "assets.lock.json"
ANIM_SUBSET = REPO / "tests" / "golden" / "f04" / "anim_subset.json"

F6_TASK: dict[str, int] = {
    "KHR_texture_transform": 2,
    "KHR_materials_unlit": 3, "KHR_materials_emissive_strength": 3, "KHR_materials_ior": 3,
    "KHR_node_visibility": 3, "EXT_mesh_gpu_instancing": 3,
    "KHR_materials_clearcoat": 5, "KHR_materials_specular": 5, "KHR_materials_sheen": 5,
    "KHR_materials_iridescence": 6, "KHR_materials_anisotropy": 6, "KHR_materials_retroreflection": 6,
    "KHR_materials_transmission": 7, "KHR_materials_volume": 7, "KHR_materials_dispersion": 7,
    "KHR_materials_diffuse_transmission": 8,
}
VARIANTS = "KHR_materials_variants"
VARIANTS_TASK = 8
MULTI_GROUP_TASK = 9
GROUP_TASKS = {5, 6, 7, 8}
F6_EXTENSIONS = set(F6_TASK) | {VARIANTS}
OWN_REFERENCE = {"KHR_materials_retroreflection", "KHR_node_visibility", "EXT_mesh_gpu_instancing"}
# F3 / F4 supported (engine/asset/Extensions.cpp entries Supported in F3 / F4; hardcoded so that a later F6 flip does
# not change this file).
SUPPORTED = {"KHR_draco_mesh_compression", "EXT_meshopt_compression", "KHR_meshopt_compression", "KHR_mesh_quantization",
             "KHR_texture_basisu", "EXT_texture_webp", "KHR_lights_punctual", "KHR_xmp_json_ld", "KHR_animation_pointer"}
# Unknown to the loader (not in the Extensions.cpp table): parsed, warned about and ignored (spec §7.2,
# docs/gltf-extensions.md). They do not exclude a model; Sample-Viewer 1.1.0 ignores them too.
IGNORED = {
    "KHR_materials_scatter": "not in the registry (docs/gltf-extensions.md); ignored on both sides (plan F6 Global "
                             "Constraints)",
    "KHR_xmp": "archived metadata extension (docs/gltf-extensions.md), no render effect",
}
EXCLUDED: dict[str, str] = {
    "SpecGlossVsMetalRough": "archived KHR_materials_pbrSpecularGlossiness (not in spec §7.2; docs/gltf-extensions.md "
                             "Archived)",
    # Rendered since plan F8 Task 9, by goldens of f08. The entry stays, so that the files of the old phase stay as they are.
    "EnvironmentTest": "EXT_lights_image_based (its glTF-IBL variant; optional, spec §7.2): moved to F8 with the IBL "
                       "work (plan F6 Global Constraints)",
}
# Plan F6 Task 9 (plan owner decision answer 4 of f06.t05 / f06.t06, 2026-12-05): models whose cases are hand-written
# in tests/golden/f06/cases.json; the generator writes no second set for them.
HAND_WRITTEN: dict[str, str] = {
    "TrafficCone": "hand-written plan F6 Task 6 cases in tests/golden/f06/cases.json (own golden with the scene lights, "
                   "the r.Material.Retroreflection = 0 render vs Sample-Viewer, a differsFrom)",
}
MAX_BYTES = 64 << 20
BACKENDS = ("vulkan", "d3d11")
SIZE = 512
THRESHOLD, REASON = 0.05, "plan F6 default gate vs Sample-Viewer 1.1.0 (mean FLIP <= 0.05, K-B / K-C)"
OWN_THRESHOLD = 0.01
OWN_REASON = ("own golden (no Sample-Viewer 1.1.0 code for retroreflection / node visibility / instancing; plan F6 "
              "Global Constraints): regression gate mean FLIP <= 0.01")
KEPT_KEYS = ("thresholdFlip", "thresholdReason", "expectedFail", "probes")
CASE_CHARS = re.compile(r"[^A-Za-z0-9_.-]")
REFGEN_UNSAFE = re.compile(r'[<>:"/\\|?*,;\x00-\x1f]')


class GenError(Exception):
    pass


def gltf_json(path: Path) -> dict:
    data = path.read_bytes()
    if path.suffix.lower() == ".glb":
        (length,) = struct.unpack("<I", data[12:16])
        return json.loads(data[20:20 + length].decode("utf-8"))
    return json.loads(data.decode("utf-8-sig"))


def plain_variant(model_dir: Path) -> Path | None:
    """glTF/*.gltf, else glTF-Binary/*.glb."""
    for sub, suffix in (("glTF", ".gltf"), ("glTF-Binary", ".glb")):
        d = model_dir / sub
        if d.is_dir():
            files = sorted(p for p in d.iterdir() if p.suffix.lower() == suffix)
            if files:
                return files[0]
    return None


def extensions(doc: dict) -> list[str]:
    return sorted(set(doc.get("extensionsUsed", [])) | set(doc.get("extensionsRequired", [])))


def dir_bytes(d: Path) -> int:
    return sum(p.stat().st_size for p in d.rglob("*") if p.is_file())


def case_name(text: str) -> str:
    return CASE_CHARS.sub("_", text)


def rel(p: Path) -> str:
    try:
        return p.relative_to(REPO).as_posix()
    except ValueError:
        return p.as_posix()


def task_of(ext: list[str]) -> int:
    mapped = {F6_TASK[e] for e in ext if e in F6_TASK}
    if len(mapped & GROUP_TASKS) >= 2:
        return MULTI_GROUP_TASK
    if mapped:
        return max(mapped)
    return VARIANTS_TASK


def variant_task(task: int) -> int:
    return max(VARIANTS_TASK, task)


def deferred_models() -> dict[str, str]:
    """The deferred F4 animated assets: anim_subset.json models of phase "f06" (plan F6 Task 9) and any "deferred"
    entry."""
    if not ANIM_SUBSET.is_file():
        return {}
    data = json.loads(ANIM_SUBSET.read_text(encoding="utf-8"))
    out = {d["name"]: d.get("reason", "") for d in data.get("deferred", [])}
    out.update({m["name"]: "f06" for m in data.get("models", []) if m.get("phase") == "f06"})
    return out


def build() -> dict:
    deferred = deferred_models()
    models, excluded, other = [], [], []
    for d in sorted((p for p in MODELS.iterdir() if p.is_dir()), key=lambda p: p.name):
        name = d.name
        f = plain_variant(d)
        if name in EXCLUDED:
            excluded.append({"name": name, "reason": EXCLUDED[name]})
            continue
        if f is None:
            continue
        doc = gltf_json(f)
        ext = extensions(doc)
        f6 = [e for e in ext if e in F6_EXTENSIONS]
        if not f6:
            continue
        if name in deferred:
            # The F4 reason text lists the extensions still LaterPhase in Extensions.cpp, which shrinks as tasks flip
            # them, so it is not copied here (the file would go stale with every flip).
            if deferred[name] == "f06":
                reason = ("deferred F4 animated asset (tests/golden/f04/anim_subset.json, phase f06): plan F6 Task 9 "
                          "renders it at its F4 timestamps, tests/golden/f06/anim_cases.json")
            else:
                reason = ("deferred F4 animated asset (tests/golden/f04/anim_subset.json \"deferred\"): plan F6 Task 9 "
                          "renders it")
            excluded.append({"name": name, "reason": reason})
            continue
        outside = [e for e in ext if e not in F6_EXTENSIONS and e not in SUPPORTED and e not in IGNORED]
        if outside:
            other.append({"name": name, "extensions": outside})
            continue
        size = dir_bytes(f.parent)
        if size > MAX_BYTES:
            excluded.append({"name": name, "reason": f"plain variant is {size} bytes (> {MAX_BYTES})"})
            continue
        var = [v.get("name", "") for v in doc.get("extensions", {}).get(VARIANTS, {}).get("variants", [])]
        models.append({
            "name": name, "case": case_name(name), "file": rel(f), "extensions": ext, "f6Extensions": f6,
            "ignoredExtensions": [e for e in ext if e in IGNORED], "task": task_of(ext),
            "reference": "own" if any(e in OWN_REFERENCE for e in ext) else "sample-viewer",
            "punctual": "KHR_lights_punctual" in ext, "variants": var,
        })
    commit = None
    if LOCK.is_file():
        commit = json.loads(LOCK.read_text(encoding="utf-8"))["glTF-Sample-Assets"]["commit"]
    return {
        "generator": "scripts/gen_material_subset.py",
        "comment": "Plan F6 Task 1 material subset (spec 7.2 / 7.3). Generated: do not edit, run the script.",
        "sampleAssetsCommit": commit,
        "taskOfExtension": F6_TASK,
        "supportedExtensions": sorted(SUPPORTED),
        "ignoredExtensions": IGNORED,
        "maxBytes": MAX_BYTES,
        "models": models,
        "excluded": excluded,
        "otherExtensions": other,
    }


def dumps(doc: dict) -> str:
    return json.dumps(doc, indent=2, ensure_ascii=False) + "\n"


def _case(name: str, backend: str, scene: str, ref: str, *, own: bool, punctual: bool = False,
          variant: str | None = None, task: int) -> dict:
    cvars = ["r.ReferenceMode=1"] + (["r.ReferenceMode.Punctual=1"] if punctual else [])
    c = {"name": name, "backend": backend, "scene": scene, "width": SIZE, "height": SIZE, "cvars": cvars,
         "pngChannels": 3}
    if variant is not None:
        c["variant"] = variant
    c.update({"ref": ref, "thresholdFlip": OWN_THRESHOLD if own else THRESHOLD,
              "thresholdReason": OWN_REASON if own else REASON, "set": f"f06-t{task}"})
    return c


def task_cases(subset: dict, task: int, previous: dict[str, dict]) -> list[dict]:
    cases = []
    for m in subset["models"]:
        if m["name"] in HAND_WRITTEN:
            continue
        own = m["reference"] == "own"
        groups: list[tuple[str, str, bool, str | None]] = []  # (case stem, ref, punctual, variant)
        if m["task"] == task:
            groups.append((m["case"], f"../ref/sample-viewer-f06/{m['name']}.png", False, None))
            if m["punctual"]:
                groups.append((f"{m['case']}.punctual", f"../ref/sample-viewer-f06-punctual/{m['name']}.png", True,
                               None))
        if variant_task(m["task"]) == task:
            for v in m["variants"]:
                groups.append((f"{m['case']}.variant.{case_name(v)}", f"../ref/sample-viewer-f06/{m['name']}@variant={v}.png",
                               False, v))
        for stem, ref, punctual, variant in groups:
            if own:
                ref = f"../ref/f06/{stem}.png"
            for b in BACKENDS:
                c = _case(f"{stem}.{b}", b, m["file"], ref, own=own, punctual=punctual, variant=variant, task=task)
                old = previous.get(c["name"])
                if old:
                    for k in KEPT_KEYS:
                        if k in old:
                            c[k] = old[k]
                cases.append(c)
    return cases


def cases_doc(subset: dict, task: int, previous: dict[str, dict]) -> dict:
    return {"phase": "f06",
            "comment": f"Plan F6 Task {task} cases of the material subset (tests/golden/f06/material_subset.json). "
                       f"Generated by scripts/gen_material_subset.py --cases --task {task}; thresholds, reasons, "
                       f"expectedFail and probes are kept on regeneration. T0 cases live in cases.json.",
            "cases": task_cases(subset, task, previous)}


def refgen_variants(subset: dict) -> str:
    parts = []
    for m in subset["models"]:
        if not m["variants"] or m["reference"] == "own":
            continue
        for v in m["variants"]:
            if not v or REFGEN_UNSAFE.search(v) or v == "default":
                raise GenError(f"{m['name']}: variant name {v!r} cannot be passed to refgen --variants")
        parts.append(f"{m['name']}=" + ",".join(m["variants"]))
    return ";".join(parts)


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if the committed file is stale")
    ap.add_argument("--cases", action="store_true", help="write / check tests/golden/f06/t<N>_cases.json")
    ap.add_argument("--task", help="the plan task (2, 3, 5..9) of --cases")
    ap.add_argument("--refgen-models", action="store_true")
    ap.add_argument("--refgen-variants", action="store_true")
    ap.add_argument("--refgen-punctual-models", action="store_true")
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    try:
        subset = build()
        if args.refgen_models:
            print(",".join(m["name"] for m in subset["models"]))
            return 0
        if args.refgen_punctual_models:
            print(",".join(m["name"] for m in subset["models"] if m["punctual"]))
            return 0
        if args.refgen_variants:
            print(refgen_variants(subset))
            return 0
        if args.cases:
            if args.task is None or not re.fullmatch(r"[235-9]", args.task):
                raise GenError("--cases needs --task N with N one of 2, 3, 5, 6, 7, 8, 9 (the tasks that render "
                               "models; Task 4 changes no pixel)")
            task = int(args.task)
            path = GOLDEN_DIR / f"t{task}_cases.json"
            previous = {}
            if path.is_file():
                previous = {c["name"]: c for c in json.loads(path.read_text(encoding="utf-8")).get("cases", [])}
            text = dumps(cases_doc(subset, task, previous))
            if args.check:
                if not path.is_file() or path.read_text(encoding="utf-8") != text:
                    print(f"gen_material_subset: {rel(path)} is stale (run python scripts/gen_material_subset.py "
                          f"--cases --task {task})", file=sys.stderr)
                    return 1
                print(f"gen_material_subset: {rel(path)} up to date")
                return 0
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8", newline="\n")
            print(f"gen_material_subset: wrote {len(json.loads(text)['cases'])} cases to {rel(path)}")
            return 0
    except GenError as e:
        print(f"gen_material_subset: {e}", file=sys.stderr)
        return 2
    except (OSError, ValueError, KeyError) as e:
        print(f"gen_material_subset: {e}", file=sys.stderr)
        return 2
    text = dumps(subset)
    if args.check:
        if not OUT.is_file() or OUT.read_text(encoding="utf-8") != text:
            print("gen_material_subset: tests/golden/f06/material_subset.json is stale "
                  "(run python scripts/gen_material_subset.py)", file=sys.stderr)
            return 1
        print(f"gen_material_subset: {len(subset['models'])} models up to date")
        return 0
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(text, encoding="utf-8", newline="\n")
    per_task: dict[int, int] = {}
    for m in subset["models"]:
        per_task[m["task"]] = per_task.get(m["task"], 0) + 1
    print(f"gen_material_subset: {len(subset['models'])} models (per task "
          f"{', '.join(f'{k}: {v}' for k, v in sorted(per_task.items()))}), {len(subset['excluded'])} excluded, "
          f"{len(subset['otherExtensions'])} with other extensions -> {rel(OUT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
