"""scripts/f06b_sample_viewer_proof.py (plan F6b Task 6 Step 5): the comparison of the model's Sample-Viewer mode with
Sample-Viewer 1.2.0 renders, checked on small synthetic images (no browser, no golden.exe).

Run: python -m unittest tests.unit.scripts.test_f06b_sample_viewer_proof
"""
from __future__ import annotations

import importlib.util
import json
import re
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("f06b_sample_viewer_proof", REPO / "scripts" / "f06b_sample_viewer_proof.py")
proof = importlib.util.module_from_spec(spec)
sys.modules["f06b_sample_viewer_proof"] = proof
spec.loader.exec_module(proof)


def image(w, h, changed=()):
    px = bytearray(bytes((10, 20, 30, 255)) * (w * h))
    for x, y, d in changed:
        px[(y * w + x) * 4 + 1] += d
    return bytes(px)


class SampleViewerProof(unittest.TestCase):
    def test_box_rectangle_is_the_projection_of_the_corners(self):
        # Camera at z = 4, 90 degrees: the near face z = 1 of a unit box is 3 away, so x = 1 lands on 50 + 50 / 3.
        camera = proof.model.Camera((0.0, 0.0, 4.0), (0.0, 0.0, 0.0), yfov=proof.math.pi / 2)
        x0, y0, x1, y1 = proof.box_rectangle(camera, 100, (-1.0,) * 3, (1.0,) * 3)
        self.assertEqual((x0, y0, x1, y1), (32, 32, 67, 67))  # 33.33 and 66.67, one pixel of margin for the MSAA edge

    def test_max_difference_ignores_the_rectangle_only(self):
        a = image(8, 8)
        b = image(8, 8, [(3, 3, 90), (7, 0, 4)])
        self.assertEqual(proof.max_difference(a, b, 8), 90)
        self.assertEqual(proof.max_difference(a, b, 8, (2, 2, 4, 4)), 4)
        self.assertEqual(proof.max_difference(a, b, 8, (0, 0, 2, 2)), 90)

    def test_verdict_applies_the_limits(self):
        flips = {n: 0.001 for n in proof.SPLAT_ONLY}
        self.assertEqual(proof.verdict(flips, 5), [])
        self.assertEqual(len(proof.verdict(flips | {"Depths": 0.021}, 5)), 1)
        self.assertEqual(len(proof.verdict(flips, 6)), 1)
        flips.pop("Scales")
        self.assertIn("Scales", proof.verdict(flips, 5)[0])

    def test_references_must_be_1_2_0_with_the_colour_background(self):
        good = {"renderer": {"version": "1.2.0"}, "settings": {"clearColor": [0.25, 0.5, 0.75, 1], "renderEnvironmentMap": False}}
        with tempfile.TemporaryDirectory() as tmp:
            for change, ok in ((good, True), (good | {"renderer": {"version": "1.1.0"}}, False),
                               (good | {"settings": {"clearColor": [0, 0, 0, 1], "renderEnvironmentMap": True}}, False)):
                (Path(tmp) / "settings.json").write_text(json.dumps(change), encoding="utf-8")
                self.assertEqual(proof.references_problem(Path(tmp)) is None, ok)
            (Path(tmp) / "settings.json").unlink()
            self.assertIsNotNone(proof.references_problem(Path(tmp)))

    def test_committed_log_covers_every_file_and_passes(self):
        log = (REPO / "tests" / "golden" / "f06b" / "sample_viewer_proof.txt").read_text(encoding="utf-8")
        for name in (*proof.SPLAT_ONLY, "MeshInSplats"):
            self.assertRegex(log, rf"(?m)^{name}\s+FLIP 0\.\d+")
        self.assertTrue(re.search(r"(?m)^PASS$", log))


if __name__ == "__main__":
    unittest.main()
