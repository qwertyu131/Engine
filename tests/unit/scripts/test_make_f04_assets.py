"""scripts/make_f04_assets.py (plan F4 Task 2): the committed animation fixtures under tests/assets/f04 are exactly what
the script writes (--check), bad/expected.json lists every bad/ file with a validator code, and the plan's hostile-data
kinds each have a fixture.

Run: python -m unittest tests/unit/scripts/test_make_f04_assets.py
"""
from __future__ import annotations

import importlib.util
import json
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load():
    spec = importlib.util.spec_from_file_location("make_f04_assets", REPO / "scripts" / "make_f04_assets.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["make_f04_assets"] = mod
    spec.loader.exec_module(mod)
    return mod


mk = _load()


class Fixtures(unittest.TestCase):
    def test_committed_fixtures_are_fresh(self):
        self.assertEqual(mk.main(["--check"]), 0, "run python scripts/make_f04_assets.py")

    def test_expected_json_lists_every_bad_file(self):
        bad = REPO / "tests" / "assets" / "f04" / "bad"
        fixtures = json.loads((bad / "expected.json").read_text(encoding="utf-8"))["fixtures"]
        self.assertEqual({f["file"] for f in fixtures}, {p.name for p in bad.iterdir() if p.name != "expected.json"})
        for f in fixtures:
            self.assertTrue(f["message"] and f["validator"], f["file"])

    def test_review_focus_1_kinds_present(self):
        names = set(mk.fixtures())
        for kind in ("anim_output_count", "anim_output_count_cubic", "anim_output_count_weights",
                     "anim_input_not_increasing", "anim_input_negative", "anim_input_nan", "anim_output_inf",
                     "anim_rotation_vec3", "anim_count_2e31", "skin_joints_oob"):
            self.assertIn(f"bad/{kind}.gltf", names)
        for valid in ("skin_no_ibm", "anim_keys_over_cap", "anim_no_target"):
            self.assertIn(f"{valid}.gltf", names)

    def test_task7_fixtures(self):
        # plan F4 Task 7: --check covers the layered rig and the bench scene.
        files = mk.fixtures()
        rig = json.loads(files["layered_rig.gltf"])
        self.assertEqual([a["name"] for a in rig["animations"]], ["walk", "attack"])
        self.assertEqual([n["name"] for n in rig["nodes"]],
                         ["body", "root", "hips", "leg_L", "leg_R", "spine", "arm_L", "arm_R"])
        fox = json.loads(files["fox-x10.gltf"])
        self.assertEqual(len(fox["skins"]), 10)
        self.assertEqual(len(fox["animations"]), 20)
        self.assertEqual(fox["animations"][0]["name"], "Survey_c0")
        self.assertEqual(fox["animations"][10]["name"], "Walk_c0")
        self.assertTrue(all(b["uri"].startswith("../glTF-Sample-Assets/Models/Fox/glTF/") for b in fox["buffers"]))
        self.assertIn("b_Spine01_02_c9", {n.get("name") for n in fox["nodes"]})


if __name__ == "__main__":
    unittest.main()
