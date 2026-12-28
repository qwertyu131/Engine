import copy
import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

CHECK_PY = Path(__file__).resolve().parents[2] / "tools" / "metal_probe" / "check.py"
_spec = importlib.util.spec_from_file_location("metal_probe_check", CHECK_PY)
mpc = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(mpc)

LAYER = "MTLDebugDevice"


def record(**result):
    return {"exit": 0, "signal": 0, "timedOut": False, "seconds": 0.5, "stderr": "",
            "result": {"deviceClass": LAYER, **result}}


GOOD = {"schema": 1, "checks": {
    "device": record(name="Apple Paravirtual device", families={"Mac2": True, "Apple4": False}),
    "triangle": record(centre=[255, 51, 102, 255], corner=[0, 0, 255, 255]),
    "depth_clear": record(iterations=20, wrongBlit=0, wrongShader=0),
    "sample": record(textures=30, samplers=16, wrong=0),
    "compute": record(values=1024, wrong=0),
}}


def without(name):
    probe = copy.deepcopy(GOOD)
    del probe["checks"][name]
    return probe


def changed(name, **result):
    probe = copy.deepcopy(GOOD)
    probe["checks"][name]["result"].update(result)
    return probe


class MetalProbeCheck(unittest.TestCase):
    def run_cli(self, probe, *args):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "probe.json"
            path.write_text(json.dumps(probe), encoding="utf-8")
            done = subprocess.run([sys.executable, str(CHECK_PY), str(path), *args], capture_output=True, text=True)
            return done.returncode, done.stdout

    def test_all_right_gives_exit_0(self):
        code, out = self.run_cli(GOOD, "--require", "device,triangle,depth_clear,sample,compute")
        self.assertEqual((code, out), (0, "PASS (paravirtual, CI): device, triangle, depth_clear, sample, compute\n"))

    def test_missing_check_gives_exit_1(self):
        code, out = self.run_cli(without("triangle"), "--require", "device,triangle,compute")
        self.assertEqual(code, 1)
        self.assertIn("missing: triangle", out)

    def test_wrong_centre_pixel_gives_exit_1_and_both_values(self):
        code, out = self.run_cli(changed("triangle", centre=[0, 0, 0, 0]), "--require", "device,triangle,compute")
        self.assertEqual(code, 1)
        self.assertIn("triangle: centre is [0, 0, 0, 0], expected [255, 51, 102, 255]", out)

    def test_unknown_required_name_is_a_usage_error(self):
        self.assertEqual(self.run_cli(GOOD, "--require", "tringle")[0], 2)

    def test_wrong_values(self):
        for name, result, text in (
                ("triangle", {"corner": [1, 2, 3, 4]}, "triangle: corner is [1, 2, 3, 4], expected [0, 0, 255, 255]"),
                ("depth_clear", {"wrongBlit": 3}, "depth_clear: wrongBlit is 3, expected 0"),
                ("depth_clear", {"wrongShader": 1}, "depth_clear: wrongShader is 1, expected 0"),
                ("depth_clear", {"iterations": 19}, "depth_clear: iterations is 19, expected 20"),
                ("sample", {"wrong": 120}, "sample: wrong is 120, expected 0"),
                ("compute", {"wrong": None}, "compute: wrong is None, expected 0"),
                ("device", {"families": {"Mac2": False, "Apple4": False}},
                 "device: 'Apple Paravirtual device' has neither family Mac2 nor Apple4")):
            with self.subTest(text):
                self.assertEqual(mpc.problems(changed(name, **result), [name]), [text])

    def test_a_check_without_the_validation_layer_does_not_count(self):
        self.assertEqual(mpc.problems(changed("compute", deviceClass="AGXG13XDevice"), ["compute"]),
                         ["compute: the API validation layer was not active (device class 'AGXG13XDevice')"])

    def test_crash_and_timeout_are_named(self):
        crash = copy.deepcopy(GOOD)
        crash["checks"]["compute"] = {"exit": 0, "signal": 6, "timedOut": False, "stderr": "a\nassertion x"}
        self.assertEqual(mpc.problems(crash, ["compute"]), ["compute: ended by signal 6: assertion x"])
        crash["checks"]["compute"] = {"exit": 0, "signal": 9, "timedOut": True, "stderr": ""}
        self.assertEqual(mpc.problems(crash, ["compute"]), ["compute: timed out"])
        crash["checks"]["compute"] = {"exit": 1, "signal": 0, "timedOut": False, "stderr": "", "result": {"error": "no device"}}
        self.assertEqual(mpc.problems(crash, ["compute"]), ["compute: exit code 1: no device"])

    def test_notices_round_trip(self):
        text = json.dumps({"a": "50% \u00e7\r\n " * 900})
        notices = mpc.notices(text, "probe macos-26")
        self.assertLessEqual(len(notices), 10)
        self.assertTrue(notices[0].startswith(f"::notice title=probe macos-26 1/{len(notices)}::|"))
        self.assertTrue(all("\n" not in line for line in notices))
        messages = [line.split("::", 2)[2].replace("%0D", "\r").replace("%0A", "\n").replace("%25", "%") for line in notices]
        self.assertTrue(all(len(message) <= 3002 for message in messages))
        self.assertEqual(mpc.join_notices(messages), text)

    def test_more_than_ten_notices_are_refused(self):
        with self.assertRaises(ValueError):
            mpc.notices("x" * 30001, "probe")

    def test_gate_variant_needs_one_image_that_is_right_in_all_three_runs(self):
        def runs(*probes):
            return {"runs": [{"image": image, "runId": n, "probe": probe} for n, (image, probe) in enumerate(probes)]}
        bad = changed("sample", wrong=1)
        code, out = self.run_cli(runs(*[("macos-15", bad)] * 3, *[("macos-26", GOOD)] * 3), "--gate")
        self.assertEqual(code, 0)
        self.assertIn("macos-15: C (run 0: sample: wrong is 1, expected 0", out)
        self.assertIn("macos-26: R (3 runs)", out)
        self.assertTrue(out.endswith("gate variant: R\n"))
        self.assertIn("macos-26: C (2 runs, 3 needed)", self.run_cli(runs(*[("macos-26", GOOD)] * 2), "--gate")[1])
        self.assertTrue(self.run_cli(runs(*[("macos-26", GOOD)] * 2, ("macos-26", bad)), "--gate")[1]
                        .endswith("gate variant: C\n"))

    def test_the_committed_results_are_six_runs_of_one_probe_and_give_variant_r(self):
        path = CHECK_PY.parents[3] / "docs" / "spikes" / "f13-metal-runner.json"
        data = json.loads(path.read_text(encoding="utf-8"))
        self.assertEqual(sorted(run["image"] for run in data["runs"]), ["macos-15"] * 3 + ["macos-26"] * 3)
        self.assertEqual(len({run["jobId"] for run in data["runs"]}), 6)
        self.assertEqual(len({run["probe"]["sourceSha256"] for run in data["runs"]}), 1)
        self.assertEqual(mpc.gate(data), ("R", ["macos-15: R (3 runs)", "macos-26: R (3 runs)"]))


if __name__ == "__main__":
    unittest.main()
