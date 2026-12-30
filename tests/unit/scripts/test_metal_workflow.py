"""Tests for .github/workflows/metal.yml (plan F13 Task 10b): when the job `ios` runs, and which files it looks at. Read as text:
Python has no YAML parser of its own.

Run: python -m unittest tests/unit/scripts/test_metal_workflow.py
"""
from __future__ import annotations

import re
import subprocess
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TEXT = (REPO / ".github" / "workflows" / "metal.yml").read_text(encoding="utf-8")
CODE = "\n".join(line for line in TEXT.splitlines() if not line.lstrip().startswith("#"))


def job(name: str) -> str:
    m = re.search(rf"^  {re.escape(name)}:\n((?:    .*\n|\n)*)", CODE + "\n", re.M)
    if not m:
        raise AssertionError(f"no job '{name}'")
    return m.group(1)


def condition(name: str) -> str:
    return re.search(r"^    if: (.*)$", job(name), re.M).group(1)


class IosTest(unittest.TestCase):
    def files(self) -> set[str]:
        """The tracked files that start the job, by the path list of the job `changes`."""
        specs = re.search(r"^ +IOS_FILES: >-\n((?: {12,}.*\n)+)", job("changes"), re.M).group(1).split()
        out = subprocess.run(["git", "-C", str(REPO), "ls-files", "--", *specs], capture_output=True, text=True, check=True).stdout
        for spec in specs:  # a path that no file has is an error of the list
            self.assertTrue(subprocess.run(["git", "-C", str(REPO), "ls-files", "--", spec], capture_output=True).stdout, spec)
        return set(out.splitlines())

    def test_files_that_only_iOS_or_its_shaders_need_start_the_job(self):
        files = self.files()
        for name in ("engine/rhi/metal/MtlFormats.mm", "engine/rhi/CMakeLists.txt", "engine/platform/CMakeLists.txt",
                     "shaders/library.json", "CMakeLists.txt", "CMakePresets.json", "cmake/Dependencies.cmake", "tools/shaderc/Compiler.cpp",
                     "apps/ios_smoke/main.mm", "apps/common/MetalValidation.h", "scripts/ci/build_ios.sh", "scripts/ci/ios_app.py",
                     "scripts/build_metallib.py", "scripts/pack_shaders.py", ".github/workflows/metal.yml"):
            self.assertIn(name, files)

    def test_other_files_do_not(self):
        files = self.files()
        for name in ("apps/viewer/main.cpp", "tests/viewer/run_viewer.py", "tests/golden/f13/metal.json", "scripts/run_golden.py",
                     "tests/unit/CMakeLists.txt", "apps/viewer/CMakeLists.txt", "engine/renderer/Ibl.cpp", "README.md"):
            self.assertTrue((REPO / name).is_file() or name == "README.md", name)
            self.assertNotIn(name, files)

    def test_the_job_runs_for_such_a_file_and_on_every_gate_branch(self):
        self.assertIn("needs: [changes, msl]", job("ios"))
        self.assertEqual(condition("ios"), "${{ !cancelled() && needs.msl.result == 'success' && (needs.changes.outputs.ios == 'true' || "
                                           "startsWith(github.ref, 'refs/heads/lane/f13-gate-')) }}")
        self.assertEqual(condition("changes"), "${{ !startsWith(github.ref, 'refs/heads/lane/f13-gate-') }}")
        self.assertIn("ios: ${{ steps.diff.outputs.ios }}", job("changes"))

    def test_the_probe_stays_on_its_branch(self):
        self.assertEqual(condition("probe"), "startsWith(github.ref, 'refs/heads/lane/f13-probe') && needs.changes.outputs.probe == 'true'")

    def test_other_pushes_use_two_macos_jobs(self):
        names = re.findall(r"^  ([\w-]+):$", CODE[CODE.index("\njobs:"):], re.M)
        macos = [n for n in names if re.search(r"^    runs-on: macos-", job(n), re.M)]
        self.assertEqual(macos, ["cpu", "golden", "build-macos-26", "ios"])  # `golden`: packed only on a gate branch
        self.assertIn("startsWith(github.ref, 'refs/heads/lane/f13-gate-')", job("cpu")[job("cpu").index("id: pack"):].split("run:")[0])


if __name__ == "__main__":
    unittest.main()
