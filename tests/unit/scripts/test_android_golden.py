"""scripts/ci/android_golden.py (plan F11 Task 6). No device."""
import json
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(REPO / "scripts"), str(REPO / "scripts" / "ci")]
import android_golden as ag  # noqa: E402
import run_golden  # noqa: E402


def case(name, backend="vulkan", **more):
    return {"name": name, "backend": backend, "scene": "builtin:triangle", **more}


class ShardTest(unittest.TestCase):
    CASES = [case("a"), case("b", "d3d11"), case("c", sameAs="a"), case("d"), {"name": "p", "test": "a", "compareWith": "b"},
             {"name": "q", "test": "d", "compareWith": "e"}, case("e", differsFrom={"case": "d", "minMeanFlip": 0.1}), case("f")]

    def names(self, cases):
        return [c["name"] for c in cases]

    def test_only_vulkan(self):
        self.assertEqual(self.names(ag.vulkan_cases(self.CASES)), ["a", "c", "d", "q", "e", "f"])
        with self.assertRaises(SystemExit):
            ag.vulkan_cases([case("a", sameAs="b"), case("b", "d3d11")])

    def test_cases_that_name_each_other_stay_together(self):
        self.assertEqual([self.names(g) for g in ag.groups(ag.vulkan_cases(self.CASES))], [["a", "c"], ["d", "q", "e"], ["f"]])

    def test_the_shards_hold_every_committed_vulkan_case_once(self):
        phases = {p: run_golden.load_manifest(run_golden.manifest_path(run_golden.GOLDEN_DIR, p))["cases"] for p in ag.PHASES}
        wanted = sorted((p, c["name"]) for p, cases in phases.items() for c in cases if c.get("backend") == "vulkan")
        parts = [ag.shard(phases, k, 6) for k in range(1, 7)]
        got = sorted((p, c["name"]) for part in parts for p, cases in part.items() for c in cases if "backend" in c)
        self.assertEqual(got, wanted)
        sizes = [sum(map(len, part.values())) for part in parts]
        self.assertLess(max(sizes) - min(sizes), 12)


    def test_inputs_follow_the_files_of_a_gltf(self):
        cases = [case("a", scene="tests/assets/f05/reference_scene.gltf"), case("b")]
        found = {f.relative_to(REPO).as_posix() for f in ag.inputs(cases)}
        self.assertLessEqual({"tests/assets/environments", "tests/assets/f02", "tests/assets/f05",
                              "tests/assets/glTF-Sample-Assets/Models/Sponza/glTF"}, found)

    def test_listed_keeps_whole_groups(self):
        got = ag.listed({"f1": ag.vulkan_cases(self.CASES), "f2": [case("z")]}, {"c": {}})
        self.assertEqual({p: self.names(c) for p, c in got.items()}, {"f1": ["a", "c"]})


class VerdictTest(unittest.TestCase):
    def verdict(self, known=None, **c):
        result = {"name": "x", "status": "FAIL", "reason": "over-threshold", "flipMean": 0.06, "thresholdFlip": 0.05, **c}
        return ag.verdict({"cases": [result]}, {"x": known} if known else {})

    def test_known_only_up_to_its_measured_value(self):
        entry = {"cause": "c", "maxFlip": 0.07}
        self.assertEqual(self.verdict(entry), ({"KNOWN": 1}, []))
        for change in ({"flipMean": 0.08}, {"flipMean": None}, {"reason": "renders-equal"}, {"reason": "headless"},
                       {"probes": [{"pass": False}]}):
            with self.subTest(change):
                counts, problems = self.verdict(entry, **change)
                self.assertEqual(counts, {"FAIL": 1})
                self.assertEqual(len(problems), 1)

    def test_an_unlisted_failure_and_an_entry_that_is_not_needed(self):
        self.assertEqual(len(self.verdict()[1]), 1)
        self.assertEqual(self.verdict(status="PASS"), ({"PASS": 1}, []))
        self.assertIn("remove the entry", self.verdict({"cause": "c", "maxFlip": 1}, status="PASS")[1][0])
        self.assertEqual(self.verdict(status="XPASS")[0], {"XPASS": 1})
        self.assertEqual(len(self.verdict(status="XPASS")[1]), 1)

    def test_the_committed_list_has_a_cause_for_every_case(self):
        known = json.loads(ag.KNOWN_FILE.read_text(encoding="utf-8"))["known"]
        names = {c["name"] for p in ag.PHASES for c in run_golden.load_manifest(run_golden.manifest_path(run_golden.GOLDEN_DIR, p))["cases"]}
        for name, entry in known.items():
            with self.subTest(name):
                self.assertIn(name, names)
                self.assertTrue(entry["cause"].strip())
                self.assertGreater(entry["maxFlip"], 0)


if __name__ == "__main__":
    unittest.main()
