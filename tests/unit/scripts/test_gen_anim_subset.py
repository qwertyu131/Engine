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

INCLUDED = ["AnimatedColorsCube", "AnimatedCube", "AnimatedMorphCube", "AnimatedTriangle", "AnimationPointerUVs",
            "BoxAnimated", "BrainStem", "CesiumMan", "CesiumMilkTruck", "ChronographWatch", "CommercialRefrigerator",
            "CubeVisibility", "DiffuseTransmissionPlant", "Fox", "InterpolationTest", "IridescentDishWithOlives",
            "LightVisibility", "MeshoptCubeTest", "MorphStressTest", "PotOfCoalsAnimationPointer", "RecursiveSkeletons",
            "RiggedFigure", "RiggedSimple", "ScatterAnemone", "ScatterPlant", "SimpleMorph", "SimpleSkin"]
# Plan F6 Task 9: the deferred F4 animated assets join the set (phase "f06": their cases are tests/golden/f06/
# anim_cases.json, f04/cases.json is unchanged) with their F4-rule timestamps.
F6_TIMES = {"AnimationPointerUVs": ["1.800", "4.200"], "ChronographWatch": ["18.000", "42.000"],
            "CommercialRefrigerator": ["1.400", "3.267"], "CubeVisibility": ["1.513", "3.513"],
            "DiffuseTransmissionPlant": ["5.000", "11.667"], "IridescentDishWithOlives": ["2.000", "4.667"],
            "LightVisibility": ["1.513", "3.513"], "PotOfCoalsAnimationPointer": ["1.200", "2.800"],
            "ScatterAnemone": ["4.000", "9.333"], "ScatterPlant": ["5.000", "11.667"]}
F6_OWN = ["CubeVisibility", "LightVisibility"]  # KHR_node_visibility: no Sample-Viewer 1.1.0 code (own goldens)
F4_INCLUDED = [n for n in INCLUDED if n not in F6_TIMES]
T0_MODELS = ["AnimatedCube", "AnimatedMorphCube", "BrainStem", "CesiumMan", "Fox", "MorphStressTest",
             "RecursiveSkeletons", "RiggedFigure", "RiggedSimple", "ScatterAnemone", "SimpleMorph", "SimpleSkin"]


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

    def test_no_off_pointer_rule_is_left(self):
        # Plan F6 Task 9: resolvePointer's Off rule is gone (every pointer resolves to a kind or is Unsupported), so the
        # Python mirror of it is gone too; no model is deferred for an Off pointer.
        self.assertFalse(hasattr(gen, "off_extension"))
        self.assertFalse(hasattr(gen, "TASK9_DEFERRED"))


