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

    def test_spin_scene_reuses_the_bench_file(self):
        """bench_1m_spin.gltf (plan F6b Task 5): the same splats with a turning node, so every frame sorts again."""
        with tempfile.TemporaryDirectory() as tmp:
            glb = Path(tmp) / "small.glb"
            mk.bench(glb, count=2000)
            spin = mk.bench_spin(glb)
            self.assertEqual(spin.name, "small_spin.gltf")
            self.assertLess(spin.stat().st_size, 16384)
            doc = json.loads(spin.read_text(encoding="utf-8"))
            data = glb.read_bytes()
            length = int.from_bytes(data[12:16], "little")
            still = json.loads(data[20:20 + length])
            self.assertEqual(doc["buffers"][0], {"uri": "small.glb", "byteLength": len(data)})
            for a, b in zip(still["bufferViews"], doc["bufferViews"]):
                self.assertEqual(b["byteOffset"], a["byteOffset"] + 28 + length)
                self.assertEqual(b["byteOffset"] % 4, 0)
            self.assertEqual(doc["meshes"], still["meshes"])
            self.assertEqual(doc["nodes"], still["nodes"])
            self.assertEqual([c["target"] for c in doc["animations"][0]["channels"]], [{"node": 0, "path": "rotation"}])


if __name__ == "__main__":
    unittest.main()
