"""Tests for scripts/bench_instantiate.py (plan F8 Task 12): fake headless binaries print injected stage times.

Run: python -m unittest tests.unit.scripts.test_bench_instantiate
"""
from __future__ import annotations

import contextlib
import importlib.util
import io
import json
import sys
import tempfile
import types
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


bi = _load("bench_instantiate", REPO / "scripts" / "bench_instantiate.py")


class FakeHeadless:
    """times[exe] = instantiate_ms per call; image[exe] = the bytes of its PNG."""

    def __init__(self, times: dict, image: dict | None = None, line: bool = True, code: int = 0):
        self.times = {k: list(v) for k, v in times.items()}
        self.image = image or {}
        self.line, self.code = line, code
        self.cmds: list[list[str]] = []

    def __call__(self, cmd, **kw):
        self.cmds.append(list(cmd))
        Path(cmd[cmd.index("--out") + 1]).write_bytes(self.image.get(cmd[0], b"png"))
        t = self.times[cmd[0]].pop(0)
        out = f"instantiate_ms={t:.3f} ibl={t / 10:.3f} textures={t / 2:.3f} geometry=2.000 pipelines=1.000\n"
        return types.SimpleNamespace(returncode=self.code, stdout=out if self.line else "", stderr="oops")


class BenchInstantiateTest(unittest.TestCase):
    def run_main(self, fake, *args: str) -> tuple[int, str, dict | None]:
        with tempfile.TemporaryDirectory(prefix="eng-bi-") as tmp:
            scene = Path(tmp) / "a.gltf"
            scene.write_text("{}")
            out = Path(tmp) / "r.json"
            orig, bi.subprocess.run = bi.subprocess.run, fake
            so = io.StringIO()
            try:
                with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
                    code = bi.main(["--scene", f"a={scene}", "--backend", "vulkan", "--out", str(out), *args])
            finally:
                bi.subprocess.run = orig
            return code, so.getvalue(), json.loads(out.read_text()) if out.is_file() else None

    def test_interleaved_medians_and_ratio(self):
        fake = FakeHeadless({"A.exe": [100, 104, 102], "B.exe": [40, 41, 42]})
        code, text, res = self.run_main(fake, "--a", "A.exe", "--b", "B.exe", "--max-ratio", "0.5")
        self.assertEqual(code, 0, text)
        self.assertEqual([c[0] for c in fake.cmds], ["A.exe", "B.exe"] * 3)
        row = res["rows"][0]
        self.assertEqual((row["scene"], row["backend"]), ("a", "vulkan"))
        self.assertEqual(row["a"]["runs"], [100, 104, 102])
        self.assertEqual(row["a"]["median"]["instantiate"], 102)
        self.assertEqual(row["b"]["median"]["textures"], 20.5)
        self.assertAlmostEqual(row["ratio"], 41 / 102)
        self.assertTrue(row["sameImage"])
        for part in ("ibl", "textures", "geometry", "pipelines"):
            self.assertIn(part, text)

    def test_command(self):
        fake = FakeHeadless({"B.exe": [5]})
        self.assertEqual(self.run_main(fake, "--b", "B.exe", "--runs", "1")[0], 0)
        cmd = fake.cmds[0]
        self.assertIn("--no-validation", cmd)
        self.assertEqual(cmd[cmd.index("--bench") + 1], "1")
        self.assertIn("r.Bench.WarmupFrames=0", cmd)
        fake = FakeHeadless({"B.exe": [5]})
        self.assertEqual(self.run_main(fake, "--b", "B.exe", "--runs", "1", "--validation")[0], 0)
        self.assertNotIn("--no-validation", fake.cmds[0])

    def test_limit_and_image(self):
        code, text, _ = self.run_main(FakeHeadless({"A.exe": [100], "B.exe": [60]}), "--a", "A.exe", "--b", "B.exe",
                                      "--runs", "1", "--max-ratio", "0.5")
        self.assertEqual(code, 1)
        self.assertIn("0.600", text)
        code, text, _ = self.run_main(FakeHeadless({"A.exe": [100], "B.exe": [40]}, {"A.exe": b"x", "B.exe": b"y"}),
                                      "--a", "A.exe", "--b", "B.exe", "--runs", "1")
        self.assertEqual(code, 1)
        self.assertIn("image", text)

    def test_noisy_pass(self):
        code, text, res = self.run_main(FakeHeadless({"B.exe": [100, 130, 100]}), "--b", "B.exe")
        self.assertEqual(code, 3)
        self.assertIn("noisy pass", text)
        self.assertIsNotNone(res)  # the numbers are kept, for the log of attempts

    def test_errors(self):
        self.assertEqual(self.run_main(FakeHeadless({"B.exe": [5]}, line=False), "--b", "B.exe", "--runs", "1")[0], 2)
        self.assertEqual(self.run_main(FakeHeadless({"B.exe": [5]}, code=4), "--b", "B.exe", "--runs", "1")[0], 2)
        for bad in (["--scene", "nofile=C:/none.gltf"], ["--backend", "metal"], ["--runs", "0"], ["--max-ratio", "0.5"]):
            self.assertEqual(self.run_main(FakeHeadless({"B.exe": [5]}), "--b", "B.exe", *bad)[0], 2, bad)


if __name__ == "__main__":
    unittest.main()
