"""Tests for .github/workflows/linux-gfx.yml (plan F12 Task 11): which branches start it, when the full golden set runs, and that
the files it names exist. Read as text: Python has no YAML parser of its own.

Run: python -m unittest tests/unit/scripts/test_linux_gfx_workflow.py
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TEXT = (REPO / ".github" / "workflows" / "linux-gfx.yml").read_text(encoding="utf-8")
CODE = "\n".join(line for line in TEXT.splitlines() if not line.lstrip().startswith("#"))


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
        for name in ("main", "f12-linux", "f13-metal", "lane/f12-gate-1", "lane/f10-webgpu"):
            self.assertTrue(any(matches(name, p) for p in branches("push")), name)
        self.assertFalse(any(matches("claude/f11-android", p) for p in branches("push")))

    def test_pull_requests_into_main_start_it_for_the_same_files(self):
        self.assertEqual(branches("pull_request"), ["main"])
        paths = [re.findall(r"^ +- '(.*)'$", block(block(CODE, event, 2), "paths", 4), re.M) for event in ("push", "pull_request")]
        self.assertIn("engine/**", paths[0])
        self.assertEqual(paths[0], paths[1])

    def test_a_new_push_ends_the_older_run_of_its_branch_only(self):
        rule = block(CODE, "concurrency", 0)
        self.assertIn("${{ github.ref }}", rule)
        self.assertIn("cancel-in-progress: true", rule)


class JobTest(unittest.TestCase):
    def test_the_jobs(self):
        self.assertEqual(re.findall(r"^  ([\w-]+):$", block(CODE, "jobs", 0), re.M), ["window", "build", "audio", "golden"])

    def test_the_full_golden_set_runs_on_main_on_gate_branches_and_on_demand(self):
        condition = re.search(r"fromJSON\(\((.*)\)\n", block(CODE, "golden", 2)).group(1)
        self.assertEqual(set(condition.split(" || ")),
                         {"github.ref == 'refs/heads/main'", "startsWith(github.ref_name, 'lane/f12-gate-')",
                          "contains(github.event.head_commit.message, '[golden full]')"})

    def test_the_named_scripts_and_tests_exist(self):
        named = set(re.findall(r"(?:scripts|tests)/[\w/.-]+\.(?:py|sh)", CODE))
        self.assertIn("scripts/ci/golden_lavapipe.py", named)
        self.assertEqual([n for n in sorted(named) if not (REPO / n).is_file()], [])


if __name__ == "__main__":
    unittest.main()
