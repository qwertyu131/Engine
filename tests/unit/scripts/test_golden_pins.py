"""Tests for the F8 pins (plan F8 Task 1): tests/golden/f08/pins.json and its readers. The renders of the phases before f08
are made with the F8 effects switched off, whatever the cvar defaults are.

Run: python -m unittest tests.unit.scripts.test_golden_pins
"""
from __future__ import annotations

import argparse
import contextlib
import importlib.util
import io
import json
import re
import shutil
import sys
import tempfile
import types
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
PINS = REPO / "tests" / "golden" / "f08" / "pins.json"
LEGACY = ["r.TAA.Enable=0", "r.Bloom.Quality=0", "r.ScreenPercentage=100", "r.AO.Mode=Material",
          "r.IBL.DiffuseMode=IrradianceMap", "r.Lighting.Clustered=0"]


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


rg = _load("run_golden", REPO / "scripts" / "run_golden.py")


def cvars_of(cmd: list[str]) -> list[str]:
    return [cmd[i + 1] for i, a in enumerate(cmd) if a == "--cvar"]


class Fake:
    """subprocess.run of run_golden.run: headless writes a fixed file, golden passes every case."""

    def __init__(self):
        self.headless: list[list[str]] = []

    def __call__(self, cmd, **kw):
        if cmd[0] == "headless" and "--dump-caps" in cmd:
            Path(cmd[cmd.index("--dump-caps") + 1]).write_text('{"adapterName": "X", "apiVersion": "1"}', encoding="utf-8")
        elif cmd[0] == "headless":
            self.headless.append(cmd)
            Path(cmd[cmd.index("--out") + 1]).write_bytes(b"png")
        elif cmd[0] == "golden":
            man = json.loads(Path(cmd[cmd.index("--manifest") + 1]).read_text(encoding="utf-8"))
            Path(cmd[cmd.index("--out") + 1], "results.json").write_text(json.dumps(
                {"phase": man["phase"], "cases": [{"name": c["name"], "status": "PASS"} for c in man["cases"]]}),
                encoding="utf-8")
        else:
            Path(cmd[cmd.index("--out") + 1]).write_text("<html></html>", encoding="utf-8")
        return types.SimpleNamespace(returncode=0, stdout="", stderr="")


