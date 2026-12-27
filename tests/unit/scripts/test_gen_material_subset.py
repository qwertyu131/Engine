"""scripts/gen_material_subset.py (plan F6 Task 1): the F6 material subset of glTF-Sample-Assets and its per-task cases.

A fake Models tree checks the rules: the task number per model (extension map, two or more of Tasks 5-8 -> 9, variants
only -> 8), the variant cases going to task max(8, task), `reference: own` for retroreflection / node visibility /
instancing, `punctual`, `variants`, the exclusions with their reasons, other (non-F3 / F4) extensions, the size limit,
the `.gltf`-then-`.glb` variant choice, and the `--cases --task N` file shape (kept thresholds / expectedFail / probes).
The committed subset is checked against the real Sample-Assets checkout when it is present.

Run: python -m unittest tests.unit.scripts.test_gen_material_subset
"""
from __future__ import annotations

import contextlib
import importlib.util
import io
import json
import shutil
import struct
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


gen = _load("gen_material_subset", REPO / "scripts" / "gen_material_subset.py")
rg = _load("run_golden_for_material_subset", REPO / "scripts" / "run_golden.py")


def gltf(extensions: list[str], variants: list[str] | None = None) -> dict:
    doc = {"asset": {"version": "2.0"}, "extensionsUsed": list(extensions)}
    if variants is not None:
        doc["extensions"] = {"KHR_materials_variants": {"variants": [{"name": v} for v in variants]}}
    return doc


def glb(doc: dict) -> bytes:
    js = json.dumps(doc).encode()
    js += b" " * ((-len(js)) % 4)
    return struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js)) + struct.pack("<II", len(js), 0x4E4F534A) + js


