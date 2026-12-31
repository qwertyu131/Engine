"""Tests of the iOS build (plan F13 Task 10): the presets, the Info.plist of apps/ios_smoke and scripts/ci/ios_app.py, which
checks a built app and runs it in simulators (Apple's tools faked).

Run: python -m unittest tests/unit/scripts/test_ios_app.py
The real tools run in the job `ios` of .github/workflows/metal.yml.
"""
from __future__ import annotations

import importlib.util
import io
import json
import plistlib
import re
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
APP = REPO / "apps" / "ios_smoke"
MIN_OS = "16.3"
ALL_FOUR = {"UIInterfaceOrientationPortrait", "UIInterfaceOrientationPortraitUpsideDown",
            "UIInterfaceOrientationLandscapeLeft", "UIInterfaceOrientationLandscapeRight"}


def _load():
    spec = importlib.util.spec_from_file_location("ios_app", REPO / "scripts" / "ci" / "ios_app.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["ios_app"] = mod
    spec.loader.exec_module(mod)
    return mod


def template() -> dict:
    """Info.plist.in with the values that CMake puts in."""
    text = re.sub(r"\$\{(\w+)\}|\$\((\w+)\)", lambda m: m.group(1) or m.group(2), (APP / "Info.plist.in").read_text(encoding="utf-8"))
    return plistlib.loads(text.encode())


class Presets(unittest.TestCase):
    def setUp(self):
        self.presets = json.loads((REPO / "CMakePresets.json").read_text(encoding="utf-8"))

    def test_device_and_simulator(self):
        configure = {p["name"]: p for p in self.presets["configurePresets"]}
        for name, sdk in (("ios-device", "iphoneos"), ("ios-simulator", "iphonesimulator")):
            with self.subTest(name):
                preset = configure[name]
                values = {**configure["ios"]["cacheVariables"], **preset["cacheVariables"]}
                self.assertEqual(preset["inherits"], "ios")
                self.assertEqual(configure["ios"]["generator"], "Xcode")
                self.assertEqual(values["CMAKE_SYSTEM_NAME"], "iOS")
                self.assertEqual(values["CMAKE_OSX_SYSROOT"], sdk)
                self.assertEqual(values["CMAKE_OSX_ARCHITECTURES"], "arm64")
                self.assertEqual(values["CMAKE_OSX_DEPLOYMENT_TARGET"], MIN_OS)
                self.assertEqual(values["ENG_AUDIO"], "ON")  # plan F17 Task 12
                self.assertIn(name, [p["configurePreset"] for p in self.presets["buildPresets"]])


class InfoPlist(unittest.TestCase):
    def test_every_orientation_and_every_window_size_on_ipad(self):
        plist = template()
        self.assertEqual(set(plist["UISupportedInterfaceOrientations~ipad"]), ALL_FOUR)
        self.assertNotIn("UIRequiresFullScreen", plist)  # it would turn Split View and Stage Manager off
        self.assertIn("UILaunchScreen", plist)  # without it the system runs the app letterboxed in an old screen size
        self.assertIn("UIApplicationSceneManifest", plist)

    def test_iphone_rotates_too(self):
        self.assertLessEqual({"UIInterfaceOrientationPortrait", "UIInterfaceOrientationLandscapeLeft",
                              "UIInterfaceOrientationLandscapeRight"}, set(template()["UISupportedInterfaceOrientations"]))

    def test_says_why_a_program_with_the_audio_library_wants_the_microphone(self):  # plan F17 Task 12
        self.assertIn("microphone", template()["NSMicrophoneUsageDescription"])

    def test_both_device_families(self):
        self.assertRegex((APP / "CMakeLists.txt").read_text(encoding="utf-8"),
                         r'XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY\s+"1,2"')


class FakeTools:
    """xcrun: lipo and vtool of one binary, and simctl with two shut down devices of the newest iOS and one that is in use."""

    def __init__(self, platform="IOS", minos=MIN_OS, archs="arm64", output="", hang=False, boot=0):
        self.platform, self.minos, self.archs, self.output, self.hang, self.boot = platform, minos, archs, output, hang, boot
        self.calls: list[list[str]] = []
        self.env: dict[str, str] = {}
        self.on_launch = None

    def __call__(self, cmd, timeout, env=None):
        assert cmd[0] == "xcrun"
        self.calls.append(cmd[1:])
        if cmd[1] == "lipo":
            return 0, f"Non-fat file: {cmd[-1]} is architecture: {self.archs}\n"
        if cmd[1] == "vtool":
            return 0, (f"{cmd[-1]}:\nLoad command 10\n      cmd LC_BUILD_VERSION\n  cmdsize 32\n platform {self.platform}\n"
                       f"    minos {self.minos}\n      sdk 18.5\n   ntools 1\n")
        verb = cmd[2]
        if verb == "list":
            def device(name, udid, state="Shutdown"):
                return {"name": name, "udid": udid, "state": state, "isAvailable": True}
            return 0, "log line of a cold start\n" + json.dumps({"devices": {
                "com.apple.CoreSimulator.SimRuntime.iOS-9-3": [device("iPhone 5", "OLD")],
                "com.apple.CoreSimulator.SimRuntime.iOS-26-2": [
                    device("iPhone 17", "BUSY", "Booted"), device("iPhone 17 Pro", "PHONE"), device("iPad Air", "PAD")],
                "com.apple.CoreSimulator.SimRuntime.tvOS-26-2": [device("Apple TV", "TV")]}})
        if verb == "bootstatus":
            return self.boot, ""
        if verb == "launch":
            self.env = env or {}
            if self.on_launch:
                self.on_launch()
            output = self.output if isinstance(self.output, str) else self.output.pop(0)
            return (None if self.hang else 0), output
        return 0, ""

    def verbs(self):
        return [c[1:3] for c in self.calls if c[0] == "simctl"]


class IosApp(unittest.TestCase):
    def setUp(self):
        self.ios = _load()
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.ios.REPORTS, self.ios.REPORT_SECONDS = Path(tmp.name) / "reports", 0
        self.app = Path(tmp.name) / "ios_smoke.app"
        self.app.mkdir()
        self.plist = template() | {"CFBundleExecutable": "ios_smoke", "CFBundleIdentifier": "org.example.smoke",
                                   "UIDeviceFamily": [1, 2], "MinimumOSVersion": MIN_OS}
        for name in ("ios_smoke", "msl.shaderpack", "scene.glb"):
            (self.app / name).write_bytes(b"x")

    def run_main(self, tools, *args):
        (self.app / "Info.plist").write_bytes(plistlib.dumps(self.plist, fmt=plistlib.FMT_BINARY))
        self.ios.run = tools
        out = io.StringIO()
        with redirect_stdout(out), redirect_stderr(out):
            code = self.ios.main([args[0], str(self.app), *args[1:]])
        return code, out.getvalue()

    def check(self, tools=None, platform="IOS"):
        return self.run_main(tools or FakeTools(), "check", "--platform", platform, "--min-os", MIN_OS)

    def test_check_passes(self):
        code, out = self.check()
        self.assertEqual((code, out.count("COMPILED")), (0, 1), out)
        self.assertIn("platform IOS", out)
        self.assertIn("minos 16.3", out)
        self.assertIn("UIDeviceFamily [1, 2]", out)

    def test_check_finds_a_wrong_binary(self):
        for tools, word in ((FakeTools(platform="IOSSIMULATOR"), "platform"), (FakeTools(minos="18.5"), "minos"),
                            (FakeTools(archs="x86_64"), "architecture")):
            with self.subTest(word):
                code, out = self.check(tools)
                self.assertEqual(code, 1)
                self.assertRegex(out, f"FAIL.*{word}")

    def test_check_finds_a_wrong_plist(self):
        for key, value in (("UIDeviceFamily", [1]), ("MinimumOSVersion", "18.5"), ("UIRequiresFullScreen", True),
                           ("UISupportedInterfaceOrientations~ipad", ["UIInterfaceOrientationPortrait"]),
                           ("NSMicrophoneUsageDescription", "")):
            with self.subTest(key):
                good, self.plist = self.plist, self.plist | {key: value}
                code, out = self.check()
                self.plist = good
                self.assertEqual(code, 1)
                self.assertRegex(out, f"FAIL.*{re.escape(key)}")

    def test_check_finds_a_missing_resource(self):
        (self.app / "msl.shaderpack").unlink()
        code, out = self.check()
        self.assertEqual(code, 1)
        self.assertRegex(out, "FAIL.*msl.shaderpack")

    PASS = ("ios_smoke: audio 0.11.0 state=Running\n"
            "ios_smoke: size 402x874 pixel=(1,2,3)\n"
            "ios_smoke: PASS adapter='Apple iOS simulator GPU' pixel=(1,2,3)\n")

    def simulate(self, tools):
        return self.run_main(tools, "simulate", "--family", "iPhone", "--family", "iPad")

    def test_simulate_runs_on_both_and_stops_only_its_own_devices(self):
        tools = FakeTools(output=self.PASS)
        code, out = self.simulate(tools)
        self.assertEqual(code, 0, out)
        verbs = tools.verbs()
        for udid in ("PHONE", "PAD"):
            self.assertLess(verbs.index(["bootstatus", udid]), verbs.index(["shutdown", udid]))
            self.assertIn(["install", udid], verbs)
        self.assertEqual([v for v in verbs if v[1] in ("BUSY", "OLD", "TV", "all")], [])
        self.assertEqual(tools.env["SIMCTL_CHILD_MTL_DEBUG_LAYER"], "1")
        self.assertIn("PASS (simulator, CI) iPhone 17 Pro", out)
        self.assertIn("PASS (simulator, CI) iPad Air", out)

    def test_simulate_needs_the_pass_line(self):
        for output in ("", "ios_smoke: FAIL metal: no Metal device\n", "x ios_smoke: PASS\n",
                       self.PASS + "ios_smoke: FAIL later\n",
                       self.PASS.replace("ios_smoke: audio ", "ios_smoke: ")):  # built without the audio library
            with self.subTest(output):
                tools = FakeTools(output=output)
                code, out = self.simulate(tools)
                self.assertEqual(code, 1)
                self.assertIn("FAIL iPhone 17 Pro", out)
                self.assertIn(["shutdown", "PHONE"], tools.verbs())
                self.assertIn("PAD", [v[1] for v in tools.verbs()])  # the second device runs all the same

    def test_simulate_reports_a_hang_with_the_output_so_far(self):
        tools = FakeTools(output="ios_smoke: size 402x874\n", hang=True)
        code, out = self.simulate(tools)
        self.assertEqual(code, 1)
        self.assertRegex(out, "no end after")
        self.assertIn("size 402x874", out)
        self.assertIn(["shutdown", "PHONE"], tools.verbs())

    def test_a_second_run_that_passes_is_flaky_and_not_a_pass(self):
        tools = FakeTools(output=["ios_smoke: adapter\n", self.PASS, self.PASS])  # iPhone, iPhone again, iPad
        code, out = self.simulate(tools)
        self.assertEqual(code, 1)
        self.assertIn("FLAKY iPhone 17 Pro", out)
        self.assertNotIn("PASS (simulator, CI) iPhone", out)
        self.assertIn("PASS (simulator, CI) iPad Air", out)

    def test_a_crash_report_is_in_the_result(self):
        self.ios.REPORTS.mkdir()
        report = {"exception": {"type": "EXC_BAD_ACCESS", "signal": "SIGSEGV"}, "termination": {"indicator": "Segmentation fault: 11"},
                  "usedImages": [{"name": "ios_smoke"}],
                  "threads": [{"frames": []}, {"triggered": True, "frames": [{"imageIndex": 0, "symbol": "tick", "imageOffset": 7}]}]}
        (self.ios.REPORTS / "ios_smoke-0.ips").write_text("a report from before", encoding="utf-8")
        (self.ios.REPORTS / "other-1.ips").write_text("{}", encoding="utf-8")
        tools = FakeTools(output="ios_smoke: adapter\n")
        tools.on_launch = lambda: (self.ios.REPORTS / "ios_smoke-1.ips").write_text(
            '{"app_name":"ios_smoke"}\n' + json.dumps(report), encoding="utf-8")
        code, out = self.simulate(tools)
        self.assertNotIn("a report from before", out)
        self.assertEqual(code, 1)
        self.assertIn("EXC_BAD_ACCESS", out)
        self.assertIn("ios_smoke tick +7", out)

    def test_a_simulator_that_does_not_boot_is_not_run(self):
        tools = FakeTools(output=self.PASS, boot=1)
        code, out = self.simulate(tools)
        self.assertEqual(code, 1)
        self.assertIn("NOT RUN iPhone 17 Pro", out)
        self.assertNotIn("launch", [v[0] for v in tools.verbs()])
        self.assertIn(["shutdown", "PHONE"], tools.verbs())


if __name__ == "__main__":
    unittest.main()
