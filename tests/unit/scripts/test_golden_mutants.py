"""Tests for scripts/ci/golden_mutants.py (plan F12 Task 12): a rule with "cvars" still finds a wrong render.

Run: python -m unittest tests/unit/scripts/test_golden_mutants.py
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
spec = importlib.util.spec_from_file_location("golden_mutants", REPO / "scripts" / "ci" / "golden_mutants.py")
gm = importlib.util.module_from_spec(spec)
sys.modules["golden_mutants"] = gm
spec.loader.exec_module(gm)
RULES = json.loads((REPO / "tests" / "golden" / "f12" / "lavapipe.json").read_text(encoding="utf-8"))
KEY = "f08:sg.0.vulkan"


class MutantsTest(unittest.TestCase):
    """main() with a fake headless; the mean FLIP comes from the settings of the render."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.tmp = Path(self._tmp.name)
        self._orig = (gm.run_golden.find_exe, gm.run_golden.dump_caps, gm.run_golden.render_case, gm.lavapipe.mean_flip)
        self.adapter, self.flips, self.failure, self.calls = "llvmpipe (LLVM 22)", {}, None, []
        gm.run_golden.find_exe = lambda build_dir, subdir, name, config: Path(name)
        gm.run_golden.dump_caps = lambda headless, out_dir, backend: {"adapterName": self.adapter}

        def render(headless, case, png):
            Path(png).write_text(case["cvars"][-1], encoding="utf-8")
            self.calls.append(case["cvars"])
            return types.SimpleNamespace(failure=self.failure, stderr="validation")

        def flip(golden, test, ref, ignore_one_step=False):
            self.assertTrue(ignore_one_step)  # as the rule
            return self.flips.get(test.read_text(encoding="utf-8"), 0.05)

        gm.run_golden.render_case, gm.lavapipe.mean_flip = render, flip
        self.flips["r.Texture.MaxAnisotropy=1"] = 0.005

    def tearDown(self):
        gm.run_golden.find_exe, gm.run_golden.dump_caps, gm.run_golden.render_case, gm.lavapipe.mean_flip = self._orig
        self._tmp.cleanup()

    def main(self) -> tuple[int, str]:
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            code = gm.main(["--build-dir", "b", "--out-dir", str(self.tmp / "out")])
        return code, so.getvalue()

    def test_every_rule_with_cvars_has_at_least_three_mutants(self):
        self.assertEqual(sorted(gm.MUTANTS), sorted(k for k, o in RULES["overrides"].items() if "cvars" in o))
        for mutants in gm.MUTANTS.values():
            self.assertGreaterEqual(len(mutants), 3)

    def test_the_render_passes_and_every_mutant_fails(self):
        code, out = self.main()
        self.assertEqual(code, 0, out)
        self.assertIn(f"{KEY}: 0.00500 as the rule renders it (threshold 0.01); r.Exposure=1.05 0.05000", out)
        self.assertTrue(all("r.Texture.MaxAnisotropy=1" in c for c in self.calls))
        self.assertEqual(len(self.calls), 1 + len(gm.MUTANTS[KEY]))

    def test_a_mutant_below_the_threshold_is_an_error(self):
        self.flips["r.Exposure=1.05"] = 0.01
        code, out = self.main()
        self.assertEqual(code, 1, out)
        self.assertIn(f"::error title=golden mutants::{KEY}: r.Exposure=1.05 is not noticed: 0.01000 of 0.01", out)

    def test_a_render_over_the_threshold_or_a_failed_one_is_an_error(self):
        self.flips["r.Texture.MaxAnisotropy=1"] = 0.011
        code, out = self.main()
        self.assertEqual(code, 1, out)
        self.assertIn("the render without a mutant fails", out)
        self.failure = "headless exited 4"
        code, out = self.main()
        self.assertEqual(code, 1, out)
        self.assertIn("headless exited 4", out)

    def test_another_adapter_is_an_error(self):
        self.adapter = "NVIDIA"
        code, out = self.main()
        self.assertEqual(code, 2, out)
        self.assertIn("the adapter is 'NVIDIA', not llvmpipe*", out)


if __name__ == "__main__":
    unittest.main()
