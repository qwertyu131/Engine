"""scripts/make_f06b_assets.py (plan F6b Task 1): the committed fixtures are what the script writes, each inside its size
limit and with its own camera node, bad/expected.json lists every hostile file with one outcome, and the bench scene has
the fixed overdraw. The loader side is tests/unit/asset/test_splats.cpp.

Run: python -m unittest tests.unit.scripts.test_make_f06b_assets
"""
from __future__ import annotations

import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load():
    spec = importlib.util.spec_from_file_location("make_f06b_assets", REPO / "scripts" / "make_f06b_assets.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["make_f06b_assets"] = mod
    spec.loader.exec_module(mod)
    return mod


mk = _load()


class MakeF06bAssets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.files = mk.fixtures()

    def test_committed_fixtures_are_current(self):
        self.assertEqual(mk.main(["--check"]), 0, "run python scripts/make_f06b_assets.py")

    def test_sizes(self):
        for rel, data in self.files.items():
            limit = mk.MAX_BYTES_MANY if rel == "many_10k.glb" else mk.MAX_BYTES
            self.assertLessEqual(len(data), limit, rel)

    def test_every_listed_fixture_exists_with_its_own_camera(self):
        names = ["one_splat", "sh1", "sh2", "sh3", "quantized", "lin_colorspace", "srgb_and_lin", "two_clouds_interleaved",
                 "cloud_glass_cloud", "opaque_overlap", "node_anim", "instanced", "required", "close_splat"]
        for name in names:
            doc = json.loads(self.files[f"{name}.gltf"])
            self.assertIn("camera", doc["nodes"][-1], name)
            self.assertIn("KHR_gaussian_splatting", doc["extensionsUsed"], name)
        self.assertEqual(json.loads(self.files["required.gltf"])["extensionsRequired"], ["KHR_gaussian_splatting"])
        self.assertIn("many_10k.glb", self.files)

    def test_expected_json_lists_every_bad_fixture_with_one_outcome(self):
        expected = json.loads(self.files["bad/expected.json"])["fixtures"]
        bad = sorted(k[4:] for k in self.files if k.startswith("bad/") and k.endswith(".gltf"))
        self.assertEqual(sorted(e["file"] for e in expected), bad)
        for e in expected:
            self.assertTrue(e["validator"], e["file"])
            self.assertNotEqual("exit" in e, "warning" in e, e["file"])
            if "exit" in e:
                self.assertEqual(e["exit"], 2)
                self.assertTrue(e["message"])
        self.assertIn("count_4e9_no_data.gltf", bad)
        self.assertIn("unknown_compression.gltf", bad)

    def test_bench_scene_has_the_fixed_overdraw(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "bench" / "small.glb"
            value = mk.bench(path, count=2000)
            self.assertGreaterEqual(value, 20.0)
            self.assertLessEqual(value, 30.0)
            size = 2000 * 59 * 4  # position 3, rotation 4, scale 3, opacity 1, SH 48 floats
            self.assertGreater(path.stat().st_size, size)
            self.assertLess(path.stat().st_size, size + 16384)


if __name__ == "__main__":
    unittest.main()
