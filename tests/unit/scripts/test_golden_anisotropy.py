"""Tests for scripts/ci/golden_anisotropy.py (plan F12 Task 8): the proof for the wider thresholds of tests/golden/f12/lavapipe.json.

Run: python -m unittest tests/unit/scripts/test_golden_anisotropy.py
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
spec = importlib.util.spec_from_file_location("golden_anisotropy", REPO / "scripts" / "ci" / "golden_anisotropy.py")
ga = importlib.util.module_from_spec(spec)
sys.modules["golden_anisotropy"] = ga
spec.loader.exec_module(ga)
RULES = json.loads((REPO / "tests" / "golden" / "f12" / "lavapipe.json").read_text(encoding="utf-8"))
RTX = {"adapterName": "NVIDIA GeForce RTX 3070 Ti", "apiVersion": "1.4.1"}
PARAVIRTUAL = {"adapterName": "Apple Paravirtual device", "apiVersion": "MSL 3.2"}
LAVAPIPE = {"adapterName": "llvmpipe (LLVM 22)", "apiVersion": "1.4.2"}


class InputsTest(unittest.TestCase):
    """The committed inputs."""

    def test_every_wider_threshold_has_its_inputs(self):
        wider = [k for k, o in RULES["overrides"].items() if "thresholdFlip" in o or "cvars" in o]
        self.assertEqual(ga.wider_cases(RULES), wider)
        doc = json.loads((ga.INPUTS / "inputs.json").read_text(encoding="utf-8"))
        self.assertIn("RTX 3070 Ti", doc["adapter"])
        self.assertEqual(sorted(doc["sha256"]), sorted(p.name for p in ga.INPUTS.glob("*.png")))
        for name, sha in doc["sha256"].items():
            self.assertEqual(ga.run_golden.file_sha256(ga.INPUTS / name), sha, name)
        for key in wider:
            self.assertIn(f"{key.partition(':')[2]}.a1.png", doc["sha256"])
            self.assertIn(f"{key.partition(':')[2]}.a16.png", doc["sha256"])


    def test_a_rule_with_cvars_compares_with_the_input_of_the_same_settings(self):
        """Plan F12 Task 12: the reference is the render of the RTX 3070 Ti that inputs.json describes."""
        rules = {k.partition(":")[2]: o for k, o in RULES["overrides"].items() if "cvars" in o}
        self.assertEqual(sorted(rules), ["sg.0.vulkan"])
        for name, rule in rules.items():
            self.assertEqual((rule["cvars"], rule["ref"]), (ga.FILTER, f"../f12/anisotropy/{name}.a1.png"))


class MainTest(unittest.TestCase):
    """main() with a fake headless and a fake golden, on one case of 4 x 4 pixels."""

    KEY = "f08:sp.50.DamagedHelmet.vulkan"
    NAME = "sp.50.DamagedHelmet.vulkan"

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.tmp = Path(self._tmp.name)
        self._orig = (ga.INPUTS, ga.wider_cases, ga.subprocess.run, ga.run_golden.find_exe, ga.lavapipe.mean_flip, ga.one_step_cases)
        ga.INPUTS = self.tmp / "inputs"
        ga.wider_cases = lambda rules: [self.KEY]
        ga.run_golden.find_exe = lambda build_dir, subdir, name, config: Path(name)
        ga.lavapipe.mean_flip = lambda golden, test, ref, ignore_one_step=False: 0.0 if test.read_bytes() == ref.read_bytes() else 0.009

    def tearDown(self):
        ga.INPUTS, ga.wider_cases, ga.subprocess.run, ga.run_golden.find_exe, ga.lavapipe.mean_flip, ga.one_step_cases = self._orig
        self._tmp.cleanup()

    def image(self, changed: int) -> bytes:
        return ga.run_golden.encode_png(4, 4, bytes([90, 0, 0] * changed + [100, 0, 0] * (16 - changed)), 3)

    def run_main(self, caps: dict, changed: dict[str, int], *args: str, setting: str = "r.Texture.MaxAnisotropy=1") -> tuple[int, str]:
        """`changed`: "16" (as it is) and "1" (with `setting`) -> pixels of the render that differ."""
        self.commands = []

        def fake(cmd, **kw):
            if cmd[0] == "git":
                return types.SimpleNamespace(returncode=0, stdout="abc1234\n", stderr="")
            if "--dump-caps" in cmd:
                Path(cmd[cmd.index("--dump-caps") + 1]).write_text(json.dumps(caps), encoding="utf-8")
            else:
                self.commands.append(cmd)
                value = "1" if setting in cmd else "16"
                if value not in changed:
                    return types.SimpleNamespace(returncode=4, stdout="", stderr="validation")
                Path(cmd[cmd.index("--out") + 1]).write_bytes(self.image(changed[value]))
            return types.SimpleNamespace(returncode=0, stdout="", stderr="")

        ga.subprocess.run = fake
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            code = ga.main(["--build-dir", "b", "--out-dir", str(self.tmp / "out"), *args])
        return code, so.getvalue()

    def write(self) -> None:
        code, out = self.run_main(RTX, {"16": 0, "1": 0}, "--write-inputs")
        self.assertEqual(code, 0, out)

    def test_the_inputs_have_the_adapter_and_their_hashes(self):
        self.write()
        doc = json.loads((ga.INPUTS / "inputs.json").read_text(encoding="utf-8"))
        self.assertEqual((doc["adapter"], doc["apiVersion"]), (RTX["adapterName"], RTX["apiVersion"]))
        self.assertEqual(set(doc["sha256"]), {f"{self.NAME}.a1.png", f"{self.NAME}.a16.png"})

    def test_the_numbers_of_both_settings_are_an_annotation(self):
        self.write()
        code, out = self.run_main(LAVAPIPE, {"16": 8, "1": 2})
        self.assertEqual(code, 0, out)
        self.assertIn("::notice title=anisotropic filtering::llvmpipe (LLVM 22) against NVIDIA GeForce RTX 3070 Ti", out)
        self.assertIn(f"{self.KEY}: as it is: mean FLIP 0.00900 (0.00900 without one-step differences), 8 pixels of 16 differ by "
                      "more than 2, the largest difference is 10 | r.Texture.MaxAnisotropy=1: mean FLIP 0.00900 (0.00900 without "
                      "one-step differences), 2 pixels", out)

    def test_a_difference_that_stays_without_the_filter_is_an_error(self):
        self.write()
        code, out = self.run_main(LAVAPIPE, {"16": 8, "1": 4})  # not less than half
        self.assertEqual(code, 1, out)
        self.assertIn(f"::error title=anisotropic filtering::{self.KEY}: the filter is not the cause", out)
        ga.lavapipe.mean_flip = lambda *a, **kw: 0.011  # over the threshold that the case has everywhere (0.01)
        code, out = self.run_main(LAVAPIPE, {"16": 8, "1": 2})
        self.assertEqual(code, 1, out)

    def test_the_one_step_differences_count_as_in_the_rule_of_the_case(self):
        """Plan F12 Task 12: a rule with "ignoreOneStep" and the filter as the other cause."""
        self.write()
        ga.lavapipe.mean_flip = lambda *a, ignore_one_step=False, **kw: 0.005 if ignore_one_step else 0.017
        code, out = self.run_main(LAVAPIPE, {"16": 8, "1": 2})
        self.assertEqual(code, 1, out)
        ga.one_step_cases = lambda rules: [self.KEY]
        code, out = self.run_main(LAVAPIPE, {"16": 8, "1": 2})
        self.assertEqual(code, 0, out)
        self.assertIn("r.Texture.MaxAnisotropy=1: mean FLIP 0.01700 (0.00500 without one-step differences), 2 pixels", out)

    def test_a_case_without_a_rule_can_be_measured(self):
        ga.wider_cases = lambda rules: []
        code, out = self.run_main(RTX, {"16": 0, "1": 0}, "--case", self.KEY, "--write-inputs")
        self.assertEqual(code, 0, out)
        code, out = self.run_main(LAVAPIPE, {"16": 8, "1": 2}, "--case", self.KEY)
        self.assertEqual(code, 0, out)
        self.assertIn(f"{self.KEY}: as it is: mean FLIP 0.00900", out)

    def test_metal_against_inputs_of_d3d12(self):
        """Plan F13 Task 10b: no Metal device has the inputs' adapter; the common references of the cases are D3D12 renders."""
        ga.wider_cases = lambda rules: []
        inputs = ("--backend", "metal", "--case", "f08:sg.0.metal", "--inputs", str(self.tmp / "other"))
        code, out = self.run_main(RTX, {"16": 0, "1": 0}, *inputs, "--write-inputs")
        self.assertEqual(code, 0, out)
        self.assertEqual({c[c.index("--backend") + 1] for c in self.commands}, {"d3d12"})
        self.assertEqual({p.name for p in (self.tmp / "other").glob("*.png")}, {"sg.0.metal.a16.png", "sg.0.metal.a1.png"})
        self.assertFalse(ga.INPUTS.exists())
        # The rounding of this device alone is over the threshold; the case ignores it, so its value without it counts.
        ga.lavapipe.mean_flip = lambda golden, test, ref, ignore_one_step=False: 0.004 if ignore_one_step else 0.012
        ga.one_step_cases = lambda rules: ["f08:sg.0.metal"]
        code, out = self.run_main(PARAVIRTUAL, {"16": 8, "1": 2}, *inputs)
        self.assertEqual(code, 0, out)
        self.assertEqual({c[c.index("--backend") + 1] for c in self.commands}, {"metal"})
        self.assertIn("f08:sg.0.metal: as it is: mean FLIP 0.01200 (0.00400 without one-step differences), 8 pixels", out)
        ga.one_step_cases = lambda rules: []
        self.assertEqual(self.run_main(PARAVIRTUAL, {"16": 8, "1": 2}, *inputs)[0], 1)

    def test_other_settings_than_the_filter(self):
        settings = ("--setting", "r.HDR.Force=1", "--setting", "r.Bloom.Quality=0")
        code, out = self.run_main(RTX, {"16": 0, "1": 0}, *settings, "--write-inputs", setting="r.HDR.Force=1")
        self.assertEqual(code, 0, out)
        code, out = self.run_main(LAVAPIPE, {"16": 8, "1": 0}, *settings, setting="r.HDR.Force=1")
        self.assertEqual(code, 0, out)
        self.assertIn("| r.HDR.Force=1 r.Bloom.Quality=0: mean FLIP 0.00000", out)
        self.assertIn("r.Bloom.Quality=0", self.commands[1])
        self.assertNotIn("r.Texture.MaxAnisotropy=1", self.commands[1])
        self.assertEqual(self.run_main(LAVAPIPE, {"16": 8, "1": 0})[0], 2)  # the inputs were made with other settings

    def test_a_failed_render_is_an_error(self):
        self.write()
        code, out = self.run_main(LAVAPIPE, {"16": 8})
        self.assertEqual(code, 1, out)
        self.assertIn("headless exited 4", out)

    def test_the_adapter_of_the_inputs_must_render_them_again(self):
        self.write()
        self.assertEqual(self.run_main(RTX, {"16": 0, "1": 0})[0], 0)
        code, out = self.run_main(RTX, {"16": 0, "1": 1})
        self.assertEqual(code, 1, out)
        self.assertIn("differs from its input", out)


if __name__ == "__main__":
    unittest.main()
