"""scripts/ci/android_golden.py (plan F11 Task 6). No device."""
import json
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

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


class GlesTest(unittest.TestCase):
    """OpenGL ES against the accepted D3D11 images, 3.0 against feature level 10_0 (plan F11 Task 10)."""
    CASES = [case("a.d3d11", "d3d11", ref="../ref/f0/a.png"), case("p.vulkan", ref="../ref/f0/a.png"),
             case("a.d3d11_fl10_0", "d3d11", d3d11FeatureLevel="10_0", ref="../ref/f0/a_t0.png", thresholdFlip=0.01, thresholdReason="own"),
             case("a.d3d11_fl10_0.sanity", "d3d11", d3d11FeatureLevel="10_0", ref="../ref/sample-viewer/a.png", thresholdFlip=0.1,
                  thresholdReason="K-C"),
             case("b.d3d11_fl10_0", "d3d11", d3d11FeatureLevel="10_0", sameAs="a.d3d11_fl10_0")]

    def test_the_cases_and_their_bounds(self):
        m = ag.gles_mirror("gles-es300", self.CASES)
        got = {c["name"]: (c.get("compareWith"), c.get("thresholdFlip")) for c in m.cases}
        self.assertEqual(got, {
            "a.gles_fl10_0": (None, 0.02), "a.gles_fl10_0_vs_d3d11": ("a.d3d11_fl10_0", 0.02),  # the reference is the FL10_0 image
            "a.gles_fl10_0.sanity": (None, 0.1), "a.gles_fl10_0.sanity_vs_d3d11": ("a.d3d11_fl10_0.sanity", 0.02),
            "b.gles_fl10_0": (None, None), "b.gles_fl10_0_vs_d3d11": ("b.d3d11_fl10_0", 0.02)})
        self.assertEqual({c["backend"] for c in m.cases if "backend" in c}, {"gles"})
        self.assertEqual(sorted(m.partners), ["a.d3d11_fl10_0", "a.d3d11_fl10_0.sanity", "b.d3d11_fl10_0"])
        m = ag.gles_mirror("gles-es320", self.CASES)
        self.assertEqual([c["name"] for c in m.cases], ["a.gles", "a.gles_vs_d3d11", "p.gles"])

    def committed(self):
        return {p: run_golden.load_manifest(run_golden.manifest_path(run_golden.GOLDEN_DIR, p))["cases"] for p in ag.PHASES}

    def test_the_shards_hold_every_committed_case_once(self):
        phases = self.committed()
        level_10_0 = sorted((p, c["name"].replace("d3d11", "gles")) for p, cases in phases.items() for c in cases
                            if c.get("d3d11FeatureLevel") == "10_0")
        others = sorted((p, c["name"].replace("vulkan", "gles") if "vulkan" in c["name"] else c["name"] + ".gles")
                        for p, cases in phases.items() for c in cases if c.get("backend") == "vulkan" and p != "f16")
        for backend, wanted in (("gles-es300", level_10_0), ("gles-es320", others)):
            parts = [ag.gles_shard(backend, phases, k, 3) for k in range(1, 4)]
            got = sorted((p, c["name"]) for part in parts for p, m in part.items() for c in m.cases if "backend" in c)
            with self.subTest(backend):
                self.assertLessEqual(set(wanted), set(got))
                self.assertEqual(len(got), len(set(got)))
                for part in parts:
                    for m in part.values():
                        self.assertEqual({c["compareWith"] for c in m.cases if "compareWith" in c}, set(m.partners))

    def test_a_partner_with_its_own_path_goes_there(self):
        case = {"name": "a.d3d11.utf8-out", "backend": "d3d11", "out": "build/f2/a b/c.png"}
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(run_golden, "REPO", Path(tmp) / "repo"), \
                mock.patch.object(ag, "accepted_images", lambda *_: {case["name"]: run_golden.GOLDEN_DIR / "ref/f02/textured-cube.png"}):
            files = ag.write_partners("f02", SimpleNamespace(partners={case["name"]: case}), Path(tmp) / "out")
            self.assertEqual(files, [(Path(tmp) / "repo" / case["out"]).resolve()])
            self.assertTrue(files[0].is_file())

    def test_the_partners_are_the_accepted_images(self):
        for backend, least in (("gles-es300", 91), ("gles-es320", 40)):
            number = 0
            with tempfile.TemporaryDirectory() as tmp:
                for phase, m in ag.gles_shard(backend, self.committed(), 1, 1).items():
                    ag.write_partners(phase, m, Path(tmp) / phase)
                    _, accepted = run_golden.read_hashes(run_golden.GOLDEN_DIR / phase / run_golden.HASH_FILE)
                    for name in m.partners:
                        number += 1
                        with self.subTest(name):
                            self.assertEqual(run_golden.file_sha256(run_golden.case_output(m.partners[name], Path(tmp) / phase)), accepted[name])
                    if backend == "gles-es300":  # every case of feature level 10_0 has its accepted image in the repository
                        self.assertEqual(len(m.partners), sum("backend" in c for c in m.cases))
            self.assertGreaterEqual(number, least)


