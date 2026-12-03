"""Tests for scripts/bench_compare.py (plan F5 Task 1, f04 carry-over: the K-E bench protocol).

Fake headless binaries (subprocess.run replaced) print injected timings: the medians and deltas, the fixed interleaved
order A, B, A, B, and a noisy pass (max / min of one (scene, binary) > 1.25) giving exit 3.

Run: python -m unittest tests.unit.scripts.test_bench_compare
"""
from __future__ import annotations

import contextlib
import importlib.util
import io
import json
import shutil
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


bc = _load("bench_compare", REPO / "scripts" / "bench_compare.py")


class FakeHeadless:
    """`timings[(exe, scene, backend)]` = list of frame_ms_avg values, consumed in call order. Records every call."""

    def __init__(self, timings: dict, fail: set = frozenset()):
        self.timings = {k: list(v) for k, v in timings.items()}
        self.fail = fail
        self.calls: list[tuple[str, str, str]] = []

    def __call__(self, cmd, **kw):
        exe = cmd[0]
        backend = cmd[cmd.index("--backend") + 1]
        scene = Path(cmd[cmd.index("--scene") + 1]).name
        key = (exe, scene, backend)
        self.calls.append(key)
        if key in self.fail:
            return types.SimpleNamespace(returncode=4, stdout="", stderr="validation")
        ms = self.timings[key].pop(0)
        return types.SimpleNamespace(returncode=0, stdout=f"bench: ...\nframe_ms_avg={ms:.6f} frame_ms_p95={ms * 1.1:.6f}\n",
                                     stderr="")


class BenchCompareTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-bc-"))
        self.scenes = self.tmp / "scenes.json"
        self.scenes.write_text(json.dumps({"scenes": [
            {"name": "s1", "scene": "builtin:one", "backends": ["vulkan"]},
            {"name": "s2", "scene": "builtin:two", "args": ["--cvar", "r.X=1"], "backends": ["vulkan", "d3d11"]},
        ]}), encoding="utf-8")
        self._orig = bc.subprocess.run

    def tearDown(self):
        bc.subprocess.run = self._orig
        shutil.rmtree(self.tmp, ignore_errors=True)

    def run_bench(self, fake: FakeHeadless, runs: int = 5) -> tuple[int, str]:
        bc.subprocess.run = fake
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            rc = bc.main(["--a", "A.exe", "--b", "B.exe", "--scenes", str(self.scenes), "--runs", str(runs),
                          "--frames", "10", "--size", "64x32", "--out", str(self.tmp / "out")])
        return rc, so.getvalue()

    def steady(self, a: float, b: float, n: int = 5) -> dict:
        t = {}
        for scene, backends in (("builtin:one", ["vulkan"]), ("builtin:two", ["vulkan", "d3d11"])):
            for be in backends:
                t[("A.exe", scene, be)] = [a + 0.01 * i for i in range(n)]
                t[("B.exe", scene, be)] = [b + 0.01 * i for i in range(n)]
        return t

    def test_medians_and_deltas(self):
        t = self.steady(1.0, 1.0)
        t[("A.exe", "builtin:two", "d3d11")] = [2.0, 2.2, 2.1, 2.05, 2.15]   # median 2.1
        t[("B.exe", "builtin:two", "d3d11")] = [2.31, 2.5, 2.4, 2.3, 2.35]   # median 2.35
        rc, log = self.run_bench(FakeHeadless(t))
        self.assertEqual(rc, 1, log)  # s2 d3d11 +11.9 % > 10 %: regression
        res = json.loads((self.tmp / "out" / "bench.json").read_text(encoding="utf-8"))
        r = res["results"]["s2.d3d11"]
        self.assertAlmostEqual(r["a_median"], 2.1)
        self.assertAlmostEqual(r["b_median"], 2.35)
        self.assertAlmostEqual(r["delta_pct"], (2.35 - 2.1) / 2.1 * 100.0)
        self.assertEqual(r["a_runs"], [2.0, 2.2, 2.1, 2.05, 2.15])
        self.assertAlmostEqual(res["results"]["s1.vulkan"]["delta_pct"], 0.0)
        md = (self.tmp / "out" / "bench.md").read_text(encoding="utf-8")
        self.assertIn("| s2 | d3d11 | 2.100 | 2.350 | +11.9 % |", md)
        self.assertIn("regression > 10 %: s2.d3d11", log)

    def test_within_ten_percent_exits_0(self):
        rc, log = self.run_bench(FakeHeadless(self.steady(1.0, 1.05)))
        self.assertEqual(rc, 0, log)

    def test_interleaved_order(self):
        fake = FakeHeadless(self.steady(1.0, 1.0, n=2))
        rc, _ = self.run_bench(fake, runs=2)
        self.assertEqual(rc, 0)
        one_run = [("A.exe", "builtin:one", "vulkan"), ("B.exe", "builtin:one", "vulkan"),
                   ("A.exe", "builtin:two", "vulkan"), ("B.exe", "builtin:two", "vulkan"),
                   ("A.exe", "builtin:two", "d3d11"), ("B.exe", "builtin:two", "d3d11")]
        self.assertEqual(fake.calls, one_run * 2)

    def test_noisy_pass_exits_3(self):
        t = self.steady(1.0, 1.0)
        t[("B.exe", "builtin:one", "vulkan")] = [1.0, 1.0, 1.26, 1.0, 1.0]  # max / min 1.26 > 1.25
        rc, log = self.run_bench(FakeHeadless(t))
        self.assertEqual(rc, 3, log)
        self.assertIn("noisy pass: rerun the whole pass on an idle machine", log)
        self.assertIn("s1.vulkan B", log)
        # still written, marked noisy
        res = json.loads((self.tmp / "out" / "bench.json").read_text(encoding="utf-8"))
        self.assertTrue(res["noisy"])

    def test_exactly_1_25_is_not_noisy(self):
        t = self.steady(1.0, 1.0)
        t[("A.exe", "builtin:one", "vulkan")] = [1.0, 1.0, 1.25, 1.0, 1.0]
        rc, log = self.run_bench(FakeHeadless(t))
        self.assertEqual(rc, 0, log)

    def test_no_subset_option(self):
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            rc = bc.main(["--a", "A", "--b", "B", "--scenes", str(self.scenes), "--only", "s1"])
        self.assertEqual(rc, 2)

    def test_headless_failure_exits_2(self):
        rc, log = self.run_bench(FakeHeadless(self.steady(1.0, 1.0), fail={("B.exe", "builtin:two", "d3d11")}))
        self.assertEqual(rc, 2, log)
        self.assertIn("exit 4", log)

    def test_command_line(self):
        cmd = bc.headless_command("A.exe", {"name": "s2", "scene": "builtin:two", "args": ["--cvar", "r.X=1"]},
                                  "vulkan", 300, (2560, 1440), Path("o.png"))
        self.assertEqual(cmd[:5], ["A.exe", "--backend", "vulkan", "--scene", "builtin:two"])
        for flag, val in (("--width", "2560"), ("--height", "1440"), ("--bench", "300"), ("--cvar", "r.X=1")):
            self.assertEqual(cmd[cmd.index(flag) + 1], val)
        self.assertEqual(Path(cmd[cmd.index("--asset-dir") + 1]), REPO / "tests" / "assets")


