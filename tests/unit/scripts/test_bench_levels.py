"""Tests for scripts/bench_levels.py (plan F6 Task 1, F5 carry-over: the scalability-level bench helper).

Fake headless binaries (subprocess.run replaced) print injected timings: the per-config medians, the interleaved order
(run i: every config, A then B), a noisy pass (max / min of one config's runs > 1.25) giving exit 3 with the
bench_compare message, an unknown config extra giving exit 2, and the config grammar mapped to headless options.

Run: python -m unittest tests.unit.scripts.test_bench_levels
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


bl = _load("bench_levels", REPO / "scripts" / "bench_levels.py")


def config_of(cmd: list[str]) -> str:
    """The config a fake call belongs to: scene file stem + backend + validation + sg / cvar extras."""
    scene = Path(cmd[cmd.index("--scene") + 1]).stem
    backend = cmd[cmd.index("--backend") + 1]
    val = "off" if "--no-validation" in cmd else "on"
    sg = [cmd[i + 1] for i, a in enumerate(cmd) if a == "--sg"]
    return f"{scene}.{backend}.{val}" + "".join(f".sg{s}" for s in sg)


class FakeHeadless:
    """timings[(exe, config_of(cmd))] = list of frame_ms_avg values, consumed in call order. Records every call."""

    def __init__(self, timings: dict, fail: set = frozenset()):
        self.timings = {k: list(v) for k, v in timings.items()}
        self.fail = fail
        self.calls: list[tuple[str, str]] = []
        self.cmds: list[list[str]] = []

    def __call__(self, cmd, **kw):
        key = (cmd[0], config_of(cmd))
        self.calls.append(key)
        self.cmds.append(list(cmd))
        if key in self.fail:
            return types.SimpleNamespace(returncode=4, stdout="", stderr="validation")
        ms = self.timings[key].pop(0)
        return types.SimpleNamespace(
            returncode=0, stdout=f"bench: ...\nframe_ms_avg={ms:.6f} frame_ms_p95={ms * 1.1:.6f}\n"
                                 f"frame_stats draws=10 shadow_tiles_drawn=3\n", stderr="")


class BenchLevelsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-bl-"))
        self._orig = bl.subprocess.run

    def tearDown(self):
        bl.subprocess.run = self._orig
        shutil.rmtree(self.tmp, ignore_errors=True)

    def run_levels(self, fake, configs: str, runs: int = 5, exe2: bool = False) -> tuple[int, str]:
        bl.subprocess.run = fake
        so = io.StringIO()
        argv = ["--exe", "A.exe", "--runs", str(runs), "--frames", "10", "--size", "64x32",
                "--out", str(self.tmp / "levels.json"), "--configs", configs]
        if exe2:
            argv += ["--exe2", "B.exe"]
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            rc = bl.main(argv)
        return rc, so.getvalue()

    def test_medians_per_config(self):
        fake = FakeHeadless({
            ("A.exe", "reference_scene.vulkan.off.sg3"): [18.0, 18.6, 18.3, 18.4, 18.2],  # median 18.3
            ("A.exe", "reference_scene.vulkan.off.sg4"): [15.5, 15.4, 15.6, 15.5, 15.7],  # median 15.5
        })
        rc, log = self.run_levels(fake, "ref.vulkan.off.sgall3,ref.vulkan.off.sgall4")
        self.assertEqual(rc, 0, log)
        res = json.loads((self.tmp / "levels.json").read_text(encoding="utf-8"))
        self.assertAlmostEqual(res["summary"]["ref.vulkan.off.sgall3|A"]["median_ms"], 18.3)
        self.assertAlmostEqual(res["summary"]["ref.vulkan.off.sgall4|A"]["median_ms"], 15.5)
        self.assertEqual(res["summary"]["ref.vulkan.off.sgall3|A"]["stats_of_median_run"]["shadow_tiles_drawn"], "3")
        self.assertFalse(res["noisy"])

    def test_interleaved_order_with_two_binaries(self):
        fake = FakeHeadless({(e, c): [1.0, 1.0] for e in ("A.exe", "B.exe")
                             for c in ("reference_scene.vulkan.on", "reference_scene.d3d11.on")})
        rc, log = self.run_levels(fake, "ref.vulkan.on,ref.d3d11.on", runs=2, exe2=True)
        self.assertEqual(rc, 0, log)
        one = [("A.exe", "reference_scene.vulkan.on"), ("B.exe", "reference_scene.vulkan.on"),
               ("A.exe", "reference_scene.d3d11.on"), ("B.exe", "reference_scene.d3d11.on")]
        self.assertEqual(fake.calls, one * 2)

    def test_noisy_pass_exits_3(self):
        fake = FakeHeadless({
            ("A.exe", "reference_scene.vulkan.off.sg3"): [18.0, 18.0, 22.6, 18.0, 18.0],  # 22.6 / 18 = 1.256 > 1.25
            ("A.exe", "reference_scene.vulkan.off.sg4"): [15.5] * 5,
        })
        rc, log = self.run_levels(fake, "ref.vulkan.off.sgall3,ref.vulkan.off.sgall4")
        self.assertEqual(rc, 3, log)
        self.assertIn("noisy pass: rerun the whole pass on an idle machine", log)
        self.assertIn("ref.vulkan.off.sgall3|A", log)
        res = json.loads((self.tmp / "levels.json").read_text(encoding="utf-8"))
        self.assertTrue(res["noisy"])

    def test_exactly_1_25_is_not_noisy(self):
        fake = FakeHeadless({("A.exe", "reference_scene.vulkan.on"): [1.0, 1.0, 1.25, 1.0, 1.0]})
        rc, log = self.run_levels(fake, "ref.vulkan.on")
        self.assertEqual(rc, 0, log)

    def test_unknown_extra_exits_2(self):
        rc, log = self.run_levels(FakeHeadless({}), "ref.vulkan.on.bogus")
        self.assertEqual(rc, 2, log)
        self.assertIn("unknown extra 'bogus'", log)

    def test_bad_config_grammar_exits_2(self):
        for bad in ("ref.vulkan", "moon.vulkan.on", "ref.metal.on", "ref.vulkan.maybe"):
            rc, log = self.run_levels(FakeHeadless({}), bad)
            self.assertEqual(rc, 2, f"{bad}: {log}")

    def test_no_subset_rerun_option(self):
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            rc = bl.main(["--exe", "A", "--out", str(self.tmp / "x.json"), "--configs", "ref.vulkan.on", "--only", "x"])
        self.assertEqual(rc, 2)

    def test_headless_failure_exits_2(self):
        fake = FakeHeadless({}, fail={("A.exe", "reference_scene.vulkan.on")})
        rc, log = self.run_levels(fake, "ref.vulkan.on")
        self.assertEqual(rc, 2, log)
        self.assertIn("exit 4", log)

    def test_config_extras_map_to_headless_options(self):
        cfgs = bl.parse_configs(["ref.d3d11.off.sgall2.sgS1.sgL3.cache.noshadow.mpl4.fl10", "sponza.vulkan.on"])
        name, scene, backend, noval, extra = cfgs[0]
        self.assertEqual((name, scene, backend, noval), ("ref.d3d11.off.sgall2.sgS1.sgL3.cache.noshadow.mpl4.fl10",
                                                        "ref", "d3d11", True))
        self.assertEqual(extra, ["--sg", "2", "--sg", "ShadowQuality=1", "--sg", "LightingQuality=3",
                                 "--cvar", "r.Shadow.Cache=1", "--cvar", "r.Shadow.Enable=0",
                                 "--cvar", "r.Shadow.MaxPointLights=4", "--d3d11-feature-level", "10_0"])
        self.assertEqual(cfgs[1][1:4], ("sponza", "vulkan", False))
        cmd = bl.headless_command("A.exe", "ref", "vulkan", True, [], 300, 2560, 1440, Path("o.png"))
        for flag, val in (("--width", "2560"), ("--height", "1440"), ("--bench", "300"), ("--gltf-camera", "0")):
            self.assertEqual(cmd[cmd.index(flag) + 1], val)
        self.assertIn("--no-validation", cmd)
        self.assertEqual(Path(cmd[cmd.index("--asset-dir") + 1]), REPO / "tests" / "assets")
        self.assertEqual(Path(cmd[cmd.index("--scene") + 1]), REPO / "tests" / "assets" / "f05" / "reference_scene.gltf")

    def test_f06_extras_and_the_dragon_scene(self):
        # Plan F6 Task 9: the TextureQuality / EffectsQuality cost (docs/scalability.md): sgT<N> / sgE<N> extras and
        # DragonAttenuation (the F6 transmission bench baseline) as a scene.
        cfgs = bl.parse_configs(["dragon.vulkan.off.sgT0.sgE3"])
        self.assertEqual(cfgs[0][4], ["--sg", "TextureQuality=0", "--sg", "EffectsQuality=3"])
        cmd = bl.headless_command("A.exe", "dragon", "d3d11", False, [], 300, 2560, 1440, Path("o.png"))
        self.assertTrue(cmd[cmd.index("--scene") + 1].endswith("DragonAttenuation.glb"))

    def test_reuses_the_bench_compare_noise_rule(self):
        bc = _load("bench_compare_ref", REPO / "scripts" / "bench_compare.py")
        self.assertEqual(Path(bl.timer_floor_suspects.__code__.co_filename).resolve(),
                         (REPO / "scripts" / "bench_compare.py").resolve())
        self.assertEqual(bl.NOISE_LIMIT, bc.NOISE_LIMIT)
        self.assertEqual(bl.NOISY_MESSAGE, bc.NOISY_MESSAGE)


if __name__ == "__main__":
    unittest.main()