class VerdictTest(unittest.TestCase):
    def verdict(self, known=None, **c):
        result = {"name": "x", "status": "FAIL", "reason": "over-threshold", "flipMean": 0.06, "thresholdFlip": 0.05, **c}
        return ag.verdict({"cases": [result]}, {"x": known} if known else {}, "emulator.json")

    def test_known_only_up_to_its_measured_value(self):
        entry = {"cause": "c", "maxFlip": 0.07}
        self.assertEqual(self.verdict(entry), ({"KNOWN": 1}, []))
        for change in ({"flipMean": 0.08}, {"flipMean": None}, {"reason": "renders-equal"}, {"reason": "headless"},
                       {"probes": [{"pass": False}]}):
            with self.subTest(change):
                counts, problems = self.verdict(entry, **change)
                self.assertEqual(counts, {"FAIL": 1})
                self.assertEqual(len(problems), 1)

    def test_known_with_a_wider_tolerance_of_its_probes(self):
        entry = {"cause": "c", "maxFlip": 0.07, "probeTol": 4}
        probe = {"pass": False, "rgba": [125, 113, 96, 255], "got": [121, 110, 92, 255], "tol": 2}
        self.assertEqual(self.verdict(entry, probes=[probe]), ({"KNOWN": 1}, []))
        for other in ({**probe, "got": [120, 110, 92, 255]}, {**probe, "got": None}, {"pass": False, "got": [1, 1, 1, 255], "margin": 2}):
            with self.subTest(other):
                self.assertEqual(self.verdict(entry, probes=[probe, other])[0], {"FAIL": 1})

    def test_known_when_rounding_is_the_whole_difference(self):
        entry = {"cause": "c", "ignoreOneStep": True}
        self.assertEqual(self.verdict(entry, flipWithoutOneStep=0.05), ({"KNOWN": 1}, []))
        for change in ({"flipWithoutOneStep": 0.051}, {}, {"flipWithoutOneStep": 0.0, "reason": "headless-failed"},
                       {"flipWithoutOneStep": 0.0, "probes": [{"pass": False}]}):
            with self.subTest(change):
                self.assertEqual(self.verdict(entry, **change)[0], {"FAIL": 1})
        self.assertIn("0.0012 without one-step differences", self.verdict(flipWithoutOneStep=0.0012)[1][0])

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
        phases = {p: run_golden.load_manifest(run_golden.manifest_path(run_golden.GOLDEN_DIR, p))["cases"] for p in ag.PHASES}
        names = {"vulkan": {c["name"] for cases in phases.values() for c in cases},
                 "gles": {c["name"] for b in ("gles-es300", "gles-es320") for m in ag.gles_shard(b, phases, 1, 1).values() for c in m.cases}}
        for backend, of in ag.BACKENDS.items():
            for name, entry in json.loads(of.known_file.read_text(encoding="utf-8"))["known"].items():
                with self.subTest(name):
                    self.assertIn(name, names[backend.partition("-")[0]])
                    self.assertTrue(entry["cause"].strip())
                    if entry.get("ignoreOneStep") is not True:  # one of the two: a rounding gets no wider bound
                        self.assertGreater(entry["maxFlip"], 0)
                    self.assertLessEqual(set(entry), {"cause", "maxFlip", "probeTol"} if "maxFlip" in entry else {"cause", "ignoreOneStep"})


LOG = "[info] backend vulkan: {}\n[info] VK_LAYER_KHRONOS_validation\nframe_ms_avg=1\n"