class PinsFileTest(unittest.TestCase):
    def test_the_committed_lists(self):
        self.assertEqual(rg.load_pins(PINS, added=False), LEGACY)
        self.assertEqual(json.loads(PINS.read_text(encoding="utf-8"))["added"], [])
        self.assertEqual(rg.load_pins(PINS, added=True), LEGACY)

    def test_added_pins_follow_the_legacy_ones_and_unknown_shapes_are_errors(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "pins.json"
            p.write_text(json.dumps({"legacy": ["r.A=1"], "added": ["r.B=x=y"]}), encoding="utf-8")
            self.assertEqual(rg.load_pins(p, added=False), ["r.A=1"])
            self.assertEqual(rg.load_pins(p, added=True), ["r.A=1", "r.B=x=y"])
            for bad in ("[]", "{", '{"legacy": []}', '{"legacy": "r.A=1", "added": []}', '{"legacy": ["r.A"], "added": []}',
                        '{"legacy": ["=1"], "added": []}', '{"legacy": [{"r.A": 1}], "added": []}',
                        '{"legacy": ["r.A=1"], "added": ["r.A=2"]}', '{"legacy": ["r.A=1"], "added": [], "extra": []}'):
                p.write_text(bad, encoding="utf-8")
                with self.assertRaises(rg.DriverError, msg=bad):
                    rg.load_pins(p, added=True)
            with self.assertRaises(rg.DriverError):
                rg.load_pins(Path(tmp) / "none.json", added=False)


class PinnedRunTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-pins-"))
        self._orig = (rg.find_exe, rg.subprocess.run, rg.manifest_path)
        rg.find_exe = lambda build_dir, subdir, name, config: Path(name)

    def tearDown(self):
        rg.find_exe, rg.subprocess.run, rg.manifest_path = self._orig
        shutil.rmtree(self.tmp, ignore_errors=True)

    def commands(self, phase: str, cases: list[dict], **options) -> dict[str, list[str]]:
        manifest = self.tmp / "cases.json"
        manifest.write_text(json.dumps({"phase": phase, "cases": cases}), encoding="utf-8")
        rg.manifest_path = lambda golden_dir, p: manifest
        rg.subprocess.run = fake = Fake()
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            rg.run(argparse.Namespace(build_dir=str(self.tmp), phase=phase, config="Debug", out_dir=str(self.tmp / "out"),
                                      **options))
        return {Path(c[c.index("--out") + 1]).stem: c for c in fake.headless}

    @staticmethod
    def case(name: str, **keys) -> dict:
        return {"name": name, "backend": "vulkan", "scene": "a.gltf", "width": 4, "height": 4, "ref": "r.png", **keys}

    def test_pins_precede_the_cvars_of_a_case(self):
        cmds = self.commands("f05", [self.case("a", cvars=["r.X=1"]), self.case("b", cvars=["r.TAA.Enable=1"]),
                                     self.case("c", sg=["2"])])
        self.assertEqual(cvars_of(cmds["a"]), LEGACY + ["r.X=1"])
        self.assertEqual(cvars_of(cmds["b"]), LEGACY + ["r.TAA.Enable=1"])  # the last value of a source wins
        self.assertEqual(cvars_of(cmds["c"]), LEGACY)
        self.assertEqual(cmds["c"][-2:], ["--sg", "2"])

    def test_every_phase_before_f08_is_pinned_and_f08_is_not(self):
        # Every phase with a hash file, so that a phase added by another branch cannot be forgotten.
        phases = sorted(p.parent.name for p in (REPO / "tests" / "golden").glob("f*/render_hashes.txt")
                        if p.parent.name < "f08" or p.parent.name == "f16")
        self.assertIn("f06n", phases)
        for phase in phases + ["f07"]:
            self.assertEqual(cvars_of(self.commands(phase, [self.case("a")])["a"]), LEGACY, phase)
        self.assertEqual(cvars_of(self.commands("f08", [self.case("a")])["a"]), [])

    def test_no_pins_renders_with_the_defaults(self):
        cmds = self.commands("f05", [self.case("a", cvars=["r.X=1"])], no_pins=True)
        self.assertEqual(cvars_of(cmds["a"]), ["r.X=1"])

    def test_no_pins_never_writes_hashes(self):
        se = io.StringIO()
        with contextlib.redirect_stderr(se):
            rc = rg.main(["--phase", "f05", "--build-dir", str(self.tmp), "--no-pins", "--update-hashes"])
        self.assertEqual(rc, 2)
        self.assertIn("--no-pins", se.getvalue())

    def test_the_mirror_and_its_partners_are_pinned(self):
        rg.subprocess.run = fake = Fake()
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            rg.run(argparse.Namespace(build_dir=str(self.tmp), phase="f05", config="Debug", out_dir=str(self.tmp / "out"),
                                      mirror="d3d12", partner_dir=None, jobs=1))
        self.assertEqual({c[c.index("--backend") + 1] for c in fake.headless}, {"vulkan", "d3d11", "d3d12"})
        for c in fake.headless:
            self.assertEqual(cvars_of(c)[:len(LEGACY)], LEGACY)


class OtherReadersTest(unittest.TestCase):
    """The drivers outside run_golden.py that render a glTF scene with default cvars."""

    def test_viewer_driver(self):
        viewer = _load("run_viewer_pins", REPO / "tests" / "viewer" / "run_viewer.py")
        cmd = viewer.pinned(["viewer.exe", "a.gltf", "--cvar", "r.TAA.Enable=1"])
        self.assertEqual(cmd[0], "viewer.exe")
        self.assertEqual(cvars_of(cmd), LEGACY + ["r.TAA.Enable=1"])
        source = (REPO / "tests" / "viewer" / "run_viewer.py").read_text(encoding="utf-8")
        popens = re.findall(r"subprocess\.Popen\((\w+)", source)
        self.assertGreaterEqual(len(popens), 2)
        self.assertEqual(set(popens), {"pinned"})  # subprocess.Popen(pinned(...

    def test_renderer_test_executables(self):
        unit = REPO / "tests" / "unit"
        self.assertIn("golden/f08/pins.json", (unit / "renderer" / "RendererTestMain.h").read_text(encoding="utf-8"))
        cmake = (unit / "CMakeLists.txt").read_text(encoding="utf-8")
        checked = 0
        for name, sources in re.findall(r"add_executable\((renderer_\w+)([^)]*)\)", cmake):
            texts = [(unit / s).read_text(encoding="utf-8") for s in re.findall(r"renderer/\w+\.cpp", sources)]
            if any(re.search(r'(?<!Splat)Renderer::create\(|"FacadeTestUtil.h"', t) for t in texts):
                self.assertTrue(any('#include "RendererTestMain.h"' in t for t in texts), f"{name} renders without the pins")
                checked += 1
        self.assertGreaterEqual(checked, 11)

    def test_headless_ctests(self):
        cmake = (REPO / "tests" / "golden" / "CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("f08/pins.json", cmake)
        self.assertRegex(cmake, r'"-DARGS_A=\$\{pins\}')
        self.assertRegex(cmake, r'"-DARGS_B=\$\{pins\}')


if __name__ == "__main__":
    unittest.main()
