"""scripts/ci/android_golden.py (plan F11 Task 6). No device."""
import json
import sys
import tempfile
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

    def test_the_images_of_the_known_cases_can_be_compared_between_the_jobs(self):
        cases = [("a", ["PASS", 0.0, 0.01]), ("b", ["FAIL", 0.0183, 0.01, "0123456789abcdef"]), ("c", ["FAIL", 0.02, 0.01, "ff"]),
                 ("d", ["FAIL", None, 0.01, "ee"])]  # d: headless failed
        self.assertEqual(ag.fingerprints(dict(cases), {"a": {}, "b": {}, "d": {}}), ["b 0.0183 0123456789ab", "d None ee"])

    def test_the_committed_list_has_a_cause_for_every_case(self):
        known = json.loads(ag.KNOWN_FILE.read_text(encoding="utf-8"))["known"]
        names = {c["name"] for p in ag.PHASES for c in run_golden.load_manifest(run_golden.manifest_path(run_golden.GOLDEN_DIR, p))["cases"]}
        for name, entry in known.items():
            with self.subTest(name):
                self.assertIn(name, names)
                self.assertTrue(entry["cause"].strip())
                self.assertGreater(entry["maxFlip"], 0)


LOG = "[info] backend vulkan: {}\n[info] VK_LAYER_KHRONOS_validation\nframe_ms_avg=1\n"


class FakeDevice:
    """headless writes its picture and ends with `code`."""
    def __init__(self, code=0, log=LOG.format("llvmpipe (LLVM 21.1.8, 256 bits)")):
        self.code, self.log = code, log

    def run(self, program, args, push=(), pull=(), env=(), timeout=0):
        Path(pull[0]).write_bytes(b"png")
        return self.code, self.log


class RenderTest(unittest.TestCase):
    def render(self, **more):
        with tempfile.TemporaryDirectory() as tmp:
            self.runner = ag.OnDevice(FakeDevice(**more), Path(tmp), Path(tmp))
            return self.runner.render_case(Path(tmp) / "headless", case("a", width=8, height=8, ref="a.png"), Path(tmp) / "a.png").failure

    def test_a_case_on_the_emulators_driver(self):
        self.assertIsNone(self.render())
        self.assertEqual(self.runner.adapters, {"llvmpipe (LLVM 21.1.8, 256 bits)"})

    def test_a_report_without_an_adapter_name_fails(self):
        self.assertIn("no adapter", self.render(log="VK_LAYER_KHRONOS_validation\n"))

    def test_another_adapter_fails(self):
        self.assertIn("SwiftShader", self.render(log=LOG.format("SwiftShader Device (LLVM 16.0.0)")))

    def test_without_the_validation_layer(self):
        self.assertIn("validation layer", self.render(log="[info] backend vulkan: llvmpipe\n"))

    def test_exit_77_is_not_a_pass(self):
        why = self.render(code=77)
        self.assertEqual(why, "headless exited 77")
        # What run_golden makes of it is a failure of the run, for a listed case too.
        result = {"cases": [{"name": "a", "status": "FAIL", "reason": "headless", "detail": why, "flipMean": None}]}
        for known in ({}, {"a": {"cause": "c", "maxFlip": 1}}):
            self.assertEqual(ag.verdict(result, known)[0], {"FAIL": 1})
            self.assertEqual(len(ag.verdict(result, known)[1]), 1)

    def test_a_phase_that_ran_without_one_adapter_fails(self):
        self.assertEqual(ag.adapter_problems({"llvmpipe (LLVM 21.1.8, 256 bits)"}), [])
        self.assertEqual(len(ag.adapter_problems(set())), 1)
        self.assertEqual(len(ag.adapter_problems({"llvmpipe (a)", "llvmpipe (b)"})), 1)


if __name__ == "__main__":
    unittest.main()