class FakeDevice:
    """headless writes its picture and ends with `code`."""
    def __init__(self, code=0, log=LOG.format("llvmpipe (LLVM 21.1.8, 256 bits)")):
        self.code, self.log = code, log

    def run(self, program, args, push=(), pull=(), env=(), timeout=0):
        self.args = args
        Path(pull[0]).write_bytes(b"png")
        return self.code, self.log


class RenderTest(unittest.TestCase):
    def render(self, backend="vulkan", **more):
        with tempfile.TemporaryDirectory() as tmp:
            self.runner = ag.OnDevice(FakeDevice(**more), Path(tmp), Path(tmp), ag.BACKENDS[backend])
            return self.runner.render_case(Path(tmp) / "headless", case("a", backend.partition("-")[0], width=8, height=8, ref="a.png"),
                                           Path(tmp) / "a.png").failure

    def test_opengl_es_runs_in_its_version_with_debug_output(self):
        log = "[info] gles: OpenGL ES {2}, {0}, debug output {1} (context: x)\n[info] backend gles: {0}\n"
        adapter = "ANGLE (Mesa, Vulkan 1.3.0 (llvmpipe (LLVM 21.1.8 256 bits)))"
        self.assertIsNone(self.render("gles-es300", log=log.format(adapter, "on", "3.0")))
        args = self.runner.device.args
        self.assertEqual(args[args.index("--gles-version") + 1], "300")
        self.assertIsNone(self.render("gles-es320", log=log.format(adapter, "on", "3.2")))
        self.assertIn("OpenGL ES 3.2", self.render("gles-es320", log=log.format(adapter, "on", "3.0")))
        self.assertIn("debug output", self.render("gles-es300", log=log.format(adapter, "not available, glGetError only", "3.0")))
        self.assertIn("Adreno", self.render("gles-es300", log=log.format("Adreno (TM) 740", "on", "3.0")))

    def test_the_mean_flip_without_one_step_differences(self):
        class Golden(FakeDevice):
            def run(self, program, args, push=(), pull=(), env=(), timeout=0):
                self.pushed = push
                cases = json.loads(Path(args[args.index("--manifest") + 1]).read_text(encoding="utf-8"))["cases"]
                self.images = {c["name"]: (Path(c["test"]).read_bytes(), c["ref"]) for c in cases}
                Path(pull[0]).write_text(json.dumps({"cases": [{"name": c["name"], "flipMean": 0.5} for c in cases]}), encoding="utf-8")
                return 1, ""
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            grey = lambda *v: run_golden.encode_png(len(v), 1, b"".join(bytes([x, x, x]) for x in v), 3)  # noqa: E731
            (tmp / "a.png").write_bytes(grey(10, 20))
            (tmp / "r.png").write_bytes(grey(11, 30))
            over = {"status": "FAIL", "reason": "over-threshold", "flipMean": 0.1}
            cases = [{"name": "a", "test": "a.png", "ref": str(tmp / "r.png"), **over}, {"name": "listed", **over},
                     {"name": "b", "status": "PASS"}, {"name": "c", "status": "FAIL", "reason": "headless-failed"}]
            device = Golden()
            ag.OnDevice(device, tmp, tmp, ag.BACKENDS["gles-es300"]).without_one_step(
                {"cases": cases}, {"listed": {"cause": "c", "maxFlip": 1}}, tmp)
            self.assertEqual(list(device.images), ["a"])
            self.assertEqual(run_golden.decode_png(device.images["a"][0]), run_golden.decode_png(grey(11, 20)))
            self.assertEqual(len(device.pushed), 2)  # the manifest and the image
        self.assertEqual([c.get("flipWithoutOneStep") for c in cases], [0.5, None, None, None])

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
            self.assertEqual(ag.verdict(result, known, "emulator.json")[0], {"FAIL": 1})
            self.assertEqual(len(ag.verdict(result, known, "emulator.json")[1]), 1)

    def test_a_phase_that_ran_without_one_adapter_fails(self):
        self.assertEqual(ag.adapter_problems({"llvmpipe (LLVM 21.1.8, 256 bits)"}), [])
        self.assertEqual(len(ag.adapter_problems(set())), 1)
        self.assertEqual(len(ag.adapter_problems({"llvmpipe (a)", "llvmpipe (b)"})), 1)


if __name__ == "__main__":
    unittest.main()
