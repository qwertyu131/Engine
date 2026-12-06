"""scripts/gen_anim_subset.py and the plan F4 Task 6 animated reference set (tests/golden/f04/anim_subset.json, the anim
cases of tests/golden/f04/cases.json, the timestamped Sample-Viewer references).

Run: python -m unittest tests/unit/scripts/test_gen_anim_subset.py   (needs the glTF-Sample-Assets checkout)
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


gen = _load("gen_anim_subset", REPO / "scripts" / "gen_anim_subset.py")
rg = _load("run_golden_for_anim_subset", REPO / "scripts" / "run_golden.py")

INCLUDED = ["AnimatedColorsCube", "AnimatedCube", "AnimatedMorphCube", "AnimatedTriangle", "BoxAnimated", "BrainStem",
            "CesiumMan", "CesiumMilkTruck", "Fox", "InterpolationTest", "MeshoptCubeTest", "MorphStressTest",
            "RecursiveSkeletons", "RiggedFigure", "RiggedSimple", "SimpleMorph", "SimpleSkin"]
DEFERRED = ["AnimationPointerUVs", "ChronographWatch", "CommercialRefrigerator", "CubeVisibility",
            "DiffuseTransmissionPlant", "IridescentDishWithOlives", "LightVisibility", "PotOfCoalsAnimationPointer",
            "ScatterAnemone", "ScatterPlant"]
T0_MODELS = ["AnimatedCube", "AnimatedMorphCube", "BrainStem", "CesiumMan", "Fox", "MorphStressTest",
             "RecursiveSkeletons", "RiggedFigure", "RiggedSimple", "SimpleMorph", "SimpleSkin"]


class TimesRuleTest(unittest.TestCase):
    """The timestamp rule without the asset checkout."""

    def test_times_are_0_3_and_0_7_of_the_longest_default_duration_rounded_to_3_decimals(self):
        self.assertEqual(gen.pick_times(3.708329916, []), ["1.112", "2.596"])
        self.assertEqual(gen.pick_times(2.0, []), ["0.600", "1.400"])

    def test_a_time_near_an_active_step_key_moves_by_0_013_until_it_is_not(self):
        # 0.3 x 10 = 3.000: a STEP key at 3.0 -> 3.013; with a key at 3.016 too (0.003 away) -> 3.026 (0.010 away: kept).
        self.assertEqual(gen.pick_times(10.0, [(10.0, [3.0])]), ["3.013", "7.000"])
        self.assertEqual(gen.pick_times(10.0, [(10.0, [3.0, 3.016])]), ["3.026", "7.000"])
        # Keys are compared with the time wrapped by that animation's own duration (t % d, Sample-Renderer).
        self.assertEqual(gen.pick_times(10.0, [(4.0, [3.0])]), ["3.013", "7.013"])
        # 0.005 is inclusive ("within"); 0.006 away stays.
        self.assertEqual(gen.pick_times(10.0, [(10.0, [2.995])]), ["3.013", "7.000"])
        self.assertEqual(gen.pick_times(10.0, [(10.0, [2.994])]), ["3.000", "7.000"])

    def test_off_pointer_rules_mirror_resolvePointer(self):
        # Plan F6 Task 7 (the model caught up with Tasks 2-6): base texture transforms and the rendered extensions
        # resolve; a LaterPhase extension (here a stand-in registry) is Off with its name.
        later = {"KHR_materials_sheen": "F6"}
        self.assertIsNone(gen.off_extension("/materials/0/emissiveTexture/extensions/KHR_texture_transform/offset",
                                            later))
        self.assertIsNone(gen.off_extension("/materials/0/extensions/KHR_materials_specular/specularTexture/"
                                            "extensions/KHR_texture_transform/scale", later))
        self.assertEqual(gen.off_extension("/materials/2/extensions/KHR_materials_sheen/sheenRoughnessFactor", later),
                         "KHR_materials_sheen")
        # Plan F6 Task 3: these resolve (a kind, or Unsupported without a rest value), never Off.
        self.assertIsNone(gen.off_extension("/nodes/1/extensions/KHR_node_visibility/visible"))
        self.assertIsNone(gen.off_extension("/materials/0/extensions/KHR_materials_emissive_strength/emissiveStrength"))
        self.assertIsNone(gen.off_extension("/materials/0/extensions/KHR_materials_ior/ior"))
        self.assertIsNone(gen.off_extension("/materials/0/pbrMetallicRoughness/baseColorFactor"))
        self.assertIsNone(gen.off_extension("/nodes/0/translation"))


@unittest.skipUnless(gen.MODELS.is_dir(), "glTF-Sample-Assets not fetched (scripts/fetch_assets.py)")
class AnimSubsetTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.subset = json.loads(gen.OUT.read_text(encoding="utf-8"))
        cls.cases = {c["name"]: c for c in rg.load_manifest(gen.CASES)["cases"]}

    def test_committed_subset_and_cases_are_what_the_script_writes(self):
        self.assertEqual(gen.main(["--check"]), 0, "run python scripts/gen_anim_subset.py")
        self.assertEqual(gen.main(["--cases", "--check"]), 0, "run python scripts/gen_anim_subset.py --cases")

    def test_the_set_is_the_plan_s(self):
        self.assertEqual([m["name"] for m in self.subset["models"]], INCLUDED)
        self.assertEqual([m["name"] for m in self.subset["deferred"]], DEFERRED)
        self.assertEqual([m["name"] for m in self.subset["excluded"]], ["VirtualCity"])
        self.assertIn("MorphPrimitivesTest", [m["name"] for m in self.subset["notAnimated"]])
        self.assertEqual([m["name"] for m in self.subset["models"] if m["t0"]], T0_MODELS)

    def test_deferral_reasons_name_the_f6_extensions_not_scatter(self):
        reasons = {m["name"]: m["reason"] for m in self.subset["deferred"]}
        for name in DEFERRED:
            self.assertNotIn("KHR_materials_scatter", reasons[name])
            if name in ("CubeVisibility", "LightVisibility", "CommercialRefrigerator", "IridescentDishWithOlives",
                        "PotOfCoalsAnimationPointer", "ScatterAnemone", "ScatterPlant"):
                # Plan F6 Task 3: KHR_node_visibility renders; plan F6 Task 7: transmission / volume / dispersion too.
                # They stay deferred until plan F6 Task 9.
                self.assertEqual(reasons[name], gen.TASK9_REASON)
                continue
            self.assertTrue(reasons[name].startswith("needs ") and reasons[name].endswith(", F6"), reasons[name])
        # Plan F6 Task 7: the extensions still LaterPhase (Task 8 renders them).
        self.assertEqual(reasons["AnimationPointerUVs"], "needs KHR_materials_diffuse_transmission, F6")
        self.assertEqual(reasons["ChronographWatch"], "needs KHR_materials_variants, F6")

    def test_off_extension_follows_the_rendered_extensions(self):
        # Plan F6 Task 7: the Python model of resolvePointer's Off rule (base texture transforms resolve since Task 2,
        # a rendered material extension's values and texture transforms resolve, a LaterPhase one is Off).
        later = {"KHR_materials_diffuse_transmission": "F6"}
        tt = "/extensions/KHR_texture_transform/rotation"
        self.assertIsNone(gen.off_extension("/materials/0/normalTexture" + tt, later))
        self.assertIsNone(gen.off_extension("/materials/0/pbrMetallicRoughness/baseColorTexture" + tt, later))
        self.assertIsNone(gen.off_extension("/materials/0/extensions/KHR_materials_volume/thicknessTexture" + tt, later))
        self.assertIsNone(gen.off_extension("/materials/0/extensions/KHR_materials_transmission/transmissionFactor",
                                            later))
        self.assertEqual(gen.off_extension("/materials/0/extensions/KHR_materials_diffuse_transmission/"
                                           "diffuseTransmissionTexture" + tt, later),
                         "KHR_materials_diffuse_transmission")
        self.assertEqual(gen.off_extension("/textures/0/extensions/KHR_texture_transform/offset", later),
                         "KHR_texture_transform")

    def test_every_model_has_two_times_inside_its_duration(self):
        for m in self.subset["models"]:
            self.assertEqual(len(m["times"]), 2, m["name"])
            for t in m["times"]:
                self.assertGreater(float(t), 0.0, m["name"])
                self.assertLess(float(t), m["duration"], m["name"])

    def test_cases_per_model_and_time(self):
        anim = [c for c in self.cases.values() if c.get("set") == "anim"]
        t0 = [c for c in self.cases.values() if c.get("set") == "anim-t0"]
        self.assertEqual(len(anim), 2 * sum(len(gen.all_times(m)) for m in self.subset["models"]))
        self.assertEqual(len(t0), sum(len(gen.all_times(m)) for m in self.subset["models"] if m["t0"]))
        for m in self.subset["models"]:
            for t in gen.all_times(m):
                base = f"anim.{m['case']}.t{t}"
                ref = f"../ref/sample-viewer-anim/{m['name']}@{t}.png"
                for b in ("vulkan", "d3d11"):
                    c = self.cases[f"{base}.{b}"]
                    self.assertEqual((c["backend"], c["ref"], c["time"], c["pngChannels"]), (b, ref, float(t), 3))
                    self.assertIn("r.ReferenceMode=1", c["cvars"])
                    self.assertEqual(c["scene"], m["file"])
                if m["t0"]:
                    c = self.cases[f"{base}.d3d11-fl10_0"]
                    self.assertEqual((c["d3d11FeatureLevel"], c["ref"], c["set"]), ("10_0", ref, "anim-t0"))
                    self.assertLessEqual(c["thresholdFlip"], 0.10)
                    self.assertIn("K-C T0 FALLBACK sanity vs Sample-Viewer", c["thresholdReason"])
                    cmp = self.cases[f"{base}.fl10_0_vs_fl11"]
                    self.assertEqual((cmp["test"], cmp["compareWith"]), (f"{base}.d3d11-fl10_0", f"{base}.d3d11"))
                    self.assertLessEqual(cmp["thresholdFlip"], 0.01)
                    self.assertIn("K-C T0 regression vs own T1", cmp["thresholdReason"])

    def test_cases_json_still_includes_smoke_and_deform(self):
        doc = json.loads(gen.CASES.read_text(encoding="utf-8"))
        self.assertEqual(doc["include"], ["smoke_cases.json", "deform_cases.json"])

    def test_refgen_times_line(self):
        line = gen.refgen_times(self.subset)
        entries = dict(e.split("=") for e in line.split(";"))
        self.assertEqual(sorted(entries), sorted(INCLUDED))
        for m in self.subset["models"]:
            self.assertEqual(entries[m["name"]], ",".join(gen.all_times(m)))

    def test_references_exist_with_settings(self):
        ref_dir = gen.REF_DIR
        settings = json.loads((ref_dir / "settings.json").read_text(encoding="utf-8"))
        entries = {e["name"]: e for e in settings["models"]}
        for m in self.subset["models"]:
            for t in gen.all_times(m):
                name = f"{m['name']}@{t}"
                self.assertTrue((ref_dir / f"{name}.png").is_file(), name)
                e = entries[name]
                self.assertEqual((e["status"], e["timeMechanism"], e["timeText"]), ("OK", "setFixedTime", t), name)
                self.assertEqual(e["time"], float(t), name)
                self.assertTrue(e["deterministicRerender"], name)
                self.assertEqual(e["animationIndices"], m["defaultSet"], name)

    def test_box_animated_extra_time_and_identical_reference_notes(self):
        # Task 6 review: BoxAnimated's 0.3 T / 0.7 T references equal its t = 0 reference (the animated inner box is
        # outside the rest-pose fit frame at both), so its rule cases cannot see an animation regression; one extra
        # time where the inner box is in frame is added, and the note records it. MeshoptCubeTest and
        # RecursiveSkeletons: the two rule references are identical (the animation mirrors around T / 2).
        models = {m["name"]: m for m in self.subset["models"]}
        sha = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
        ref = gen.REF_DIR
        rest = sha(REPO / "tests" / "golden" / "ref" / "sample-viewer" / "BoxAnimated.png")
        box = models["BoxAnimated"]
        self.assertEqual(box["extraTimes"], ["0.600"])
        self.assertIn("t = 0 reference", box["note"])
        for t in box["times"]:
            self.assertEqual(sha(ref / f"BoxAnimated@{t}.png"), rest, t)
        self.assertNotEqual(sha(ref / "BoxAnimated@0.600.png"), rest)
        for name in ("MeshoptCubeTest", "RecursiveSkeletons"):
            m = models[name]
            self.assertIn("identical", m["note"])
            a, b = (sha(ref / f"{name}@{t}.png") for t in m["times"])
            self.assertEqual(a, b, name)
        # RecursiveSkeletons differs from its t = 0 reference (MeshoptCubeTest has none: it is outside the F3 subset).
        self.assertNotEqual(sha(ref / f"RecursiveSkeletons@{models['RecursiveSkeletons']['times'][0]}.png"),
                            sha(REPO / "tests" / "golden" / "ref" / "sample-viewer" / "RecursiveSkeletons.png"))
        for name, m in models.items():
            if name not in ("BoxAnimated", "MeshoptCubeTest", "RecursiveSkeletons"):
                self.assertNotIn("note", m, name)
                self.assertNotIn("extraTimes", m, name)


if __name__ == "__main__":
    unittest.main()