@unittest.skipUnless(gen.MODELS.is_dir(), "glTF-Sample-Assets not fetched (scripts/fetch_assets.py)")
class AnimSubsetTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.subset = json.loads(gen.OUT.read_text(encoding="utf-8"))
        cls.cases = {c["name"]: c for c in rg.load_manifest(gen.CASES)["cases"]}
        cls.f06_cases = {c["name"]: c for c in rg.load_manifest(gen.F6_CASES)["cases"]}
        cls.f06_all = {c["name"]: c for c in rg.load_manifest(gen.F6_CASES.parent / "cases.json")["cases"]}

    def test_committed_subset_and_cases_are_what_the_script_writes(self):
        self.assertEqual(gen.main(["--check"]), 0, "run python scripts/gen_anim_subset.py")
        self.assertEqual(gen.main(["--cases", "--check"]), 0, "run python scripts/gen_anim_subset.py --cases")

    def test_the_set_is_the_plan_s(self):
        self.assertEqual([m["name"] for m in self.subset["models"]], INCLUDED)
        self.assertEqual(self.subset["deferred"], [])
        self.assertEqual([m["name"] for m in self.subset["excluded"]], ["VirtualCity"])
        self.assertIn("MorphPrimitivesTest", [m["name"] for m in self.subset["notAnimated"]])
        self.assertEqual([m["name"] for m in self.subset["models"] if m["t0"]], T0_MODELS)

    def test_the_f6_models_their_phase_reference_and_times(self):
        models = {m["name"]: m for m in self.subset["models"]}
        for name in INCLUDED:
            m = models[name]
            self.assertEqual(m["phase"], "f06" if name in F6_TIMES else "f04", name)
            self.assertEqual(m["reference"], "own" if name in F6_OWN else "sample-viewer", name)
        for name, times in F6_TIMES.items():
            self.assertEqual(models[name]["times"], times, name)
        # KHR_materials_scatter (not in the registry) is ignored on both sides; it is listed, never a reason.
        self.assertIn("KHR_materials_scatter", models["ScatterPlant"]["extensions"])

    def test_every_model_has_two_times_inside_its_duration(self):
        for m in self.subset["models"]:
            self.assertEqual(len(m["times"]), 2, m["name"])
            for t in m["times"]:
                self.assertGreater(float(t), 0.0, m["name"])
                self.assertLess(float(t), m["duration"], m["name"])

    def test_cases_per_model_and_time(self):
        f04 = [m for m in self.subset["models"] if m["phase"] == "f04"]
        anim = [c for c in self.cases.values() if c.get("set") == "anim"]
        t0 = [c for c in self.cases.values() if c.get("set") == "anim-t0"]
        self.assertEqual(len(anim), 2 * sum(len(gen.all_times(m)) for m in f04))
        self.assertEqual(len(t0), sum(len(gen.all_times(m)) for m in f04 if m["t0"]))
        for m in f04:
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

    def test_f06_anim_cases(self):
        # Plan F6 Task 9: the ten models' cases live in tests/golden/f06/anim_cases.json (set f06-anim / f06-anim-t0),
        # included by f06/cases.json; the Sample-Viewer models compare with sample-viewer-anim/<Model>@<t>.png at 0.05,
        # LightVisibility with its own golden ../ref/f06/anim.<case>.t<t>.png at 0.01 with visibility probes, and
        # CubeVisibility keeps its hand-written plan F6 Task 3 cases of f06/cases.json (same times), not a second set.
        doc = json.loads(gen.F6_CASES.read_text(encoding="utf-8"))
        self.assertIn(gen.F6_CASES.name, json.loads((gen.F6_CASES.parent / "cases.json").read_text(
            encoding="utf-8"))["include"])
        self.assertEqual(doc["phase"], "f06")
        f06 = [m for m in self.subset["models"] if m["phase"] == "f06"]
        self.assertEqual(sorted(m["name"] for m in f06), sorted(F6_TIMES))
        for m in f06:
            for t in gen.all_times(m):
                base = f"anim.{m['case']}.t{t}"
                if m["name"] == "CubeVisibility":
                    self.assertNotIn(f"{base}.vulkan", self.f06_cases)
                    for b in ("vulkan", "d3d11"):
                        c = self.f06_all[f"CubeVisibility.t{t}.{b}"]
                        self.assertEqual(c["time"], float(t))
                        self.assertTrue(c["probes"])
                    continue
                for b in ("vulkan", "d3d11"):
                    c = self.f06_cases[f"{base}.{b}"]
                    self.assertEqual((c["backend"], c["time"], c["scene"]), (b, float(t), m["file"]))
                    self.assertIn("r.ReferenceMode=1", c["cvars"])
                    if m["reference"] == "own":
                        self.assertEqual(c["ref"], f"../ref/f06/{base}.png")
                        self.assertLessEqual(c["thresholdFlip"], 0.01)
                        self.assertTrue(c.get("probes"), c["name"])
                    else:
                        self.assertEqual(c["ref"], f"../ref/sample-viewer-anim/{m['name']}@{t}.png")
                        self.assertLessEqual(c["thresholdFlip"], 0.05)
                    self.assertEqual(c["set"], "f06-anim")
                if m["t0"]:
                    c = self.f06_cases[f"{base}.d3d11-fl10_0"]
                    self.assertEqual((c["d3d11FeatureLevel"], c["set"]), ("10_0", "f06-anim-t0"))
                    self.assertIn(f"{base}.fl10_0_vs_fl11", self.f06_cases)
        names = set(self.cases)
        self.assertFalse(names & set(self.f06_cases), "a case in both f04 and f06")
        for m in f06:
            self.assertFalse(any(n.startswith(f"anim.{m['case']}.") for n in names), m["name"])

    def test_cases_json_still_includes_smoke_and_deform(self):
        doc = json.loads(gen.CASES.read_text(encoding="utf-8"))
        self.assertEqual(doc["include"], ["smoke_cases.json", "deform_cases.json"])

    def test_refgen_times_line(self):
        line = gen.refgen_times(self.subset)
        entries = dict(e.split("=") for e in line.split(";"))
        # Own-golden models (node visibility) have no Sample-Viewer reference.
        self.assertEqual(sorted(entries), sorted(n for n in INCLUDED if n not in F6_OWN))
        f06 = dict(e.split("=") for e in gen.refgen_times(self.subset, phase="f06").split(";"))
        self.assertEqual(sorted(f06), sorted(n for n in F6_TIMES if n not in F6_OWN))
        for m in self.subset["models"]:
            if m["reference"] == "sample-viewer":
                self.assertEqual(entries[m["name"]], ",".join(gen.all_times(m)))

    def test_references_exist_with_settings(self):
        ref_dir = gen.REF_DIR
        settings = json.loads((ref_dir / "settings.json").read_text(encoding="utf-8"))
        entries = {e["name"]: e for e in settings["models"]}
        for m in self.subset["models"]:
            if m["reference"] != "sample-viewer":
                continue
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
        # Plan F6 Task 9: PotOfCoalsAnimationPointer's two rule references are identical too (the rotations at the two
        # times are +-theta); LightVisibility's rule times are both in a hidden interval of the blinking light, so it
        # has an extra time where the light is visible (own golden with the scene lights).
        pot = models["PotOfCoalsAnimationPointer"]
        self.assertIn("identical", pot["note"])
        a, b = (sha(ref / f"PotOfCoalsAnimationPointer@{t}.png") for t in pot["times"])
        self.assertEqual(a, b)
        lv = models["LightVisibility"]
        self.assertEqual(lv["extraTimes"], ["1.013"])
        self.assertIn("visible", lv["note"])
        lv_case = json.loads(gen.F6_CASES.read_text(encoding="utf-8"))["cases"]
        lv_case = {c["name"]: c for c in lv_case}["anim.LightVisibility.t1.013.vulkan"]
        self.assertIn("r.ReferenceMode.Punctual=1", lv_case["cvars"])
        for name, m in models.items():
            if name not in ("BoxAnimated", "MeshoptCubeTest", "RecursiveSkeletons", "PotOfCoalsAnimationPointer",
                            "LightVisibility"):
                self.assertNotIn("note", m, name)
                self.assertNotIn("extraTimes", m, name)


if __name__ == "__main__":
    unittest.main()
