"""Tests for .github/workflows/metal.yml (plan F13 Tasks 10b and 12): which branches start it, when the jobs `ios`, `golden` and
`probe` run, and which files `ios` looks at. Read as text: Python has no YAML parser of its own.

Run: python -m unittest tests/unit/scripts/test_metal_workflow.py
"""
from __future__ import annotations

import re
import subprocess
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TEXT = (REPO / ".github" / "workflows" / "metal.yml").read_text(encoding="utf-8")
CI = (REPO / ".github" / "workflows" / "ci.yml").read_text(encoding="utf-8")
CODE = "\n".join(line for line in TEXT.splitlines() if not line.lstrip().startswith("#"))


def job(name: str) -> str:
    m = re.search(rf"^  {re.escape(name)}:\n((?:    .*\n|\n)*)", CODE + "\n", re.M)
    if not m:
        raise AssertionError(f"no job '{name}'")
    return m.group(1)


def condition(name: str) -> str:
    return re.search(r"^    if: (.*)$", job(name), re.M).group(1)


def block(text: str, key: str, indent: int) -> str:
    """The lines below `key:` that are indented deeper than it."""
    m = re.search(rf"^ {{{indent}}}{re.escape(key)}:.*\n((?: {{{indent + 1},}}.*\n|\n)*)", text + "\n", re.M)
    if not m:
        raise AssertionError(f"no '{key}:' with an indent of {indent}")
    return m.group(1)


def branches(event: str) -> list[str]:
    return re.findall(r"[\w*/.-]+", re.search(r"branches: \[(.*)\]", block(CODE, event, 2)).group(1))


def matches(name: str, pattern: str) -> bool:
    """The branch filter of GitHub: `*` stops at a slash, `**` does not."""
    return re.fullmatch(re.escape(pattern).replace(r"\*\*", ".*").replace(r"\*", "[^/]*"), name) is not None


class TriggerTest(unittest.TestCase):
    def test_every_phase_and_lane_branch_starts_it(self):
        for name in ("main", "f13-metal", "f10-web", "lane/f13-gate-1", "lane/f13-probe", "lane/f10-webgpu"):
            self.assertTrue(any(matches(name, p) for p in branches("push")), name)
        self.assertFalse(any(matches("claude/f11-android", p) for p in branches("push")))

    def test_pull_requests_into_main_start_it_for_the_same_files(self):
        self.assertEqual(branches("pull_request"), ["main"])
        paths = [re.findall(r"'(.*?)'", block(block(CODE, "on", 0), event, 2).split("paths:")[1]) for event in ("push", "pull_request")]
        self.assertIn("engine/**", paths[0])
        self.assertIn(".github/workflows/metal.yml", paths[0])
        self.assertEqual(paths[0], paths[1])

    def test_a_pull_request_is_compared_with_its_base(self):
        self.assertIn("BEFORE: ${{ github.event.pull_request.base.sha || github.event.before }}", job("changes"))

    def test_the_probe_runs_only_by_hand(self):
        self.assertEqual(condition("probe"), "github.event_name == 'workflow_dispatch'")
        self.assertNotIn("probe", job("changes"))

    def test_the_full_golden_set_runs_on_main_and_on_gate_branches(self):
        pack = job("cpu")[job("cpu").index("id: pack"):].split("run:")[0]
        self.assertIn("(github.ref == 'refs/heads/main' || startsWith(github.ref, 'refs/heads/lane/f13-gate-'))", pack)
        self.assertTrue(condition("golden").startswith("${{ !cancelled() && needs.cpu.outputs.packed == 'success' }}"))

    def test_the_committed_msl_is_checked_here_and_not_in_ci_yml(self):
        self.assertIn("scripts/check_metal.py --dir tests/shaders/msl", job("cpu"))
        self.assertNotIn("check_metal.py", CI)
        self.assertNotRegex(CI, r"runs-on: macos")

    def test_shader_validation_is_reported_and_fails_nothing(self):  # decisions D2 and D3 of the plan
        steps = [step for step in job("cpu").split("\n      - ") if "MTL_SHADER_VALIDATION" in step]
        self.assertEqual(len(steps), 1)
        self.assertIn("continue-on-error: true", steps[0])
        self.assertIn("::notice title=shader validation::", steps[0])
        self.assertTrue(job("cpu").rstrip().endswith(steps[0].rstrip()))  # the last one: it may end a process at work on the GPU

    def test_the_named_scripts_exist(self):
        named = set(re.findall(r"(?:scripts|tests)/[\w/.-]+\.(?:py|sh)", CODE))
        self.assertIn("scripts/ci/golden_lavapipe.py", named)
        self.assertEqual([n for n in sorted(named) if not (REPO / n).is_file()], [])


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

    def test_other_pushes_use_two_macos_jobs(self):
        names = re.findall(r"^  ([\w-]+):$", CODE[CODE.index("\njobs:"):], re.M)
        macos = [n for n in names if re.search(r"^    runs-on: macos-", job(n), re.M)]
        self.assertEqual(macos, ["cpu", "golden", "build-macos-26", "ios"])  # `golden`: packed only on main and on a gate branch


if __name__ == "__main__":
    unittest.main()
