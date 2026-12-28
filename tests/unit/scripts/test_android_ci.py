"""tests/tools/android_probe/check.py and scripts/ci/android_sdk_licences.py and scripts/ci/android_smoke.py
(plan F11 Task 2). No device, no network."""
import importlib.util
import json
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, REPO / path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


check = load("android_probe_check", "tests/tools/android_probe/check.py")
smoke = load("android_smoke", "scripts/ci/android_smoke.py")
licences = load("android_sdk_licences", "scripts/ci/android_sdk_licences.py")

LIST = """<r><remotePackage path="emulator"><revision><major>37</major><minor>3</minor></revision>
<uses-license ref="android-sdk-license"/></remotePackage>
<remotePackage path="tv"><revision><major>1</major></revision><uses-license ref="android-googletv-license"/></remotePackage></r>"""


class ProbeCheckTest(unittest.TestCase):
    def test_missing_answer(self):
        self.assertEqual(check.missing({"vulkan.device": {}}, ["vulkan.device", "gles"]), ["missing: gles"])

    def test_error_answer(self):
        self.assertEqual(check.missing({"gles": {"error": "no ES 3 context"}}, ["gles"]), ["gles: no ES 3 context"])


class LicenceTest(unittest.TestCase):
    def test_only_the_accepted_licence_passes(self):
        known = licences.packages(LIST)
        self.assertEqual(known["emulator"], ("android-sdk-license", "37.3"))
        self.assertEqual(licences.problems(["emulator"], known), [])
        self.assertIn("android-googletv-license", licences.problems(["tv"], known)[0])
        self.assertIn("not in the package lists", licences.problems(["preview"], known)[0])


class FakeDevice:
    """headless writes the reference (or another image) as its output; golden answers with `golden`. `old`: Vulkan 1.1's image."""
    def __init__(self, image, golden, log="[info] vulkan: x, render passes), VK_LAYER_KHRONOS_validation\n[info] backend vulkan: x\n",
                 old=None):
        self.image, self.golden, self.log, self.old = image, golden, log, old or image

    def run(self, program, args, push=(), pull=(), env=(), timeout=0):
        if program.name == "headless":
            Path(pull[0]).write_bytes((self.old if "--vulkan-version" in args else self.image).read_bytes())
            return 0, self.log
        Path(pull[1]).write_text(json.dumps({"flipMean": 0.5}), encoding="utf-8")
        return self.golden, ""


class SmokeTest(unittest.TestCase):
    def state(self, name, device):
        phase, case, ref = next(c for c in smoke.select({"f02": [name]}))
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / phase).mkdir()
            return smoke.run_case(device, Path(d), Path(d), Path(d), phase, case, ref)["state"]

    def test_the_cases_exist_and_old_phases_have_the_pins(self):
        cases = smoke.select()
        self.assertEqual(len(cases), 12)
        self.assertIn("r.TAA.Enable=0", next(c for p, c, _ in cases if p == "f03")["cvars"])

    def test_states(self):
        ref = {n: next(r for _, c, r in smoke.select() if c["name"] == n) for n in ("textured-cube.vulkan", "triangle.vulkan")}
        cube, triangle = ref["textured-cube.vulkan"], ref["triangle.vulkan"]
        self.assertEqual(self.state("textured-cube.vulkan", FakeDevice(cube, 0)), "ok")
        self.assertEqual(self.state("textured-cube.vulkan", FakeDevice(cube, 1)), "FAIL")
        self.assertEqual(self.state("textured-cube.vulkan", FakeDevice(cube, 0, "no layer")), "FAIL")
        self.assertEqual(self.state("textured-cube.vulkan", FakeDevice(triangle, 0)), "FAIL")  # the probes see it
        self.assertEqual(self.state("triangle.vulkan", FakeDevice(triangle, 1)), "known")
        self.assertEqual(self.state("triangle.vulkan", FakeDevice(triangle, 0)), "FAIL")  # known, but it passes
        self.assertEqual(self.state("triangle.vulkan", FakeDevice(cube, 1)), "FAIL")

    def test_vulkan_1_1_must_give_the_same_image(self):
        ref = {c["name"]: r for _, c, r in smoke.select({"f02": ["textured-cube.vulkan", "triangle.vulkan"]})}
        cube, triangle = ref["textured-cube.vulkan"], ref["triangle.vulkan"]
        self.assertEqual(self.state("textured-cube.vulkan", FakeDevice(cube, 0, old=triangle)), "FAIL")


if __name__ == "__main__":
    unittest.main()