class FakeTreeTest(unittest.TestCase):
    MODELS = {
        # name: (extensions, variants)
        "ClearOnly": (["KHR_materials_clearcoat", "KHR_materials_ior"], None),
        "TwoGroup": (["KHR_materials_clearcoat", "KHR_materials_transmission", "KHR_texture_transform"], None),
        "VarSheen": (["KHR_materials_sheen", "KHR_materials_variants"], ["Mango Velvet", "b"]),
        "VarOnly": (["KHR_materials_variants"], ["midnight", "beach"]),
        "VarTrans": (["KHR_materials_transmission", "KHR_materials_variants", "KHR_materials_clearcoat",
                      "KHR_materials_iridescence"], ["on"]),
        "Retro": (["KHR_materials_retroreflection"], None),
        "Vis": (["KHR_node_visibility"], None),
        "Inst": (["EXT_mesh_gpu_instancing"], None),
        "Lamp": (["KHR_materials_transmission", "KHR_lights_punctual"], None),
        "Scatter": (["KHR_materials_scatter", "KHR_materials_transmission", "KHR_xmp"], None),
        "Unlit": (["KHR_materials_unlit", "KHR_materials_emissive_strength"], None),
        "Diffuse": (["KHR_materials_diffuse_transmission", "KHR_materials_unlit"], None),
        "Deferred": (["KHR_materials_clearcoat", "KHR_animation_pointer"], None),
        "AnimF6": (["KHR_materials_transmission", "KHR_animation_pointer"], None),
        "Splat": (["KHR_materials_clearcoat", "KHR_gaussian_splatting"], None),
        "SpecGlossVsMetalRough": (["KHR_materials_pbrSpecularGlossiness"], None),
        "EnvironmentTest": ([], None),
        "Plain": (["KHR_draco_mesh_compression"], None),
        "Big": (["KHR_materials_sheen"], None),
    }

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-gms-"))
        models = self.tmp / "Models"
        for name, (ext, var) in self.MODELS.items():
            d = models / name / "glTF"
            d.mkdir(parents=True)
            (d / f"{name}.gltf").write_text(json.dumps(gltf(ext, var)), encoding="utf-8")
        # glTF-Binary only: the .glb fallback
        tt = models / "TexTransform" / "glTF-Binary"
        tt.mkdir(parents=True)
        (tt / "TexTransform.glb").write_bytes(glb(gltf(["KHR_texture_transform"])))
        # both variants: the .gltf wins
        (models / "ClearOnly" / "glTF-Binary").mkdir()
        (models / "ClearOnly" / "glTF-Binary" / "ClearOnly.glb").write_bytes(glb(gltf(["KHR_materials_clearcoat"])))
        (models / "Big" / "glTF" / "Big.bin").write_bytes(b"\0" * 5000)
        anim = self.tmp / "anim_subset.json"
        # Plan F6 Task 9: the deferred F4 animated assets are anim_subset.json models of phase "f06" (their cases are
        # tests/golden/f06/anim_cases.json); they stay out of the material subset, as an older "deferred" entry does.
        anim.write_text(json.dumps({"deferred": [{"name": "Deferred", "reason": "needs KHR_materials_clearcoat, F6"}],
                                    "models": [{"name": "AnimF6", "phase": "f06"}, {"name": "Plain", "phase": "f04"}]}),
                        encoding="utf-8")
        self.golden = self.tmp / "golden" / "f06"
        self.golden.mkdir(parents=True)
        self._orig = {k: getattr(gen, k) for k in ("MODELS", "OUT", "GOLDEN_DIR", "LOCK", "ANIM_SUBSET", "MAX_BYTES")}
        gen.MODELS, gen.OUT, gen.GOLDEN_DIR = models, self.golden / "material_subset.json", self.golden
        gen.LOCK, gen.ANIM_SUBSET, gen.MAX_BYTES = self.tmp / "no-lock.json", anim, 4096

    def tearDown(self):
        for k, v in self._orig.items():
            setattr(gen, k, v)
        shutil.rmtree(self.tmp, ignore_errors=True)

    def main(self, *argv: str) -> tuple[int, str, str]:
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = gen.main(list(argv))
        return rc, out.getvalue(), err.getvalue()

    def subset(self) -> dict:
        rc, _, err = self.main()
        self.assertEqual(rc, 0, err)
        return json.loads(gen.OUT.read_text(encoding="utf-8"))

    def test_task_numbers(self):
        m = {x["name"]: x for x in self.subset()["models"]}
        self.assertEqual({k: v["task"] for k, v in m.items()}, {
            "ClearOnly": 5,       # clearcoat 5, ior 3 -> the largest
            "TwoGroup": 9,        # clearcoat 5 + transmission 7: two groups of Tasks 5-8
            "VarSheen": 5,        # variants do not count for the default render
            "VarOnly": 8,         # variants only
            "VarTrans": 9,        # transmission 7 + clearcoat 5 + iridescence 6
            "Retro": 6, "Vis": 3, "Inst": 3, "Lamp": 7,
            "Scatter": 7,         # KHR_materials_scatter / KHR_xmp ignored (unknown to the loader)
            "Unlit": 3, "Diffuse": 8, "TexTransform": 2,
        })

    def test_reference_punctual_variants_and_file(self):
        m = {x["name"]: x for x in self.subset()["models"]}
        self.assertEqual(sorted(k for k, v in m.items() if v["reference"] == "own"), ["Inst", "Retro", "Vis"])
        self.assertTrue(all(v["reference"] == "sample-viewer" for k, v in m.items() if k not in ("Inst", "Retro", "Vis")))
        self.assertEqual([k for k, v in m.items() if v["punctual"]], ["Lamp"])
        self.assertEqual(m["VarSheen"]["variants"], ["Mango Velvet", "b"])
        self.assertEqual(m["ClearOnly"]["variants"], [])
        self.assertTrue(m["ClearOnly"]["file"].endswith("ClearOnly/glTF/ClearOnly.gltf"))
        self.assertTrue(m["TexTransform"]["file"].endswith("TexTransform/glTF-Binary/TexTransform.glb"))
        self.assertEqual(m["ClearOnly"]["case"], "ClearOnly")

    def test_exclusions_with_reasons_and_other_extensions(self):
        s = self.subset()
        ex = {x["name"]: x["reason"] for x in s["excluded"]}
        self.assertEqual(sorted(ex), ["AnimF6", "Big", "Deferred", "SpecGlossVsMetalRough"])
        self.assertIn("anim_cases.json", ex["AnimF6"])
        self.assertIn("KHR_materials_pbrSpecularGlossiness", ex["SpecGlossVsMetalRough"])
        # Plan F8 Task 9: EnvironmentTest has the light in its glTF-IBL variant only; the plain variant has no F6 extension.
        self.assertNotIn("EnvironmentTest", {x["name"] for x in s["models"] + s["otherExtensions"]})
        self.assertIn("Task 9", ex["Deferred"])
        self.assertRegex(ex["Big"], r"^plain variant is \d+ bytes \(> 4096\)$")
        other = {x["name"]: x["extensions"] for x in s["otherExtensions"]}
        self.assertEqual(other, {"Splat": ["KHR_gaussian_splatting"]})
        self.assertNotIn("Plain", {x["name"] for x in s["models"]})

    def test_cases_task_5_shape(self):
        self.subset()
        rc, _, err = self.main("--cases", "--task", "5")
        self.assertEqual(rc, 0, err)
        path = self.golden / "t5_cases.json"
        doc = json.loads(path.read_text(encoding="utf-8"))
        self.assertEqual(doc["phase"], "f06")
        names = [c["name"] for c in doc["cases"]]
        self.assertEqual(names, ["ClearOnly.vulkan", "ClearOnly.d3d11", "VarSheen.vulkan", "VarSheen.d3d11"])
        for c in doc["cases"]:
            self.assertEqual(c["set"], "f06-t5")
            self.assertEqual((c["width"], c["height"], c["pngChannels"]), (512, 512, 3))
            self.assertEqual(c["cvars"], ["r.ReferenceMode=1"])
            self.assertEqual(c["thresholdFlip"], 0.05)
            self.assertTrue(c["thresholdReason"])
            self.assertNotIn("variant", c)
            self.assertNotIn("d3d11FeatureLevel", c)  # T0 cases are added by hand
        c = doc["cases"][0]
        self.assertEqual((c["backend"], c["ref"]), ("vulkan", "../ref/sample-viewer-f06/ClearOnly.png"))
        self.assertTrue(c["scene"].endswith("ClearOnly/glTF/ClearOnly.gltf"))
        rg.load_manifest(path)  # a valid run_golden manifest

    def test_variant_cases_go_to_task_8_or_9(self):
        self.subset()
        self.assertEqual(self.main("--cases", "--task", "8")[0], 0)
        t8 = {c["name"]: c for c in json.loads((self.golden / "t8_cases.json").read_text(encoding="utf-8"))["cases"]}
        self.assertEqual(sorted(t8), sorted([
            "Diffuse.vulkan", "Diffuse.d3d11", "VarOnly.vulkan", "VarOnly.d3d11",
            "VarOnly.variant.midnight.vulkan", "VarOnly.variant.midnight.d3d11",
            "VarOnly.variant.beach.vulkan", "VarOnly.variant.beach.d3d11",
            "VarSheen.variant.Mango_Velvet.vulkan", "VarSheen.variant.Mango_Velvet.d3d11",
            "VarSheen.variant.b.vulkan", "VarSheen.variant.b.d3d11"]))
        v = t8["VarSheen.variant.Mango_Velvet.d3d11"]
        self.assertEqual(v["variant"], "Mango Velvet")
        self.assertEqual(v["ref"], "../ref/sample-viewer-f06/VarSheen@variant=Mango Velvet.png")
        self.assertEqual(self.main("--cases", "--task", "9")[0], 0)
        t9 = [c["name"] for c in json.loads((self.golden / "t9_cases.json").read_text(encoding="utf-8"))["cases"]]
        self.assertEqual(t9, ["TwoGroup.vulkan", "TwoGroup.d3d11", "VarTrans.vulkan", "VarTrans.d3d11",
                              "VarTrans.variant.on.vulkan", "VarTrans.variant.on.d3d11"])

    def test_hand_written_models_are_skipped(self):
        # Plan F6 Task 9 (plan owner answer 4 of f06.t05 / f06.t06): TrafficCone's hand-written Task 6 cases are the
        # only ones; the task 9 generator writes no second set (HAND_WRITTEN).
        self.subset()
        orig = gen.HAND_WRITTEN
        try:
            gen.HAND_WRITTEN = {"TwoGroup": "hand-written elsewhere"}
            self.assertEqual(self.main("--cases", "--task", "9")[0], 0)
        finally:
            gen.HAND_WRITTEN = orig
        t9 = [c["name"] for c in json.loads((self.golden / "t9_cases.json").read_text(encoding="utf-8"))["cases"]]
        self.assertEqual(t9, ["VarTrans.vulkan", "VarTrans.d3d11", "VarTrans.variant.on.vulkan",
                              "VarTrans.variant.on.d3d11"])
        self.assertIn("TrafficCone", gen.HAND_WRITTEN)

    def test_punctual_and_own_cases(self):
        self.subset()
        self.assertEqual(self.main("--cases", "--task", "7")[0], 0)
        t7 = {c["name"]: c for c in json.loads((self.golden / "t7_cases.json").read_text(encoding="utf-8"))["cases"]}
        p = t7["Lamp.punctual.vulkan"]
        self.assertEqual(p["cvars"], ["r.ReferenceMode=1", "r.ReferenceMode.Punctual=1"])
        self.assertEqual(p["ref"], "../ref/sample-viewer-f06-punctual/Lamp.png")
        self.assertIn("Lamp.vulkan", t7)
        self.assertEqual(self.main("--cases", "--task", "6")[0], 0)
        t6 = {c["name"]: c for c in json.loads((self.golden / "t6_cases.json").read_text(encoding="utf-8"))["cases"]}
        self.assertEqual(sorted(t6), ["Retro.d3d11", "Retro.vulkan"])
        self.assertEqual((t6["Retro.d3d11"]["ref"], t6["Retro.d3d11"]["thresholdFlip"]), ("../ref/f06/Retro.png", 0.01))
        self.assertIn("own golden", t6["Retro.d3d11"]["thresholdReason"])

    def test_regeneration_keeps_thresholds_expected_fail_and_probes(self):
        self.subset()
        self.assertEqual(self.main("--cases", "--task", "5")[0], 0)
        path = self.golden / "t5_cases.json"
        doc = json.loads(path.read_text(encoding="utf-8"))
        doc["cases"][1].update(thresholdFlip=0.08, thresholdReason="measured", expectedFail="known cause",
                               probes=[{"x": 1, "y": 2, "rgba": [1, 2, 3, 255], "tol": 2}])
        path.write_text(json.dumps(doc), encoding="utf-8")
        self.assertEqual(self.main("--cases", "--task", "5", "--check")[0], 1)  # the file is not the generated text
        self.assertEqual(self.main("--cases", "--task", "5")[0], 0)
        c = json.loads(path.read_text(encoding="utf-8"))["cases"][1]
        self.assertEqual((c["thresholdFlip"], c["thresholdReason"], c["expectedFail"]), (0.08, "measured", "known cause"))
        self.assertEqual(c["probes"][0]["rgba"], [1, 2, 3, 255])
        self.assertEqual(self.main("--cases", "--task", "5", "--check")[0], 0)

    def test_check_and_task_range(self):
        self.assertEqual(self.main("--check")[0], 1)  # no file yet
        self.subset()
        self.assertEqual(self.main("--check")[0], 0)
        for bad in ("1", "4", "10", "x"):
            self.assertEqual(self.main("--cases", "--task", bad)[0], 2, bad)
        self.assertEqual(self.main("--cases")[0], 2)  # --cases needs --task

    def test_refgen_lists(self):
        self.subset()
        rc, out, _ = self.main("--refgen-models")
        self.assertEqual(rc, 0)
        models = out.strip().split(",")
        self.assertEqual(models, sorted(x["name"] for x in json.loads(gen.OUT.read_text(encoding="utf-8"))["models"]))
        rc, out, _ = self.main("--refgen-variants")
        self.assertEqual((rc, out.strip()), (0, "VarOnly=midnight,beach;VarSheen=Mango Velvet,b;VarTrans=on"))
        rc, out, _ = self.main("--refgen-punctual-models")
        self.assertEqual((rc, out.strip()), (0, "Lamp"))


