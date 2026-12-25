"""scripts/make_f16_assets.py (plan F16 Task 6): the committed fixtures are what the script writes, and the golden cases use
them in pairs. The engine side: tests/unit/renderer/test_interactivity_facade.cpp and `run_golden.py --phase f16`.

Run: python -m unittest tests.unit.scripts.test_make_f16_assets
"""
from __future__ import annotations

import importlib.util
import json
import struct
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load():
    spec = importlib.util.spec_from_file_location("make_f16_assets", REPO / "scripts" / "make_f16_assets.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["make_f16_assets"] = mod
    spec.loader.exec_module(mod)
    return mod


mk = _load()


def numbers(value):
    if isinstance(value, dict):
        value = list(value.values())
    if isinstance(value, list):
        for v in value:
            yield from numbers(v)
    elif isinstance(value, float):
        yield value


class MakeF16Assets(unittest.TestCase):
    def test_committed_fixtures_are_current(self):
        self.assertEqual(mk.main(["--check"]), 0, "run python scripts/make_f16_assets.py")

    def test_end_states_have_no_graph_and_only_single_precision_values(self):
        files = mk.fixtures()
        ends = [n for n in files if n.endswith(".end.gltf")]
        self.assertEqual(len(ends), 8)
        for name in ends:
            doc = json.loads(files[name])
            self.assertNotIn("KHR_interactivity", json.dumps(doc), name)
            self.assertNotIn("animations", doc, name)
            for v in numbers([doc["nodes"], doc["materials"], doc.get("extensions", {})]):
                self.assertEqual(struct.unpack("<f", struct.pack("<f", v))[0], v, name)

    def test_expected_json_lists_every_bad_fixture(self):
        files = mk.fixtures()
        expected = json.loads(files["bad/expected.json"])["fixtures"]
        self.assertEqual(sorted(e["file"] for e in expected),
                         sorted(n[4:] for n in files if n.startswith("bad/") and n.endswith(".gltf")))
        for e in expected:
            self.assertTrue(e["warning"].startswith("KHR_interactivity"), e)

    def test_golden_cases_compare_each_script_with_its_end_state(self):
        cases = {c["name"]: c for c in
                 json.loads((REPO / "tests/golden/f16/cases.json").read_text(encoding="utf-8"))["cases"]}
        for script in mk.SCRIPTS:
            for backend in ("vulkan", "d3d11"):
                case = cases[f"{script}.{backend}"]
                end = cases[case["sameAs"]]
                self.assertEqual(case["interact"], f"tests/assets/f16/{script}.json")
                self.assertNotIn("interact", end)
                self.assertTrue(end["scene"].endswith(".end.gltf"), end)
                self.assertEqual((end["backend"], end["cvars"]), (backend, case["cvars"]))


if __name__ == "__main__":
    unittest.main()
