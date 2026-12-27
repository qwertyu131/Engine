"""The probes of the ibl.asset goldens come from the model, not from a render (plan F8 Task 9)."""
from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts"))
import f08_ibl_model as model  # noqa: E402


@unittest.skipUnless(model.MODEL.is_file(), "sample assets not fetched")
class IblModelTest(unittest.TestCase):
    def test_golden_probes_are_the_models(self) -> None:
        cases = json.loads((ROOT / "tests/golden/f08/cases.json").read_text(encoding="utf-8"))["cases"]
        found = [c["probes"] for c in cases if c["name"].startswith("ibl.asset.") and "backend" in c]
        self.assertEqual(len(found), 3)
        probes = model.scene_probes()
        for of_case in found:
            self.assertEqual(of_case, probes)
        for what in ("background", "mirror sphere", "matte sphere"):
            self.assertGreaterEqual(sum(p["comment"] == what for p in probes), 2)


if __name__ == "__main__":
    unittest.main()
