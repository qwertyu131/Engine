"""Golden phase f06n (scripts/gen_material_gates.py): no extension without a gate, and each gate fails when its extension
does nothing. Needs no GPU, no build and no Sample-Assets.

Run: python -m unittest tests/unit/scripts/test_gen_material_gates.py
"""
from __future__ import annotations

import contextlib
import copy
import importlib.util
import io
import re
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load(name: str):
    spec = importlib.util.spec_from_file_location(name, REPO / "scripts" / f"{name}.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


gates = _load("gen_material_gates")
rg = _load("run_golden")


class MaterialGatesTest(unittest.TestCase):
    def setUp(self):
        self.cases = rg.load_manifest(gates.OUT)["cases"]
        self.renders = [c for c in self.cases if "scene" in c]

    def test_manifest_is_fresh_and_its_references_exist(self):
        self.assertEqual(gates.main(["--check"]), 0)
        for c in self.renders:
            self.assertTrue((gates.OUT.parent / c["ref"]).is_file(), c["ref"])

    def test_every_supported_extension_has_a_gate(self):
        table = (REPO / "engine/asset/Extensions.cpp").read_text(encoding="utf-8")
        supported = set(re.findall(r'Entry\{"(KHR_materials_\w+)", \{S::Supported', table))
        self.assertGreaterEqual(len(supported), 14)
        self.assertEqual(supported, {s[0] for s in gates.SWITCHES} | {"KHR_materials_variants"})

    def test_every_material_switch_has_a_gate(self):
        settings = (REPO / "engine/renderer/RenderSettings.cpp").read_text(encoding="utf-8")
        switches = set(re.findall(r'material\(\s*"(r\.[\w.]+)"', settings))
        self.assertEqual(switches, {s[1] for s in gates.SWITCHES})

    def test_normal_cases_leave_every_cvar_at_its_default(self):
        for c in self.renders:
            self.assertFalse(any(v.startswith("r.ReferenceMode") for v in c["cvars"]), c["name"])
            if ".normal." in c["name"] or ".variant." in c["name"]:
                self.assertEqual(c["cvars"], [], c["name"])

    def failed(self, flip: float) -> set[str]:
        """The cases that FAIL when every differsFrom pair has this mean FLIP."""
        gated = [c["name"] for c in self.renders if "differsFrom" in c]
        res = {"cases": [{"name": c["name"], "status": "PASS"} for c in self.cases] +
                        [{"name": n + rg.DIFFERS_SUFFIX, "status": "PASS", "flipMean": flip} for n in gated]}
        with contextlib.redirect_stderr(io.StringIO()):
            rg.apply_relations(res, self.cases, {c["name"]: c["name"] for c in self.renders})
        return {c["name"] for c in res["cases"] if c["status"] == "FAIL"}

    def test_an_extension_that_does_nothing_fails_on_each_backend(self):
        failed = self.failed(0.0)
        for extension, _, models in gates.SWITCHES:
            for model in models:
                for b in gates.BACKENDS:
                    self.assertIn(f"{model}.normal.{b}", failed, extension)
        for v, _ in gates.VARIANTS[1]:
            for b in gates.BACKENDS:
                self.assertIn(f"{gates.VARIANTS[0]}.variant.{v}.{b}", failed)
        self.assertEqual(self.failed(1.0), set())

    def test_raised_floors_are_kept_on_regeneration(self):
        old = gates.manifest(None)
        case = next(c for c in old["cases"] if "differsFrom" in c)
        case["differsFrom"]["minMeanFlip"] = 0.0123
        self.assertEqual(gates.manifest(copy.deepcopy(old)), old)

    def test_d3d12_mirrors_every_gate(self):
        mirrored = {c["name"] for c in rg.load_mirror("d3d12", "f06n").cases if "differsFrom" in c}
        self.assertEqual(mirrored, {c["name"].replace(".vulkan", ".d3d12") for c in self.renders
                                    if "differsFrom" in c and c["backend"] == "vulkan"})


if __name__ == "__main__":
    unittest.main()
