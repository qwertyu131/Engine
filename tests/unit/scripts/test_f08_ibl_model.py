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

    def test_highlight_is_on_the_side_of_the_samples_screenshot(self) -> None:
        """Handedness of the cube, from a source outside this repository: the picture that Khronos ships with the sample,
        https://github.com/KhronosGroup/glTF-Sample-Assets/blob/e124e8d8d7330a5372bc2b4d00d39a4a9d7997ea/Models/EnvironmentTest/screenshot/screenshot_large.png
        (seen from +z as here; not in the repository because of its licence). There the highlight of the metal spheres 4 and
        5 (roughness 0.4, 0.5) is right of their centres, by 0.08 and 0.16 radii. Mirrored, it is left of them."""
        for name in ("ibl.asset.EnvironmentTest.png", "ibl.asset.EnvironmentTest.d3d11_fl10_0.png"):
            width, height, pixels = model.decode_png((ROOT / "tests/golden/ref/f08" / name).read_bytes())
            channels = len(pixels) // (width * height)
            for sphere in (4, 5):
                cx, cy = model.scene_pixel(-10 + 2 * sphere, 1, width, height)
                total = moment = 0.0
                for y in range(-26, 27):
                    for x in range(-26, 27):
                        if x * x + y * y <= 26 * 26:
                            o = ((cy + y) * width + cx + x) * channels
                            light = sum(f * (v / 255) ** 2.2 for f, v in zip((0.2126, 0.7152, 0.0722), pixels[o:o + 3])) ** 4
                            total, moment = total + light, moment + light * x / 33
                with self.subTest(image=name, sphere=sphere):
                    self.assertGreater(moment / total, 0.03)


if __name__ == "__main__":
    unittest.main()