class BenchScenesFileTest(unittest.TestCase):
    """scripts/bench_scenes.json holds the F4 scene set (worklist f04.t08) and the F5 reference scene at High."""

    def test_f4_scene_set(self):
        scenes = bc.load_scenes(REPO / "scripts" / "bench_scenes.json")
        names = {s["name"]: s for s in scenes}
        # the F4 set plus the plan F5 Task 6 reference scene at High (sg 2 as --cvar: the F4 binary has no --sg)
        self.assertEqual(set(names), {"DamagedHelmet", "Sponza", "Sponza-noshadow", "pbr-spheres", "fox-x10",
                                      "reference-sg2"})
        ref = names["reference-sg2"]["args"]
        self.assertEqual(ref[:2], ["--gltf-camera", "0"])
        self.assertIn("sg.ShadowQuality=2", ref)
        self.assertIn("sg.LightingQuality=2", ref)
        self.assertNotIn("--sg", ref)
        for s in scenes:
            self.assertEqual(s["backends"], ["vulkan", "d3d11"], s["name"])
        self.assertIn("r.ReferenceMode=1", names["DamagedHelmet"]["args"])
        self.assertIn("r.Shadow.Enable=0", names["Sponza-noshadow"]["args"])
        self.assertNotIn("r.Shadow.Enable=0", names["Sponza"]["args"])
        lights = [a for a in names["Sponza"]["args"] if a.startswith("type=")]
        self.assertEqual(len(lights), 9)  # f03.t08: 1 sun + 8 point lights
        self.assertEqual(sum(1 for a in lights if a.startswith("type=point")), 8)
        for s in scenes:
            if not s["scene"].startswith("builtin:"):
                self.assertTrue(bc.resolve(s["scene"]).is_file() or "glTF-Sample-Assets" in s["scene"], s["scene"])


if __name__ == "__main__":
    unittest.main()
