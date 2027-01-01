"""tests/tools/android_probe/check.py, scripts/ci/android_sdk_licences.py with android_sdk_pins.json and scripts/ci/android_smoke.py
(plan F11 Task 2). No device, no network."""
import hashlib
import importlib.util
import json
import os
import tempfile
import unittest
import zipfile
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
<uses-license ref="android-sdk-license"/><channelRef ref="channel-0"/><archives><archive><complete><checksum>aa</checksum>
<url>emulator-linux.zip</url></complete></archive></archives></remotePackage>
<remotePackage path="emulator"><revision><major>38</major></revision><uses-license ref="android-sdk-preview-license"/>
<channelRef ref="channel-2"/></remotePackage>
<remotePackage path="tv"><revision><major>1</major></revision><uses-license ref="android-googletv-license"/></remotePackage></r>"""


class ProbeCheckTest(unittest.TestCase):
    def test_missing_answer(self):
        self.assertEqual(check.missing({"vulkan.device": {}}, ["vulkan.device", "gles"]), ["missing: gles"])

    def test_error_answer(self):
        self.assertEqual(check.missing({"gles": {"error": "no ES 3 context"}}, ["gles"]), ["gles: no ES 3 context"])


class LicenceTest(unittest.TestCase):
    def test_only_the_accepted_licence_passes(self):
        known = licences.packages(LIST)
        self.assertEqual(known["emulator"], ("android-sdk-license", "37.3", ("aa",)))  # the release that sdkmanager installs
        self.assertEqual(licences.problems(["emulator"], known), [])
        self.assertIn("android-googletv-license", licences.problems(["tv"], known)[0])
        self.assertIn("not in the package lists", licences.problems(["preview"], known)[0])


class PinTest(unittest.TestCase):
    """Emulator and system images are the ones that the results in the repository come from."""
    PIN = {"img": {"revision": "2", "sha1": "aa"}, "emulator": {"revision": "37.3", "archive": "e.zip", "sha256": "bb"}}

    def sdk(self, tmp, **revisions):
        for name, revision in revisions.items():
            (Path(tmp) / name).mkdir()
            (Path(tmp) / name / "source.properties").write_text(f"Pkg.UserSrc=false\nPkg.Revision={revision}\n")
        return Path(tmp)

    def test_the_installed_revision(self):
        with tempfile.TemporaryDirectory() as tmp:
            sdk = self.sdk(tmp, img="2", emulator="38.1.0")
            self.assertEqual(licences.revision_problems(["img"], self.PIN, sdk), [])
            found = licences.revision_problems(["img", "emulator", "other"], self.PIN, sdk)
        self.assertEqual(len(found), 2)
        self.assertIn("emulator: revision 38.1.0 is installed, android_sdk_pins.json has 37.3", found[0])
        self.assertIn("other: not in android_sdk_pins.json", found[1])

    def test_an_image_that_google_replaced_stops_before_the_download(self):
        def known(revision, sha1):
            return {"img": licences.Package(licences.ACCEPTED, revision, (sha1,)), "emulator": licences.Package(licences.ACCEPTED, "99", ("x",))}
        self.assertEqual(licences.pin_problems(["img", "emulator"], self.PIN, known("2", "aa")), [])  # the emulator: from its archive
        self.assertIn("revision 3", licences.pin_problems(["img"], self.PIN, known("3", "aa"))[0])
        self.assertIn("SHA-1", licences.pin_problems(["img"], self.PIN, known("2", "cc"))[0])

    def test_the_licence_of_the_pinned_emulator(self):
        pin = {"emulator": {"licence": licences.ACCEPTED, "archive": "https://host/repository/emulator-linux.zip"}}
        found = licences.archive_licences(LIST)
        self.assertEqual(found, {"emulator-linux.zip": {licences.ACCEPTED}})
        self.assertEqual(licences.pinned_licences(["emulator"], pin, found), ([], []))
        self.assertEqual(licences.pinned_licences(["tv"], pin, {}), ([], []))  # no archive of its own
        # Any release channel and any path count: the newest stable emulator is another package than the pinned archive.
        other = licences.archive_licences(LIST.replace('"android-sdk-license"/><channelRef ref="channel-0"', '"x-license"/><channelRef ref="channel-3"'))
        self.assertIn("licence 'x-license'", licences.pinned_licences(["emulator"], pin, other)[0][0])
        problems, notes = licences.pinned_licences(["emulator"], pin, {"emulator-linux-2.zip": {licences.ACCEPTED}})
        self.assertEqual(problems, [])
        self.assertIn("emulator-linux.zip is not in Google's list any more", notes[0])
        self.assertIn(licences.ACCEPTED, notes[0])
        pin["emulator"]["licence"] = "y-license"  # a pin under a licence that nobody accepted
        self.assertIn("y-license", licences.pinned_licences(["emulator"], pin, {})[0][0])

    def test_the_pinned_emulator_takes_the_place_of_the_newest_one(self):
        with tempfile.TemporaryDirectory() as tmp:
            sdk = self.sdk(tmp, emulator="38.1.0")
            (sdk / "emulator" / "package.xml").write_text("known")
            (sdk / "emulator" / "new.txt").touch()
            archive = sdk / "e.zip"
            with zipfile.ZipFile(archive, "w") as z:
                info = zipfile.ZipInfo("emulator/emulator")
                info.external_attr = 0o100755 << 16
                z.writestr(info, "program")
                z.writestr("emulator/source.properties", "Pkg.Revision=37.3\n")
                if os.name != "nt":  # a link needs a privilege there
                    link = zipfile.ZipInfo("emulator/link")
                    link.external_attr = 0o120777 << 16
                    z.writestr(link, "emulator")
            pin = {"revision": "37.3", "archive": archive.as_uri(), "sha256": hashlib.sha256(archive.read_bytes()).hexdigest()}
            with self.assertRaisesRegex(OSError, "SHA-256"):
                licences.install_emulator({**pin, "sha256": "00"}, sdk)
            self.assertTrue((sdk / "emulator" / "new.txt").exists())  # nothing changed
            licences.install_emulator(pin, sdk)
            links = sorted(p.name for p in (sdk / "emulator").iterdir() if p.is_symlink())
            self.assertEqual(links, [] if os.name == "nt" else ["link"])
            self.assertEqual(sorted({p.name for p in (sdk / "emulator").iterdir()} - {"link"}), ["emulator", "package.xml", "source.properties"])
            self.assertTrue(os.access(sdk / "emulator" / "emulator", os.X_OK))
            self.assertEqual(licences.revision_problems(["emulator"], {"emulator": pin}, sdk), [])

    def test_the_committed_pins(self):
        pins = licences.load_pins()
        self.assertEqual(set(pins), {"emulator"} | {f"system-images;android-{n};default;x86_64" for n in (29, 35)})
        self.assertRegex(pins["emulator"]["archive"], r"^https://dl\.google\.com/android/repository/emulator-linux_x64-\d+\.zip$")
        self.assertRegex(pins["emulator"]["sha256"], "^[0-9a-f]{64}$")
        self.assertEqual(pins["emulator"]["licence"], licences.ACCEPTED)
        for name, pin in pins.items():
            if name != "emulator":
                self.assertRegex(pin["sha1"], "^[0-9a-f]{40}$")
        spike = (REPO / "docs/spikes/2026-12-f11-emulator.md").read_text(encoding="utf-8")
        self.assertIn(pins["emulator"]["revision"], spike)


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
