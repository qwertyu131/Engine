"""scripts/make_f09_assets.py (plan F9 Task 9): the committed fixture is what the script writes, and its camera moves while
scripts/upscaler_check.py renders.

Run: python -m unittest tests.unit.scripts.test_make_f09_assets
"""
from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "scripts"))
import make_f09_assets as mk  # noqa: E402


class MakeF09Assets(unittest.TestCase):
    def test_committed_fixtures_are_current(self) -> None:
        self.assertEqual(mk.main(["--check"]), 0, "run python scripts/make_f09_assets.py")

    def test_the_camera_still_moves_in_the_compared_frame(self) -> None:
        cases = json.loads((REPO / "scripts" / "upscaler_cases.json").read_text(encoding="utf-8"))
        scene = cases["scenes"]["camera-path"]
        self.assertEqual((scene["scene"], scene["gltfCamera"]), ("tests/assets/f09/camera_path.gltf", 0))
        self.assertLess(cases["frames"] * cases["timeStep"], mk.SECONDS)
        doc = json.loads((REPO / scene["scene"]).read_text(encoding="utf-8"))
        node = next(i for i, n in enumerate(doc["nodes"]) if n.get("camera") == 0)
        self.assertEqual({c["target"]["path"] for c in doc["animations"][0]["channels"] if c["target"]["node"] == node},
                         {"translation", "rotation"})


if __name__ == "__main__":
    unittest.main()
