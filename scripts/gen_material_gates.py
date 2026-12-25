"""Golden phase f06n: every material extension in normal mode, on against off (tests/golden/f06n/cases.json).

Usage:
    python scripts/gen_material_gates.py          writes the manifest
    python scripts/gen_material_gates.py --check  exit 1 when the committed manifest is not what this script writes

Phase f06 renders its material cases in reference mode (no shadows, no sheen albedo LUT) and accepts mean FLIP <= 0.05 vs
Sample-Viewer, a bound that several scenes also meet without their extension. Here, per extension and backend:
    <model>.normal.<backend>       default cvars, vs the Sample-Viewer reference (sanity bound), differsFrom ".off"
    <model>.off.<backend>          the same with the extension's cvar = 0; only the partner of differsFrom (no bound)
    <model>.normal.vulkan_vs_d3d11 the two backends against each other
An extension that is missing, ignored by one backend or switched off by default renders like ".off" and FAILs. The phase
adds the variants, the sheen albedo LUT, and the shadows of lit scenes. It needs no golden of its own; a
render_hashes.txt (run_golden.py --update-hashes on the accepted run) makes it a regression gate too.

minMeanFlip starts at MIN_FLIP, the floor phase f06 uses for retroreflection. A value raised by hand (the project's
rule: half of the measured mean FLIP), a thresholdFlip and a thresholdReason are kept on regeneration. Stdlib only.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "tests" / "golden" / "f06n" / "cases.json"
MODELS = "tests/assets/glTF-Sample-Assets/Models"
BACKENDS = ("vulkan", "d3d11")  # d3d12: run_golden.py --mirror d3d12, once f06n is in tests/golden/f07/mirror.json
MIN_FLIP = 0.0003
SANITY = 0.10
PAIR = 0.02
KEPT = ("thresholdFlip", "thresholdReason", "differsFrom")

# (extension, cvar that switches it off, models). The Compare* models show the extension next to a plain copy.
SWITCHES = (
    ("KHR_materials_anisotropy", "r.Material.Anisotropy", ("CompareAnisotropy",)),
    ("KHR_materials_clearcoat", "r.Material.Clearcoat", ("CompareClearcoat",)),
    ("KHR_materials_diffuse_transmission", "r.Material.DiffuseTransmission", ("DiffuseTransmissionTest",)),
    ("KHR_materials_dispersion", "r.Material.Dispersion", ("CompareDispersion",)),
    ("KHR_materials_emissive_strength", "r.Material.EmissiveStrength", ("CompareEmissiveStrength",)),
    ("KHR_materials_ior", "r.Material.Ior", ("CompareIor",)),
    ("KHR_materials_iridescence", "r.Material.Iridescence", ("CompareIridescence",)),
    ("KHR_materials_retroreflection", "r.Material.Retroreflection", ("TrafficCone",)),
    ("KHR_materials_sheen", "r.Material.Sheen", ("CompareSheen",)),
    ("KHR_materials_specular", "r.Material.Specular", ("CompareSpecular",)),
    # TransmissionTest passed its f06 case before transmission existed (worklist f06.t07).
    ("KHR_materials_transmission", "r.Transmission.Enable", ("CompareTransmission", "TransmissionTest")),
    ("KHR_materials_unlit", "r.Material.Unlit", ("UnlitTest",)),
    ("KHR_materials_volume", "r.Material.Volume", ("CompareVolume",)),
)
# Each variant and the case it must differ from. The default materials are the midnight ones (primitive.material and the
# midnight mapping name the same material), so midnight against ".normal" is identical by design: it is compared with beach.
VARIANTS = ("MaterialsVariantsShoe", (("midnight", "variant.beach"), ("beach", "normal"), ("street", "normal")))
SHEEN_LUT = ("CompareSheen", "r.IBL.SheenAlbedoLut")
SHADOWS = ("LightsPunctualLamp", "PlaysetLightTest")
LIT = ("DiffuseTransmissionTest", "TrafficCone") + SHADOWS  # references rendered with the scene's lights


def render(model: str, kind: str, backend: str, cvars: list[str], bound: float, reason: str, **more) -> dict:
    refs = "sample-viewer-f06-punctual" if model in LIT else "sample-viewer-f06"
    variant = f"@variant={more['variant']}" if "variant" in more else ""
    return {"name": f"{model}.{kind}.{backend}", "backend": backend,
            "scene": f"{MODELS}/{model}/glTF/{model}.gltf", "width": 512, "height": 512, "cvars": cvars,
            "pngChannels": 3, "ref": f"../ref/{refs}/{model}{variant}.png", "thresholdFlip": bound,
            "thresholdReason": reason, "set": "f06n", **more}


def sanity(what: str) -> str:
    return (f"{what} in normal mode vs Sample-Viewer 1.1.0, whose settings differ (shadows, sheen albedo LUT): sanity bound "
            f"{SANITY}; the gate is differsFrom, its floor to be raised to half the measured mean FLIP")


def partner(what: str) -> str:
    return f"{what}: only the partner of a differsFrom, so no bound against the reference (mean FLIP <= 1 always holds)"


def differs(case: str) -> dict:
    return {"case": case, "minMeanFlip": MIN_FLIP}


def make_cases() -> list[dict]:
    cases = []

    def pair(stem: str) -> None:
        cases.append({"name": f"{stem}.vulkan_vs_d3d11", "test": f"{stem}.vulkan", "compareWith": f"{stem}.d3d11",
                      "thresholdFlip": PAIR,
                      "thresholdReason": "Vulkan vs D3D11 of one normal-mode case: the accepted bound for the different "
                                         "anisotropic filtering of the two drivers (tests/golden/f07/mirror.json)"})

    for extension, cvar, models in SWITCHES:
        for model in models:
            for b in BACKENDS:
                cases.append(render(model, "normal", b, [], SANITY, sanity(extension),
                                    differsFrom=differs(f"{model}.off.{b}")))
                cases.append(render(model, "off", b, [f"{cvar}=0"], 1.0, partner(f"{extension} off ({cvar} = 0)")))
            pair(f"{model}.normal")
    model, variants = VARIANTS
    for b in BACKENDS:
        cases.append(render(model, "normal", b, [], SANITY, sanity("the default materials")))
        for v, other in variants:
            cases.append(render(model, f"variant.{v}", b, [], SANITY, sanity(f"KHR_materials_variants {v}"), variant=v,
                                differsFrom=differs(f"{model}.{other}.{b}")))
    for stem in ("normal", *(f"variant.{v}" for v, _ in variants)):
        pair(f"{model}.{stem}")
    model, cvar = SHEEN_LUT
    for b in BACKENDS:
        cases.append(render(model, "nolut", b, [f"{cvar}=0"], SANITY, sanity("sheen without its albedo LUT"),
                            differsFrom=differs(f"{model}.normal.{b}")))
    for model in SHADOWS:
        for b in BACKENDS:
            cases.append(render(model, "normal", b, [], SANITY, sanity("shadows of the scene's lights"),
                                differsFrom=differs(f"{model}.noshadow.{b}")))
            cases.append(render(model, "noshadow", b, ["r.Shadow.Enable=0"], SANITY, sanity("the lights without shadows")))
        pair(f"{model}.normal")
    return cases


def manifest(old: dict | None) -> dict:
    kept = {c["name"]: c for c in (old or {}).get("cases", [])}
    cases = make_cases()
    for c in cases:
        for key in KEPT:
            if key in c and key in kept.get(c["name"], {}):
                if key != "differsFrom" or kept[c["name"]][key]["case"] == c[key]["case"]:
                    c[key] = kept[c["name"]][key]
    return {"phase": "f06n",
            "comment": "Material extensions in normal mode, on against off. Generated by scripts/gen_material_gates.py; "
                       "thresholds, reasons and minMeanFlip are kept on regeneration.",
            "cases": cases}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args(argv)
    old = OUT.read_text(encoding="utf-8") if OUT.is_file() else None
    text = json.dumps(manifest(json.loads(old) if old else None), indent=2) + "\n"
    if args.check:
        if text != old:
            print(f"{OUT.relative_to(REPO)} is stale: run python scripts/gen_material_gates.py", file=sys.stderr)
            return 1
        return 0
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"wrote {OUT.relative_to(REPO)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
