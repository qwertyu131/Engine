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
    """`timings[(exe, scene, backend)]` = list of frame_ms_avg values (or (avg, p95) pairs; default p95 = avg x 1.1),
    consumed in call order. Records every call."""

    def __init__(self, timings: dict, fail: set = frozenset()):
        self.timings = {k: list(v) for k, v in timings.items()}
        self.fail = fail
        self.calls: list[tuple[str, str, str]] = []
        self.commands: list[list[str]] = []

    def __call__(self, cmd, **kw):
        exe = cmd[0]
        backend = cmd[cmd.index("--backend") + 1]
        scene = Path(cmd[cmd.index("--scene") + 1]).name
        key = (exe, scene, backend)
        self.calls.append(key)
        self.commands.append(cmd)
        if key in self.fail:
            return types.SimpleNamespace(returncode=4, stdout="", stderr="validation")
        ms = self.timings[key].pop(0)
        ms, p95 = ms if isinstance(ms, tuple) else (ms, ms * 1.1)  # a (frame_ms_avg, frame_ms_p95) pair, or avg only
        return types.SimpleNamespace(returncode=0, stdout=f"bench: ...\nframe_ms_avg={ms:.6f} frame_ms_p95={p95:.6f}\n",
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

    def run_bench(self, fake: FakeHeadless, runs: int = 5, *args: str) -> tuple[int, str]:
        bc.subprocess.run = fake
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            rc = bc.main(["--a", "A.exe", "--b", "B.exe", "--scenes", str(self.scenes), "--runs", str(runs),
                          "--frames", "10", "--size", "64x32", "--out", str(self.tmp / "out"), *args])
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

    def test_baseline_scene_is_reported_not_gated(self):
        """Plan F6 Task 7: a scene with "baseline" (a new phase's scene) keeps its delta in the reports but is no
        regression; a malformed "baseline" is a usage error."""
        self.scenes.write_text(json.dumps({"scenes": [
            {"name": "s1", "scene": "builtin:one", "backends": ["vulkan"]},
            {"name": "s2", "scene": "builtin:two", "args": ["--cvar", "r.X=1"], "backends": ["vulkan", "d3d11"],
             "baseline": "F6"},
        ]}), encoding="utf-8")
        t = self.steady(1.0, 1.0)
        t[("B.exe", "builtin:two", "d3d11")] = [2.0, 2.01, 2.02, 2.03, 2.04]  # +100 %: the new phase's work
        rc, log = self.run_bench(FakeHeadless(t))
        self.assertEqual(rc, 0, log)
        res = json.loads((self.tmp / "out" / "bench.json").read_text(encoding="utf-8"))
        self.assertEqual(res["results"]["s2.d3d11"]["baseline"], "F6")
        self.assertGreater(res["results"]["s2.d3d11"]["delta_pct"], 90.0)
        self.assertNotIn("baseline", res["results"]["s1.vulkan"])
        md = (self.tmp / "out" / "bench.md").read_text(encoding="utf-8")
        self.assertIn("(new F6 baseline, not gated)", md)
        # A gated scene still fails beside it.
        t = self.steady(1.0, 1.0)
        t[("B.exe", "builtin:one", "vulkan")] = [1.2 + 0.01 * i for i in range(5)]
        rc, log = self.run_bench(FakeHeadless(t))
        self.assertEqual(rc, 1, log)
        self.assertIn("regression > 10 %: s1.vulkan", log)
        self.scenes.write_text(json.dumps({"scenes": [
            {"name": "s1", "scene": "builtin:one", "backends": ["vulkan"], "baseline": ""}]}), encoding="utf-8")
        rc, log = self.run_bench(FakeHeadless(self.steady(1.0, 1.0)))
        self.assertEqual(rc, 2, log)
        self.assertIn("'baseline' must be a non-empty string", log)

    def test_missing_generated_scene_is_skipped_by_name(self):
        """Plan F6b Task 5: a scene with "generated" (the command that writes its file) is skipped while the file is
        missing; a missing file without the key still fails."""
        def write(s2: dict) -> None:
            self.scenes.write_text(json.dumps({"scenes": [
                {"name": "s1", "scene": "builtin:one", "backends": ["vulkan"]},
                {"name": "s2", "scene": str(self.tmp / "big.glb"), "backends": ["vulkan"], **s2}]}), encoding="utf-8")
        steady = {(exe, scene, "vulkan"): [1.0] * 5 for exe in ("A.exe", "B.exe") for scene in ("builtin:one", "big.glb")}
        write({"generated": "python make_big.py"})
        fake = FakeHeadless(steady)
        rc, log = self.run_bench(fake)
        self.assertEqual(rc, 0, log)
        self.assertEqual({c[1] for c in fake.calls}, {"builtin:one"})
        self.assertIn("s2: skipped, ", log)
        self.assertIn("python make_big.py", log)
        res = json.loads((self.tmp / "out" / "bench.json").read_text(encoding="utf-8"))
        self.assertEqual(res["skipped"], ["s2"])
        self.assertIn("**not measured**: s2", (self.tmp / "out" / "bench.md").read_text(encoding="utf-8"))
        # The file exists: measured.
        (self.tmp / "big.glb").write_bytes(b"glTF")
        fake = FakeHeadless(steady)
        rc, log = self.run_bench(fake)
        self.assertEqual(rc, 0, log)
        self.assertEqual({c[1] for c in fake.calls}, {"builtin:one", "big.glb"})
        self.assertNotIn("skipped", log)
        # Without the key the scene runs, and headless reports the missing file.
        (self.tmp / "big.glb").unlink()
        write({})
        rc, log = self.run_bench(FakeHeadless(steady, fail={("A.exe", "big.glb", "vulkan")}))
        self.assertEqual(rc, 2, log)
        write({"generated": ""})
        rc, log = self.run_bench(FakeHeadless(steady))
        self.assertEqual(rc, 2, log)
        self.assertIn("'generated' must be a non-empty string", log)
        # Nothing left to measure is no pass.
        self.scenes.write_text(json.dumps({"scenes": [
            {"name": "s2", "scene": str(self.tmp / "big.glb"), "backends": ["vulkan"], "generated": "python make_big.py"}
        ]}), encoding="utf-8")
        rc, log = self.run_bench(FakeHeadless(steady))
        self.assertEqual(rc, 2, log)
        self.assertIn("no scene to measure", log)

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

    def test_only_selects_scenes_and_an_unknown_one_is_a_usage_error(self):
        """Plan F8 Task 1: one scene per pass on the shared machine."""
        fake = FakeHeadless(self.steady(1.0, 1.0))
        rc, log = self.run_bench(fake, 5, "--only", "s2")
        self.assertEqual(rc, 0, log)
        self.assertEqual({c[1] for c in fake.calls}, {"builtin:two"})
        fake = FakeHeadless(self.steady(1.0, 1.0))
        rc, log = self.run_bench(fake, 5, "--only", "s2", "--only", "s1")
        self.assertEqual({c[1] for c in fake.calls}, {"builtin:one", "builtin:two"})
        fake = FakeHeadless({})
        rc, log = self.run_bench(fake, 5, "--only", "s1", "--only", "s3")
        self.assertEqual(rc, 2, log)
        self.assertIn("no scene 's3'", log)
        self.assertEqual(fake.calls, [])

    def test_headless_failure_exits_2(self):
        rc, log = self.run_bench(FakeHeadless(self.steady(1.0, 1.0), fail={("B.exe", "builtin:two", "d3d11")}))
        self.assertEqual(rc, 2, log)
        self.assertIn("exit 4", log)

    def test_an_upscaler_that_is_off_exits_2(self):
        """Plan F9 Task 10: the frame is then rendered without it, so its time says nothing about the upscaler."""
        fake = FakeHeadless(self.steady(1.0, 1.0))

        def off(cmd, **kw):
            r = fake(cmd, **kw)
            r.stderr = "[warn] r.Upscaler.Mode: built without the NVIDIA DLSS SDK\n"
            return r

        rc, log = self.run_bench(off)
        self.assertEqual(rc, 2, log)
        self.assertIn("r.Upscaler.Mode: built without the NVIDIA DLSS SDK", log)

    def test_command_line(self):
        cmd = bc.headless_command("A.exe", {"name": "s2", "scene": "builtin:two", "args": ["--cvar", "r.X=1"]},
                                  "vulkan", 300, (2560, 1440), Path("o.png"))
        self.assertEqual(cmd[:5], ["A.exe", "--backend", "vulkan", "--scene", "builtin:two"])
        for flag, val in (("--width", "2560"), ("--height", "1440"), ("--bench", "300"), ("--cvar", "r.X=1")):
            self.assertEqual(cmd[cmd.index(flag) + 1], val)
        self.assertEqual(Path(cmd[cmd.index("--asset-dir") + 1]), REPO / "tests" / "assets")


class CrossTest(unittest.TestCase):
    """Plan F7 Task 4: --cross interleaves the backends of one binary and reports d3d12 / reference per scene."""

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-bx-"))
        self.scenes = self.tmp / "scenes.json"
        self.write([{"name": "s1", "scene": "builtin:one", "backends": ["vulkan", "d3d11"]},
                    {"name": "s2", "scene": "builtin:two", "backends": ["vulkan", "d3d11"],
                     "crossBackends": ["d3d11", "d3d12"]}])
        self._orig = bc.subprocess.run

    def tearDown(self):
        bc.subprocess.run = self._orig
        shutil.rmtree(self.tmp, ignore_errors=True)

    def write(self, scenes: list[dict]) -> None:
        self.scenes.write_text(json.dumps({"scenes": scenes}), encoding="utf-8")

    def cross(self, fake, *args: str, runs: int = 2) -> tuple[int, str]:
        bc.subprocess.run = fake
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            rc = bc.main(["--cross", "--b", "B.exe", "--scenes", str(self.scenes), "--runs", str(runs), "--frames", "10",
                          "--size", "64x32", "--out", str(self.tmp / "out"), *args])
        return rc, so.getvalue()

    @staticmethod
    def times(**ms) -> dict:
        t = {("B.exe", "builtin:one", be): [ms.get(be, 1.0)] * 5 for be in ("vulkan", "d3d11", "d3d12")}
        t |= {("B.exe", "builtin:two", be): [2.0 * ms.get(be, 1.0)] * 5 for be in ("vulkan", "d3d11", "d3d12")}
        return t

    def test_command_lines_and_order(self):
        fake = FakeHeadless(self.times())
        rc, log = self.cross(fake)
        self.assertEqual(rc, 0, log)
        self.assertEqual(fake.calls, [("B.exe", "builtin:one", "vulkan"), ("B.exe", "builtin:one", "d3d11"),
                                      ("B.exe", "builtin:one", "d3d12"), ("B.exe", "builtin:two", "d3d11"),
                                      ("B.exe", "builtin:two", "d3d12")] * 2)
        for cmd in fake.commands:
            self.assertIn("--no-validation", cmd)
            self.assertEqual(cmd[cmd.index("--bench") + 1], "10")
            # One-time work (pipeline compilation, upload memory) stays out of the timed frames.
            self.assertIn("r.Bench.WarmupFrames=30", cmd)

    def test_ratio_table_is_never_a_regression(self):
        rc, log = self.cross(FakeHeadless(self.times(vulkan=2.0, d3d11=1.0, d3d12=3.0)), runs=5)
        self.assertEqual(rc, 0, log)
        res = json.loads((self.tmp / "out" / "bench_cross.json").read_text(encoding="utf-8"))
        self.assertEqual(res["results"]["s1"]["ratios"], {"vulkan": 1.5, "d3d11": 3.0})
        self.assertEqual(res["results"]["s2"]["ratios"], {"d3d11": 3.0})
        self.assertEqual(res["results"]["s1"]["medians"], {"vulkan": 2.0, "d3d11": 1.0, "d3d12": 3.0})
        md = (self.tmp / "out" / "bench_cross.md").read_text(encoding="utf-8")
        self.assertIn("| scene | vulkan ms | d3d11 ms | d3d12 ms | d3d12 / vulkan | d3d12 / d3d11 |", md)
        self.assertIn("| s1 | 2.000 | 1.000 | 3.000 | 1.50 | 3.00 |", md)
        self.assertIn("| s2 | - | 2.000 | 6.000 | - | 3.00 |", md)

    def test_gpu_time_is_reported_when_the_binary_prints_it(self):
        class Gpu(FakeHeadless):
            def __call__(self, cmd, **kw):
                res = super().__call__(cmd, **kw)
                res.stdout += "frame_stats draws=1 transmission_ms=0.000000 gpu_frame_ms=0.750000\n"
                return res
        rc, log = self.cross(Gpu(self.times()), runs=3)
        self.assertEqual(rc, 0, log)
        res = json.loads((self.tmp / "out" / "bench_cross.json").read_text(encoding="utf-8"))
        self.assertEqual(res["results"]["s1"]["gpu_medians"]["d3d12"], 0.75)

    def test_ref_and_backend_options(self):
        fake = FakeHeadless(self.times())
        rc, log = self.cross(fake, "--ref", "vulkan", "--backend", "d3d11", runs=1)
        self.assertEqual(rc, 0, log)
        self.assertEqual(fake.calls, [("B.exe", "builtin:one", "vulkan"), ("B.exe", "builtin:one", "d3d11")])
        self.assertIn("s2: skipped", log)  # its crossBackends has no vulkan
        for args, msg in ((["--ref", "metal"], "--ref"), (["--ref", "d3d12"], "--ref"), (["--a", "A.exe"], "--a")):
            rc, log = self.cross(FakeHeadless(self.times()), *args)
            self.assertEqual(rc, 2, log)
            self.assertIn(msg, log)

    def test_noisy_pass_exits_3_floor_4_failure_2(self):
        t = self.times()
        t[("B.exe", "builtin:one", "d3d12")] = [1.0, 1.0, 1.26, 1.0, 1.0]
        rc, log = self.cross(FakeHeadless(t), runs=5)
        self.assertEqual(rc, 3, log)
        self.assertIn("noisy pass: rerun the whole pass on an idle machine", log)
        self.assertIn("s1.d3d12", log)
        t = self.times()
        t[("B.exe", "builtin:one", "d3d11")] = [(15.7, 16.0)] * 5
        t[("B.exe", "builtin:two", "d3d11")] = [(31.4, 32.0)] * 5
        rc, log = self.cross(FakeHeadless(t), runs=5)
        self.assertEqual(rc, 4, log)
        self.assertIn("timer floor: d3d11 B", log)
        rc, log = self.cross(FakeHeadless(self.times(), fail={("B.exe", "builtin:one", "d3d12")}))
        self.assertEqual(rc, 2, log)

    def test_scene_schema_and_missing_a(self):
        for bad in ([], "d3d12", ["metal"]):
            self.write([{"name": "s", "scene": "builtin:one", "backends": ["vulkan"], "crossBackends": bad}])
            rc, log = self.cross(FakeHeadless({}))
            self.assertEqual(rc, 2, log)
            self.assertIn("'crossBackends' must be a non-empty list", log)
        self.write([{"name": "s", "scene": "builtin:one", "backends": ["metal"]}])
        rc, log = self.cross(FakeHeadless({}))
        self.assertEqual(rc, 2, log)
        so = io.StringIO()
        with contextlib.redirect_stderr(so):
            self.assertEqual(bc.main(["--b", "B.exe", "--scenes", str(self.scenes)]), 2)
        self.assertIn("--a is required", so.getvalue())


class PinsBudgetTest(unittest.TestCase):
    """Plan F8 Task 1: the pins of a comparison, cvars of one side, backend selection, the absolute budget of one binary."""

    LEGACY = ["r.TAA.Enable=0", "r.Bloom.Quality=0", "r.ScreenPercentage=100", "r.AO.Mode=Material",
              "r.IBL.DiffuseMode=IrradianceMap", "r.Lighting.Clustered=0"]

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-bp-"))
        self.scenes = self.tmp / "scenes.json"
        self._orig = (bc.subprocess.run, bc.PINS_FILE)

    def tearDown(self):
        bc.subprocess.run, bc.PINS_FILE = self._orig
        shutil.rmtree(self.tmp, ignore_errors=True)

    def main(self, fake, scenes: list[dict], *args: str) -> tuple[int, str]:
        self.scenes.write_text(json.dumps({"scenes": scenes}), encoding="utf-8")
        bc.subprocess.run = fake
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            rc = bc.main(["--b", "B.exe", "--scenes", str(self.scenes), "--runs", "3", "--frames", "10", "--size", "64x32",
                          "--out", str(self.tmp / "out"), *args])
        return rc, so.getvalue()

    @staticmethod
    def times(**ms) -> dict:
        return {(f"{exe}.exe", scene, be): [ms.get(exe, 1.0)] * 9 for exe in "AB" for scene in ("builtin:one", "builtin:two")
                for be in ("vulkan", "d3d11", "d3d12")}

    @staticmethod
    def cvars(fake: FakeHeadless, exe: str) -> list[str]:
        cmd = next(c for c in fake.commands if c[0] == exe)
        return [cmd[i + 1] for i, a in enumerate(cmd) if a == "--cvar"]

    def test_pins_and_args_b(self):
        bc.PINS_FILE = self.tmp / "pins.json"
        bc.PINS_FILE.write_text(json.dumps({"legacy": self.LEGACY, "added": ["r.New=0"]}), encoding="utf-8")
        scene = {"name": "s", "scene": "builtin:one", "backends": ["vulkan"], "args": ["--cvar", "r.X=1"], "pins": True,
                 "argsB": ["--cvar", "r.Y=2"]}
        fake = FakeHeadless(self.times())
        rc, log = self.main(fake, [scene], "--a", "A.exe")
        self.assertEqual(rc, 0, log)
        self.assertEqual(self.cvars(fake, "A.exe"), self.LEGACY + ["r.X=1"])
        self.assertEqual(self.cvars(fake, "B.exe"), self.LEGACY + ["r.New=0", "r.X=1", "r.Y=2"])
        fake = FakeHeadless(self.times())
        rc, log = self.main(fake, [{**scene, "pins": False}], "--a", "A.exe")
        self.assertEqual(self.cvars(fake, "A.exe"), ["r.X=1"])
        for key, bad, msg in (("pins", 1, "'pins' must be true or false"), ("argsB", "x", "'argsB' must be a list"),
                              ("budgetMs", 0, "'budgetMs' must be a number > 0"), ("budgetMs", True, "'budgetMs' must be")):
            rc, log = self.main(FakeHeadless({}), [{**scene, key: bad}], "--a", "A.exe")
            self.assertEqual(rc, 2, log)
            self.assertIn(msg, log)

    def test_only_backend(self):
        scenes = [{"name": "s1", "scene": "builtin:one", "backends": ["vulkan", "d3d11", "d3d12"]},
                  {"name": "s2", "scene": "builtin:two", "backends": ["vulkan"]}]
        fake = FakeHeadless(self.times())
        rc, log = self.main(fake, scenes, "--a", "A.exe", "--only-backend", "d3d12", "--only-backend", "d3d11")
        self.assertEqual(rc, 0, log)
        self.assertEqual({c[1:] for c in fake.calls}, {("builtin:one", "d3d11"), ("builtin:one", "d3d12")})
        self.assertIn("s2: skipped (backends vulkan)", log)
        rc, log = self.main(FakeHeadless({}), scenes[1:], "--a", "A.exe", "--only-backend", "d3d12")
        self.assertEqual(rc, 2, log)
        self.assertIn("no scene to measure", log)
        rc, log = self.main(FakeHeadless({}), scenes, "--cross", "--only-backend", "vulkan")
        self.assertEqual(rc, 2, log)
        self.assertIn("--only-backend", log)

    def test_a_baseline_without_the_backend_fails_the_pass(self):
        """The F6 binary has no d3d12: such a pass needs --only-backend, it never compares half of the pairs silently."""
        scene = {"name": "s1", "scene": "builtin:one", "backends": ["vulkan", "d3d12"]}
        rc, log = self.main(FakeHeadless(self.times(), fail={("A.exe", "builtin:one", "d3d12")}), [scene], "--a", "A.exe")
        self.assertEqual(rc, 2, log)

    BUDGET = {"name": "high", "scene": "builtin:one", "backends": ["vulkan", "d3d12"], "budgetMs": 8.33}

    def test_absolute_measures_b_against_the_budget(self):
        fake = FakeHeadless(self.times(B=8.0))
        rc, log = self.main(fake, [self.BUDGET], "--absolute")
        self.assertEqual(rc, 0, log)
        self.assertEqual({c[0] for c in fake.calls}, {"B.exe"})
        self.assertFalse([c for c in fake.commands if "--no-validation" in c])
        res = json.loads((self.tmp / "out" / "bench.json").read_text(encoding="utf-8"))
        self.assertEqual(res["results"]["high.vulkan"]["b_median"], 8.0)
        self.assertEqual(res["results"]["high.vulkan"]["budget_ms"], 8.33)
        self.assertIn("| high | vulkan | 8.000 | 8.33 |", (self.tmp / "out" / "bench.md").read_text(encoding="utf-8"))
        t = self.times(B=8.0)
        t["B.exe", "builtin:one", "d3d12"] = [8.34] * 9
        fake = FakeHeadless(t)
        rc, log = self.main(fake, [self.BUDGET], "--absolute", "--no-validation")
        self.assertEqual(rc, 1, log)
        self.assertIn("over the budget: high.d3d12 8.340 ms > 8.33 ms", log)
        self.assertTrue(all("--no-validation" in c for c in fake.commands))
        t["B.exe", "builtin:one", "d3d12"] = [8.0, 11.0, 8.0]
        rc, log = self.main(FakeHeadless(t), [self.BUDGET], "--absolute")
        self.assertEqual(rc, 3, log)

    def test_absolute_usage(self):
        plain = {"name": "s2", "scene": "builtin:two", "backends": ["vulkan"]}
        for scenes, args, msg in (([self.BUDGET, plain], ["--absolute"], "s2: no 'budgetMs'"),
                                  ([self.BUDGET], ["--absolute", "--a", "A.exe"], "--absolute"),
                                  ([self.BUDGET], ["--absolute", "--cross"], "--absolute"),
                                  ([plain], ["--a", "A.exe", "--no-validation"], "--no-validation needs --absolute")):
            rc, log = self.main(FakeHeadless({}), scenes, *args)
            self.assertEqual(rc, 2, log)
            self.assertIn(msg, log)
        rc, log = self.main(FakeHeadless(self.times()), [self.BUDGET, plain], "--absolute", "--only", "high")
        self.assertEqual(rc, 0, log)

    def test_a_comparison_skips_a_budget_scene_by_name(self):
        plain = {"name": "s2", "scene": "builtin:two", "backends": ["vulkan", "d3d12"]}
        for args in (["--a", "A.exe"], ["--cross"]):
            fake = FakeHeadless(self.times())
            rc, log = self.main(fake, [self.BUDGET, plain], *args)
            self.assertEqual(rc, 0, log)
            self.assertEqual({c[1] for c in fake.calls}, {"builtin:two"})
            self.assertIn("high: skipped, only for --absolute", log)

    def test_a_baseline_directory_brings_its_own_shaders(self):
        """The shader directory of a build is compiled into headless: a copied binary uses the packs next to it."""
        base = self.tmp / "f6"
        (base / "shaders").mkdir(parents=True)
        cmd = bc.headless_command(str(base / "headless.exe"), {"scene": "builtin:one", "args": []}, "vulkan", 1, (8, 8),
                                  Path("o.png"))
        self.assertNotIn("--shader-dir", cmd)
        (base / "shaders" / "spirv.shaderpack").write_bytes(b"")
        cmd = bc.headless_command(str(base / "headless.exe"), {"scene": "builtin:one", "args": []}, "vulkan", 1, (8, 8),
                                  Path("o.png"))
        self.assertEqual(cmd[cmd.index("--shader-dir") + 1], str(base / "shaders"))


class TimerFloorTest(unittest.TestCase):
    """F5 Task 6 review: a pass whose frame times sat on 15.6 ms steps (the system timer tick) at any load must fail.
    Fixtures are runs (frame_ms_avg, frame_ms_p95) recorded in build/f5_t6/bench_levels_pass1_d3d11capped.json
    (floored D3D11) and build/f5_t6/bench_levels.json (clean), reference scene, 2560x1440, 5 runs each; HELMET_SHAPE is
    synthetic around one reported value."""

    FLOORED_D3D11 = {
        "on.sg0": [(5.0, 4.76), (15.75, 16.08), (15.72, 16.07), (15.79, 16.08), (16.0, 16.09)],
        "on.sg2": [(8.83, 9.12), (15.82, 16.06), (15.72, 16.08), (15.69, 16.05), (15.73, 16.06)],
        "on.sg3": [(30.82, 31.36), (46.06, 48.03), (35.37, 47.43), (33.03, 46.5), (31.81, 32.5)],
        "off.sg3": [(19.7, 21.06), (31.51, 32.07), (31.34, 32.08), (31.54, 32.09), (19.63, 20.85)],
        "off.sg4": [(19.37, 20.05), (31.46, 32.07), (31.39, 32.04), (31.39, 32.08), (19.3, 20.07)],
    }
    # the clean pass, with its two near-collision rows (a genuine time close to one tick multiple)
    CLEAN_VULKAN = {
        "off.sg2": [(5.94, 6.28), (5.97, 6.34), (6.09, 6.53), (5.96, 6.32), (5.92, 6.38)],
        "off.sg3": [(18.61, 19.72), (18.85, 20.2), (18.87, 20.34), (18.6, 20.03), (18.54, 19.78)],
        "off.sg4": [(15.7, 16.43), (15.79, 16.44), (15.87, 16.57), (15.69, 16.37), (15.66, 16.26)],
        "on.sg4": [(32.03, 32.59), (33.53, 33.94), (33.68, 34.75), (33.12, 33.57), (32.68, 33.84)],
    }
    CLEAN_D3D11 = {
        "on.sg0": [(4.59, 4.79), (4.9, 4.87), (4.81, 4.81), (4.7, 4.74), (4.93, 12.13)],
        "on.sg2": [(8.77, 9.01), (9.25, 9.56), (9.11, 9.36), (9.24, 9.48), (8.92, 9.22)],
        "on.sg3": [(30.82, 31.38), (31.82, 32.52), (31.62, 32.76), (31.18, 31.82), (31.18, 31.82)],
        "off.sg3": [(19.77, 20.39), (19.65, 20.92), (19.92, 20.96), (19.88, 20.69), (19.99, 20.99)],
    }
    # a light scene with some frames on the tick: synthetic runs around the one value the F5 Task 6 review reported for
    # DamagedHelmet on D3D11 (avg 1.99 ms, p95 15.98 ms); the other four pairs are made up near it
    HELMET_SHAPE = [(1.99, 15.98), (2.05, 16.01), (1.97, 15.99), (2.01, 16.02), (1.98, 15.97)]

    def test_floored_pass_is_flagged(self):
        sus = bc.timer_floor_suspects({"d3d11 A": self.FLOORED_D3D11, "vulkan A": self.CLEAN_VULKAN})
        self.assertEqual(len(sus), 1, sus)
        self.assertTrue(sus[0].startswith("d3d11 A: 4 of 5 configs on 15.6 ms steps"), sus)

    def test_clean_pass_with_near_collisions_is_not_flagged(self):
        self.assertEqual(bc.timer_floor_suspects({"vulkan A": self.CLEAN_VULKAN, "d3d11 A": self.CLEAN_D3D11}), [])

    def test_one_config_on_a_step_is_not_enough(self):
        cfg = dict(self.CLEAN_D3D11, x=[(15.78, 16.06)] * 5)  # with on.sg3 at 31.2: 2 of 5, under half
        self.assertEqual(bc.timer_floor_suspects({"d3d11 B": cfg}), [])

    def test_light_scene_shape_counts(self):
        sus = bc.timer_floor_suspects({"d3d11 A": {"helmet": self.HELMET_SHAPE, "sponza": [(15.8, 16.07)] * 5}})
        self.assertEqual(len(sus), 1, sus)
        self.assertIn("helmet", sus[0])

    def test_missing_p95_uses_the_average_only(self):
        sus = bc.timer_floor_suspects({"d3d11 A": {"a": [(15.8, None)] * 3, "b": [(31.5, None)] * 3}})
        self.assertEqual(len(sus), 1, sus)

    def test_bench_compare_exits_4_on_a_floored_binary(self):
        tmp = Path(tempfile.mkdtemp(prefix="eng-bcf-"))
        try:
            scenes = tmp / "scenes.json"
            scenes.write_text(json.dumps({"scenes": [
                {"name": n, "scene": f"builtin:{n}", "backends": ["d3d11"]} for n in ("light", "mid", "heavy")]}),
                encoding="utf-8")
            t = {}
            for n, floored, clean in (("light", (1.99, 15.98), (1.2, 1.4)), ("mid", (15.78, 16.06), (5.5, 5.9)),
                                      ("heavy", (31.5, 32.07), (19.6, 20.2))):
                t[("A.exe", f"builtin:{n}", "d3d11")] = [floored] * 5
                t[("B.exe", f"builtin:{n}", "d3d11")] = [clean] * 5
            orig = bc.subprocess.run
            bc.subprocess.run = FakeHeadless(t)
            so = io.StringIO()
            try:
                with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
                    rc = bc.main(["--a", "A.exe", "--b", "B.exe", "--scenes", str(scenes), "--runs", "5",
                                  "--frames", "10", "--size", "64x32", "--out", str(tmp / "out")])
            finally:
                bc.subprocess.run = orig
            log = so.getvalue()
            self.assertEqual(rc, 4, log)
            self.assertIn("timer floor", log)
            self.assertIn("d3d11 A: 3 of 3 configs on 15.6 ms steps", log)
            self.assertNotIn("timer floor: d3d11 B", log)
            res = json.loads((tmp / "out" / "bench.json").read_text(encoding="utf-8"))
            self.assertEqual(len(res["timerFloor"]), 1)
            self.assertEqual(res["results"]["mid.d3d11"]["a_p95"], [16.06] * 5)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


class BenchScenesFileTest(unittest.TestCase):
    """scripts/bench_scenes.json holds the F4 scene set (worklist f04.t08), the F5 reference scene at High and the F6
    DragonAttenuation scene (plan F6 Task 7; gated from F7 on)."""

    def test_f4_scene_set(self):
        scenes = bc.load_scenes(REPO / "scripts" / "bench_scenes.json")
        names = {s["name"]: s for s in scenes}
        # the F4 set plus the plan F5 Task 6 reference scene at High (sg 2 as --cvar: the F4 binary has no --sg)
        self.assertEqual(set(names), {"DamagedHelmet", "Sponza", "Sponza-noshadow", "pbr-spheres", "fox-x10",
                                      "reference-sg2", "DragonAttenuation", "splats-1m-sg2", "reference-high",
                                      "reference-high-87", "sponza-nocache", "lights-512", "reference-high-67",
                                      "reference-high-fsr1", "reference-high-fsr", "reference-high-dlss",
                                      "reference-high-xess"})
        # Plan F8 Task 8: the same frame with and without merged casters / clusters; only binary B gets the feature.
        self.assertEqual(names["sponza-nocache"]["args"], names["Sponza"]["args"] + ["--cvar", "r.Shadow.Cache=0"])
        self.assertEqual(names["sponza-nocache"]["argsB"], ["--cvar", "r.Shadow.MergeCasters=1"])
        self.assertEqual(names["lights-512"]["argsB"], ["--cvar", "r.Lighting.Clustered=1"])
        self.assertIn("r.ReferenceMode=1", names["DragonAttenuation"]["args"])
        # Every scene has a baseline binary now: DragonAttenuation from F7 on, the splats (F6b binary) from F8 on.
        self.assertEqual([n for n, s in names.items() if "baseline" in s], [])
        # Plan F6b Task 5: the 1 M splat scene at High, seen by its own camera; the file is generated, never committed.
        # The F6 binary runs the same arguments, so they name no r.Splat.* cvar.
        splats = names["splats-1m-sg2"]
        self.assertEqual(splats["scene"], "build/f06b_bench/bench_1m.glb")
        self.assertEqual(splats["generated"], "python scripts/make_f06b_assets.py --bench build/f06b_bench")
        self.assertEqual([n for n, s in names.items() if "generated" in s], ["splats-1m-sg2"])
        self.assertEqual(splats["args"][:2], ["--gltf-camera", "0"])
        self.assertIn("sg.EffectsQuality=2", splats["args"])
        self.assertFalse([a for a in splats["args"] if a.startswith("r.Splat.")])
        ref = names["reference-sg2"]["args"]
        self.assertEqual(ref[:2], ["--gltf-camera", "0"])
        self.assertIn("sg.ShadowQuality=2", ref)
        self.assertIn("sg.LightingQuality=2", ref)
        self.assertNotIn("--sg", ref)
        # Plan F8 Task 1: the comparison scenes are pinned; the budget scenes run every F8 effect of level 2.
        budget = {n for n, s in names.items() if "budgetMs" in s}
        upscaled = {"reference-high-fsr1": "FSR1", "reference-high-fsr": "FSR", "reference-high-dlss": "DLSS",
                    "reference-high-xess": "XeSS"}
        self.assertEqual(budget, {"reference-high", "reference-high-87", "reference-high-67", *upscaled})
        for s in scenes:
            # Plan F9: the FSR SDK has no D3D11 backend, XeSS on D3D11 needs an Intel Arc GPU.
            no_d3d11 = s["name"] in ("reference-high-fsr", "reference-high-xess")
            self.assertEqual(s["backends"], ["vulkan", "d3d12"] if no_d3d11 else ["vulkan", "d3d11", "d3d12"], s["name"])
            self.assertEqual(s.get("pins", False), s["name"] not in budget, s["name"])
        # Plan F9 Task 10: 67 % has the pixels of the quality Quality (1.5 per axis), without an upscaler.
        for name, mode in upscaled.items():
            self.assertEqual(names[name]["budgetMs"], 8.33)
            self.assertEqual(names[name]["scene"], names["reference-high"]["scene"])
            self.assertEqual(names[name]["args"], ["--gltf-camera", "0", "--sg", "2", "--cvar", f"r.Upscaler.Mode={mode}",
                                                   "--cvar", "r.Upscaler.Quality=Quality", "--cvar", "r.Bench.WarmupFrames=30"])
        for name, percentage in (("reference-high", 100), ("reference-high-87", 87), ("reference-high-67", 67)):
            high = names[name]
            self.assertEqual(high["budgetMs"], 8.33)
            self.assertEqual(high["scene"], names["reference-sg2"]["scene"])
            self.assertEqual(high["args"], ["--gltf-camera", "0", "--sg", "2", "--cvar", f"r.ScreenPercentage={percentage}",
                                            "--cvar", "r.Bench.WarmupFrames=30"])
        self.assertIn("r.ReferenceMode=1", names["DamagedHelmet"]["args"])
        self.assertIn("r.Shadow.Enable=0", names["Sponza-noshadow"]["args"])
        self.assertNotIn("r.Shadow.Enable=0", names["Sponza"]["args"])
        lights = [a for a in names["Sponza"]["args"] if a.startswith("type=")]
        self.assertEqual(len(lights), 9)  # f03.t08: 1 sun + 8 point lights
        self.assertEqual(sum(1 for a in lights if a.startswith("type=point")), 8)
        for s in scenes:
            if not s["scene"].startswith("builtin:") and "generated" not in s:
                self.assertTrue(bc.resolve(s["scene"]).is_file() or "glTF-Sample-Assets" in s["scene"], s["scene"])


if __name__ == "__main__":
    unittest.main()