@unittest.skipUnless(gen.MODELS.is_dir(), "glTF-Sample-Assets not fetched (scripts/fetch_assets.py)")
class CommittedSubsetTest(unittest.TestCase):
    def test_committed_subset_is_what_the_script_writes(self):
        self.assertEqual(gen.main(["--check"]), 0, "run python scripts/gen_material_subset.py")

    def test_named_models(self):
        s = json.loads(gen.OUT.read_text(encoding="utf-8"))
        m = {x["name"]: x for x in s["models"]}
        ex = {x["name"] for x in s["excluded"]}
        self.assertEqual(m["ClearCoatTest"]["task"], 5)
        self.assertEqual(m["CarConcept"]["task"], 9)
        self.assertEqual(m["TextureTransformTest"]["task"], 2)
        self.assertEqual(m["MaterialsVariantsShoe"]["task"], 8)
        self.assertEqual(m["SimpleInstancing"]["reference"], "own")
        self.assertTrue({"SpecGlossVsMetalRough", "AnimationPointerUVs", "CubeVisibility"} <= ex)
        self.assertNotIn("EnvironmentTest", ex | set(m))  # its light is in the glTF-IBL variant: goldens of f08
        self.assertEqual(m["TrafficCone"]["task"], 9)
        self.assertIn("TransmissionTest", m)  # KHR_xmp does not exclude it
        self.assertIn("ScatteringSkull", m)   # KHR_materials_scatter does not exclude it

    def test_committed_t9_cases(self):
        # Plan F6 Task 9: the multi-group models (generator task 9), without TrafficCone (hand-written t6 cases in
        # tests/golden/f06/cases.json), included by f06/cases.json.
        self.assertEqual(gen.main(["--cases", "--task", "9", "--check"]), 0)
        doc = json.loads((gen.GOLDEN_DIR / "t9_cases.json").read_text(encoding="utf-8"))
        names = {c["name"] for c in doc["cases"]}
        for n in ("CarConcept.vulkan", "CarConcept.variant.Carmine_Candy.d3d11", "ToyCar.d3d11",
                  "AnisotropyBarnLamp.vulkan", "IridescenceLamp.vulkan", "IridescenceSuzanne.punctual.vulkan",
                  "StainedGlassLamp.variant.Lamp_off.vulkan", "SunglassesKhronos.d3d11"):
            self.assertIn(n, names)
        self.assertFalse(any(n.startswith("TrafficCone.") for n in names))
        self.assertIn("t9_cases.json", json.loads((gen.GOLDEN_DIR / "cases.json").read_text(encoding="utf-8"))["include"])


if __name__ == "__main__":
    unittest.main()
