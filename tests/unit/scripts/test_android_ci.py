"""tests/tools/android_probe/check.py and scripts/ci/android_sdk_licences.py (plan F11 Task 2). No device, no network."""
import importlib.util
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, REPO / path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


check = load("android_probe_check", "tests/tools/android_probe/check.py")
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


if __name__ == "__main__":
    unittest.main()
