"""scripts/make_f06_assets.py (plan F6 Task 2): the committed fixtures are what the script writes, every bad/ fixture is
in expected.json with one outcome (exit 2 + message, or a warning) and the validator's verdict, and the Review Focus 1
list has a fixture each. The loader side is tests/unit/asset/test_bad_files.cpp.

Run: python -m unittest tests.unit.scripts.test_make_f06_assets
"""
from __future__ import annotations

import base64
import importlib.util
import json
import struct
import sys
import unittest
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load():
    spec = importlib.util.spec_from_file_location("make_f06_assets", REPO / "scripts" / "make_f06_assets.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["make_f06_assets"] = mod
    spec.loader.exec_module(mod)
    return mod


mk = _load()


class MakeF06Assets(unittest.TestCase):
    def test_committed_fixtures_are_current(self):
        self.assertEqual(mk.main(["--check"]), 0, "run python scripts/make_f06_assets.py")

    def test_expected_json_lists_every_bad_fixture_with_one_outcome(self):
        files = mk.fixtures()
        expected = json.loads(files["bad/expected.json"])["fixtures"]
        bad = sorted(k[4:] for k in files if k.startswith("bad/") and k.endswith(".gltf"))
        self.assertEqual(sorted(e["file"] for e in expected), bad)
        for e in expected:
            self.assertTrue(e["validator"], e["file"])
            self.assertNotEqual("exit" in e, "warning" in e, e["file"])
            if "exit" in e:
                self.assertEqual(e["exit"], 2)
                self.assertTrue(e["message"])
        for name in ("clearcoat_factor_negative.gltf", "ior_between_0_and_1.gltf", "iridescence_thickness_min_gt_max.gltf",
                     "attenuation_distance_zero.gltf", "texture_index_out_of_range.gltf", "texcoord_7.gltf",
                     "transform_scale_zero.gltf", "transform_rotation_huge.gltf", "variants_missing_material.gltf",
                     "variants_index_out_of_range.gltf", "variants_twice.gltf", "visible_not_bool.gltf",
                     "instancing_count_mismatch.gltf"):
            self.assertIn(name, bad)

    def test_overflow_numbers_are_raw_in_the_json_text(self):
        text = mk.fixtures()["bad/clearcoat_factor_overflow.gltf"].decode("utf-8")
        self.assertIn('"clearcoatFactor": 1e999', text)

    def test_stored_png_decodes(self):
        png = mk.png_stored(2, 1, bytes([255, 0, 0, 255, 0, 255, 0, 255]))
        self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
        w, h = struct.unpack(">II", png[16:24])
        self.assertEqual((w, h), (2, 1))
        idat = png[png.index(b"IDAT") + 4:png.index(b"IEND") - 8]
        self.assertEqual(zlib.decompress(idat), b"\x00" + bytes([255, 0, 0, 255, 0, 255, 0, 255]))
        doc = json.loads(mk.fixtures()["pointer_uv_offset.gltf"])
        uri = doc["images"][0]["uri"]
        self.assertEqual(base64.b64decode(uri.split(",", 1)[1]), png)


if __name__ == "__main__":
    unittest.main()
