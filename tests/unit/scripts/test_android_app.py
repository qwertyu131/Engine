"""scripts/build_apk.py and scripts/ci/android_app.py (plan F11 Task 7). No SDK, no device."""
import argparse
import base64
import contextlib
import io
import re
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
import zlib
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

REPO = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(REPO / "scripts"), str(REPO / "scripts" / "ci")]
import android_app  # noqa: E402
import build_apk  # noqa: E402


def elf(machine, align):
    """The headers of a 64-bit library with one loaded segment."""
    head = b"\x7fELF\x02\x01\x01" + bytes(9) + struct.pack("<HHIQQQIHHH", 3, machine, 1, 0, 64, 0, 0, 64, 56, 1) + bytes(6)
    return head + struct.pack("<IIQQQQQQ", 1, 5, 0, 0, 0, 0, 0, align)


class LibraryTest(unittest.TestCase):
    def check(self, data, abi):
        with tempfile.TemporaryDirectory() as tmp:
            so = Path(tmp) / "lib.so"
            so.write_bytes(data)
            build_apk.check_library(so, abi)

    def test_segments_for_16_kb_pages(self):
        self.check(elf(183, 16384), "arm64-v8a")
        self.check(elf(62, 65536), "x86_64")
        with self.assertRaisesRegex(build_apk.ApkError, "4096"):
            self.check(elf(183, 4096), "arm64-v8a")

    def test_the_abi(self):
        with self.assertRaisesRegex(build_apk.ApkError, "not arm64-v8a"):
            self.check(elf(62, 16384), "arm64-v8a")
        with self.assertRaisesRegex(build_apk.ApkError, "not a 64-bit"):
            self.check(b"\x7fELF\x01\x01" + bytes(60), "arm64-v8a")


class ApkTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        for d in ("sdk/build-tools/35.0.0", "sdk/build-tools/9.0.0", "sdk/build-tools/37.0.0-rc1", "sdk/platforms/android-35",
                  "sdk/platforms/android-CANARY", "ndk/sources/android/native_app_glue", "ndk/toolchains/llvm/prebuilt/x/bin",
                  "shaders", "Box/glTF-Binary", "deps"):
            (self.tmp / d).mkdir(parents=True)
        (self.tmp / "ndk/toolchains/llvm/prebuilt/x/bin/llvm-strip").touch()
        (self.tmp / "ndk/sources/android/native_app_glue/android_native_app_glue.h").write_text("/* glue licence */\nint x;")
        for name in ("spirv", "glsl-es300", "glsl-es320"):
            (self.tmp / f"shaders/{name}.shaderpack").write_bytes(b"pack")
        (self.tmp / "Box/glTF-Binary/Box.glb").write_bytes(b"model")
        (self.tmp / "Box/LICENSE.md").write_text("free")
        (self.tmp / "lib.so").write_bytes(elf(62, 16384))
        self.calls = []

    def run_tool(self, args, **_):
        name = Path(args[0]).name.removesuffix(".bat")  # d8 on Windows
        self.calls.append(name)
        if name == "aapt2" and args[1] == "link":
            with zipfile.ZipFile(args[args.index("-o") + 1], "w") as z:
                for f in Path(args[args.index("-A") + 1]).rglob("*"):
                    if f.is_file():
                        z.write(f, "assets/" + f.relative_to(args[args.index("-A") + 1]).as_posix())
        elif name == "llvm-strip" or (name == "zipalign" and args[1] != "-c"):
            Path(args[-1 if name == "zipalign" else 3]).write_bytes(Path(args[-2 if name == "zipalign" else 4]).read_bytes())
        elif name == "apksigner" and args[1] == "sign":
            Path(args[args.index("--out") + 1]).write_bytes(Path(args[-1]).read_bytes())
        elif name == "javac":
            self.assertTrue(args[-1].endswith("EngineActivity.java"))
            (Path(args[args.index("-d") + 1]) / "A.class").write_bytes(b"class")
        elif name == "d8":
            self.assertTrue(args[-1].endswith("A.class"))
            (Path(args[args.index("--output") + 1]) / "classes.dex").write_bytes(b"dex")
        elif name == "keytool":
            Path(args[args.index("-keystore") + 1]).write_bytes(b"key")
        return subprocess.CompletedProcess(args, 0, "package: name='eng.viewer'\n", "")

    def options(self, **more):
        t = self.tmp
        return argparse.Namespace(**{"lib": [f"x86_64={t / 'lib.so'}"], "shaders": t / "shaders", "model": t / "Box/glTF-Binary/Box.glb",
                                     "deps": t / "deps", "ndk": t / "ndk", "sdk": t / "sdk", "work": t / "work", "out": t / "out/a.apk",
                                     "debuggable": False, **more})

    def build(self, **more):
        real, build_apk.notices = build_apk.notices, lambda deps, ndk: {"lib.txt": "MIT"}
        try:
            return build_apk.build(self.options(**more), self.run_tool)
        finally:
            build_apk.notices = real

    def test_what_is_in_the_apk(self):
        self.build()
        with zipfile.ZipFile(self.tmp / "out/a.apk") as z:
            names = set(z.namelist())
            files = z.read("assets/files.txt").decode().splitlines()
            library = z.getinfo("lib/x86_64/lib.so")
        self.assertEqual(library.compress_type, zipfile.ZIP_STORED)
        self.assertEqual(files[1:], ["Config/DefaultEngine.ini", "Config/DefaultScalability.ini", "models/Box.glb",
                                     "shaders/glsl-es300.shaderpack", "shaders/glsl-es320.shaderpack", "shaders/spirv.shaderpack"])
        self.assertLessEqual({"assets/" + f for f in files[1:]} | {"assets/licenses/lib.txt", "assets/licenses/model-Box.md", "classes.dex"}, names)
        self.assertEqual(self.calls, ["aapt2", "javac", "d8", "llvm-strip", "zipalign", "keytool", "apksigner", "apksigner", "zipalign", "aapt2"])

    def test_the_key_stays_and_the_first_line_names_the_content(self):
        def first_line():
            with zipfile.ZipFile(self.tmp / "out/a.apk") as z:
                return z.read("assets/files.txt").splitlines()[0]
        self.build()
        one = first_line()
        self.build()
        self.assertEqual(first_line(), one)
        self.assertEqual(self.calls.count("keytool"), 1)
        (self.tmp / "shaders/spirv.shaderpack").write_bytes(b"other")
        self.build()
        self.assertNotEqual(first_line(), one)

    def test_errors(self):
        with self.assertRaisesRegex(build_apk.ApkError, "--lib mips"):
            self.build(lib=["mips=x"])
        good = (self.tmp / "lib.so").read_bytes()
        (self.tmp / "lib.so").write_bytes(elf(62, 4096))
        with self.assertRaisesRegex(build_apk.ApkError, "16 KB"):
            self.build()
        (self.tmp / "lib.so").write_bytes(good)
        (self.tmp / "shaders/glsl-es300.shaderpack").unlink()
        with self.assertRaisesRegex(build_apk.ApkError, "glsl-es300.shaderpack"):
            self.build()

    def test_newest_takes_released_versions_only(self):
        self.assertEqual(build_apk.newest(self.tmp / "sdk/build-tools", r"(\d+\.\d+\.\d+)").name, "35.0.0")
        self.assertEqual(build_apk.newest(self.tmp / "sdk/platforms", r"android-(\d+(?:\.\d+)?)").name, "android-35")

    def test_a_missing_licence_text_is_an_error(self):
        with self.assertRaisesRegex(build_apk.ApkError, "no licence text"):
            build_apk.notices(self.tmp / "deps", self.tmp / "ndk")


def picture(w, h, colour):
    return w, h, b"".join(bytes(colour(x, y)) + b"\xff" for y in range(h) for x in range(w))


class PictureTest(unittest.TestCase):
    def test_screencap(self):
        for head in (struct.pack("<III", 2, 1, 1), struct.pack("<IIII", 2, 1, 1, 0)):
            self.assertEqual(android_app.parse_screencap(head + b"abcdefgh"), (2, 1, b"abcdefgh"))
        with self.assertRaises(android_app.Failed):
            android_app.parse_screencap(struct.pack("<III", 2, 1, 4) + b"abcd")

    def test_png(self):
        data = android_app.png(picture(3, 2, lambda x, y: (x, y, 7)))
        at = data.index(b"IDAT")
        size, = struct.unpack(">I", data[at - 4:at])
        self.assertEqual(zlib.decompress(data[at + 4:at + 4 + size]), bytes([0, 0, 0, 7, 1, 0, 7, 2, 0, 7, 0, 0, 1, 7, 1, 1, 7, 2, 1, 7]))

    def test_smaller(self):
        self.assertEqual(android_app.smaller(picture(8, 4, lambda x, y: (x, y, 0)), 4),
                         (4, 2, bytes([0, 0, 0, 255, 2, 0, 0, 255, 4, 0, 0, 255, 6, 0, 0, 255,
                                       0, 2, 0, 255, 2, 2, 0, 255, 4, 2, 0, 255, 6, 2, 0, 255])))

    def test_only_the_middle_counts(self):
        plain = picture(64, 64, lambda x, y: (9, 9, 9))
        corner = picture(64, 64, lambda x, y: (200, 9, 9) if y < 8 else (9, 9, 9))  # the clock of the status bar
        model = picture(64, 64, lambda x, y: (x * 4, y * 4, 9))
        self.assertEqual(android_app.difference(plain, corner), 0)
        self.assertGreater(android_app.difference(plain, model), 2)
        self.assertEqual(android_app.difference(plain, picture(32, 64, lambda x, y: (9, 9, 9))), 255)
        self.assertFalse(android_app.shows_model(corner))
        self.assertTrue(android_app.shows_model(model))


    def test_a_part_of_a_picture(self):
        whole = picture(6, 4, lambda x, y: (x, y, 0))
        self.assertEqual(android_app.crop(whole, 2, 1, 4, 3), (2, 2, bytes([2, 1, 0, 255, 3, 1, 0, 255, 2, 2, 0, 255, 3, 2, 0, 255])))
        half = picture(64, 64, lambda x, y: (99 if x < 32 else 9, 9, 9))
        self.assertAlmostEqual(android_app.changed(half, picture(64, 64, lambda x, y: (9, 14, 9))), 0.5)
        self.assertEqual(android_app.changed(half, half), 0)


class StartTest(unittest.TestCase):
    VULKAN = """viewer: window 320x640, vulkan, llvmpipe
viewer: first start: scalability Medium
"""
    GLES = """[info] gles: OpenGL ES 3.0, SwiftShader, debug output on (context: x)
viewer: window 320x640, gles, SwiftShader
viewer: backend: gles is used. vulkan: left out by the option gles
viewer: first start: scalability Low
"""

    def test_what_the_log_of_a_start_has_to_say(self):
        problems = android_app.start_problems
        self.assertEqual(problems(self.VULKAN, []), [])
        self.assertEqual(problems(self.GLES, ["gles"]), [])
        self.assertEqual(problems(self.GLES, ["validation", "gles"]), [])
        self.assertIn("Medium", problems(self.GLES.replace("OpenGL ES 3.0", "OpenGL ES 3.2"), ["gles"])[0])
        self.assertIn("Medium", problems(self.VULKAN.replace("Medium", "Low"), [])[0])
        self.assertIn("validation layer", problems(self.VULKAN, ["validation"])[0])
        self.assertIn("Vulkan 1.1", problems(self.VULKAN, ["vulkan11"])[0])
        self.assertIn("vulkan", problems(self.GLES, [])[0])
        self.assertIn("gles", problems(self.VULKAN, ["gles"])[0])
        self.assertIn("the reason", problems(self.GLES.replace("viewer: backend", "x"), ["gles"])[0])
        self.assertIn("debug output", problems(self.GLES.replace("output on", "output off"), ["validation", "gles"])[0])


class PanelTest(unittest.TestCase):
    LOG = """I/engine  ( 1): viewer: panel closed, image 320x640 of 320x640
I/engine  ( 1): viewer: targets 1
I/engine  ( 1): viewer: target 12 300 90 48 section
I/engine  ( 1): viewer: panel below, image 320x288 of 320x640
I/engine  ( 1): viewer: panel section Asset
I/engine  ( 1): viewer: targets 2
I/engine  ( 1): viewer: target 12 296 296 48 section
I/engine  ( 1): viewer: target 12 350 56 48 Auto detect
I/engine  ( 1): viewer: targets 3
I/engine  ( 1): viewer: target 12 296 296 48 section
"""

    def test_the_log(self):
        self.assertEqual(android_app.panel_layout(self.LOG), ("below", 320, 288, 320, 640))
        # The last list is not complete yet.
        self.assertEqual(android_app.panel_targets(self.LOG), {"section": (12, 296, 296, 48), "Auto detect": (12, 350, 56, 48)})
        self.assertEqual(android_app.panel_targets(""), {})
        with self.assertRaises(android_app.Failed):
            android_app.panel_layout("viewer: panel section Asset")

    def test_what_is_wrong(self):
        good = {"section": (12, 296, 296, 48)}
        self.assertEqual(android_app.panel_problems(("below", 320, 288, 320, 640), good, 160), [])
        self.assertEqual(android_app.panel_problems(("beside", 720, 1920, 1200, 1920), {"a": (740, 90, 400, 72)}, 240), [])
        for layout, targets, dpi, words in (
                (("below", 1200, 800, 1200, 1920), {"a": (0, 900, 80, 80)}, 240, "is below in a window of 800 dp"),
                (("beside", 1200, 1920, 1200, 1920), {"a": (1200, 0, 0, 80)}, 240, "leaves no room"),
                (("below", 320, 288, 320, 640), {}, 160, "nothing to tap"),
                (("below", 320, 288, 320, 640), {"a": (0, 300, 100, 40)}, 160, "a: 100x40 pixels, 48 dp are 48"),
                (("below", 320, 288, 320, 640), {"a": (0, 200, 100, 48)}, 160, "not in the panel")):
            self.assertIn(words, "; ".join(android_app.panel_problems(layout, targets, dpi)))

    def test_how_far_the_panel_must_scroll(self):
        layout = ("below", 320, 288, 320, 640)  # the bar of the system begins at 592
        targets = {"section": (12, 296, 296, 48), "seen": (12, 544, 296, 48), "below": (12, 700, 296, 48), "above": (12, 300, 296, 48)}
        for name, way in (("section", 0), ("seen", 0), ("below", 156), ("above", -44)):
            self.assertEqual(android_app.hidden_by(layout, targets, name, 160), way, name)
        opened = {"Asset": (12, 60, 296, 48), "Audio": (12, 588, 296, 48)}  # the open list of the sections has no "section"
        for name in opened:
            self.assertEqual(android_app.hidden_by(layout, opened, name, 160), 0, name)


class AudioTest(unittest.TestCase):
    """Plan F17 Task 14."""
    LOG = """viewer: microphone refused: microphone: permission was not asked; call requestMicrophone() first
viewer: audio error: microphone: access denied by the system
viewer: microphone refused: microphone: access denied by the system
"""
    PERMISSION = ["android.permission.RECORD_AUDIO"]

    def test_the_manifest_has_one_permission(self):
        text = (REPO / "apps/android/AndroidManifest.xml").read_text(encoding="utf-8")
        self.assertEqual(re.findall(r'<uses-permission android:name="([^"]+)"', text), self.PERMISSION)
        self.assertRegex(text, r'android.hardware.microphone" android:required="false"')

    def test_the_permissions_that_the_system_lists(self):
        for after in ("    install permissions:\n      android.permission.INTERNET: granted=true\n",
                      "    User 0: ceDataInode=1 installed=true\n      runtime permissions:\n"
                      "        android.permission.RECORD_AUDIO: granted=false, flags=[ USER_SET ]\n", ""):
            dump = "    flags=[ HAS_CODE ]\n    requested permissions:\n      android.permission.RECORD_AUDIO\n" + after
            self.assertEqual(android_app.requested_permissions(dump), self.PERMISSION)
        self.assertEqual(android_app.requested_permissions("    flags=[ HAS_CODE ]\n"), [])

    def test_the_microphone_stayed_closed(self):
        self.assertEqual(android_app.audio_problems(self.LOG, self.PERMISSION, "No operations.\nDefault mode: allow"), [])
        self.assertEqual(android_app.audio_problems(self.LOG, self.PERMISSION, "RECORD_AUDIO: ignore"), [])
        for log, asked, used, words in (
                (self.LOG, [], "", "asks for []"),
                (self.LOG, self.PERMISSION, "RECORD_AUDIO: ignore; rejectTime=+5s ago", "tried to open"),
                (self.LOG, self.PERMISSION, "RECORD_AUDIO: allow; time=+5s ago; duration=+2s", "tried to open"),
                (self.LOG + "viewer: microphone OPEN\n", self.PERMISSION, "", "was open"),
                ("", self.PERMISSION, "", "permission was not asked")):
            self.assertIn(words, "; ".join(android_app.audio_problems(log, asked, used)))


class TabletTest(unittest.TestCase):
    class Device(android_app.Phone):
        """A phone of 320 x 640 whose app writes its line about a new size only some looks into the log later."""
        def __init__(self, out):
            self.out, self.pictures, self.sdk, self.size, self.at, self.late = out, 0, 35, (320, 640), {}, []
            self.lines = ["viewer: first frame presented", "viewer: panel closed, image 320x640 of 320x640"]

        def log(self):
            self.late = [(n - 1, line) for n, line in self.late]
            self.lines += [line for n, line in self.late if n <= 0]
            self.late = [(n, line) for n, line in self.late if n > 0]
            return "\n".join(self.lines)

        def become(self, *size):
            if size != self.size:
                self.size = size
                self.late.append((20, "viewer: panel closed, image {0}x{1} of {0}x{1}".format(*size)))

        def sh(self, command, **_):
            if "wm size reset" in command:
                self.become(320, 640)
            elif size := re.search(r"wm size (\d+)x(\d+)", command):
                self.become(int(size[1]), int(size[2]))
            return "Physical size: 320x640" if command == "wm size" else "7" if command.startswith("pidof") else ""

        def turn(self, rotation):
            if (self.size[0] > self.size[1]) != (rotation % 2 == 1):
                self.become(*self.size[::-1])

        def still(self, name):
            self.at[name] = (self.size, [line for _, line in self.late])
            return picture(*self.size, lambda x, y: (0, 0, 0)) if name.endswith("tablet") else None

        def panel(self, open_it):
            pass

        def section(self, name):
            pass

    def run_check(self):
        small = picture(60, 90, lambda x, y: (x, y, 0))
        with (tempfile.TemporaryDirectory() as tmp, mock.patch.object(android_app.time, "sleep"), contextlib.redirect_stdout(io.StringIO()) as out,
              mock.patch.object(android_app, "picture_with_panel", lambda phone, name: (small, name)),
              mock.patch.dict(android_app.os.environ, {"GITHUB_ACTIONS": "true"})):
            phone = self.Device(Path(tmp))
            text = android_app.check_tablet(phone, SimpleNamespace(out=Path("android-app/gles")))
        return phone, text, out.getvalue()

    def test_the_last_picture_waits_for_the_first_size(self):
        phone, text, _ = self.run_check()
        self.assertIn("no restart", text)
        self.assertEqual(phone.at["after-tablet"], ((320, 640), []))

    def test_both_orientations_can_be_seen_without_a_login(self):
        out = self.run_check()[2]
        for name in ("tablet-upright", "tablet-turned"):
            self.assertIn(f"::notice title=picture gles {name} 1/", out)
        self.assertNotIn("picture tablet-split", out)

    def test_a_picture_in_annotations(self):
        noise = picture(600, 400, lambda x, y: (x * y * 7919 % 251, x * 31 % 256, y * 17 % 256))
        with contextlib.redirect_stdout(io.StringIO()) as out, mock.patch.dict(android_app.os.environ, {"GITHUB_ACTIONS": "true"}):
            android_app.show("a", noise)
        parts = re.findall(r"::notice title=picture a (\d)/(\d) of 600x400::(\S+)", out.getvalue())
        self.assertEqual([p[0] for p in parts], [str(i + 1) for i in range(len(parts))])
        self.assertTrue(1 < len(parts) <= 4 and all(p[1] == str(len(parts)) and len(p[2]) <= 3500 for p in parts))
        data = base64.b64decode("".join(p[2] for p in parts), validate=True)
        self.assertEqual(data[:8], b"\x89PNG\r\n\x1a\n")
        self.assertEqual(data[-8:-4], b"IEND")


class ElementTest(unittest.TestCase):
    XML = ('<hierarchy><node text="" content-desc="Open a .glb file" bounds="[0,0][0,0]" /><node text="OPEN" bounds="[200,30][300,90]" />'
           '<node text="a &amp; b.glb" content-desc="" bounds="[0,100][320,140]" /></hierarchy>')

    def test_the_middle(self):
        self.assertEqual(android_app.element(self.XML, "Open"), (250, 60))
        self.assertEqual(android_app.element(self.XML, "x", "a & b.glb"), (160, 120))
        self.assertIsNone(android_app.element(self.XML, "Open a .glb file"))  # not on the screen
        self.assertIsNone(android_app.element("", "Open"))

    def test_a_button_from_the_log(self):
        log = ("I/engine  ( 9): viewer: button 100 32 88 48 Open\nI/engine  ( 9): viewer: button 188 32 88 48 Panel\n"
               "I/engine  ( 9): viewer: button 300 0 80 60 Open\r\n")
        self.assertEqual(android_app.logged_button(log, "Open"), (340, 30))  # the last place counts
        self.assertEqual(android_app.logged_button(log, "Panel"), (232, 56))
        self.assertIsNone(android_app.logged_button(log, "Close"))

    def test_the_screen_of_a_tablet(self):
        for width in (320, 600, 1080):
            dpi, w, h, part = android_app.tablet_screen(width)
            self.assertEqual((w * 160 // dpi, h * 160 // dpi, part * 160 // dpi), (800, 1280, 533))
            self.assertLessEqual(w, 2 * width)


class FingerTest(unittest.TestCase):
    LISTING = """add device 1: /dev/input/event0
  name:     "Power Button"
  events:
    KEY (0001): 0074
add device 2: /dev/input/event3
  name:     "virtio_input_multi_touch_1"
  events:
    KEY (0001): 014a
    ABS (0003): 002f  : value 0, min 0, max 9, fuzz 0, flat 0, resolution 0
                0035  : value 0, min 0, max 32767, fuzz 0, flat 0, resolution 0
                0036  : value 0, min 0, max 32767, fuzz 0, flat 0, resolution 0
                0039  : value 0, min 0, max 65535, fuzz 0, flat 0, resolution 0
"""

    def test_the_screen(self):
        self.assertEqual(android_app.touch_device(self.LISTING),
                         ("/dev/input/event3", {0x2f: 9, 0x35: 32767, 0x36: 32767, 0x39: 65535}))
        second = self.LISTING[self.LISTING.index("add device 2"):].replace("event3", "event9").replace("touch_1", "touch_11")
        self.assertEqual(android_app.touch_device(second + self.LISTING)[0], "/dev/input/event3")
        with self.assertRaises(android_app.Failed):
            android_app.touch_device("add device 1: /dev/input/event0\n")

    def test_two_fingers(self):
        frames = android_app.finger_frames([[(0, 0), (0.5, 0)], [(1, 1), (1, 0.5)]], {0x35: 100, 0x36: 200})
        events = [[struct.unpack_from("<HHi", f, i + 16) for i in range(0, len(f), 24)] for f in frames]
        self.assertEqual(events, [
            [(3, 0x2f, 0), (3, 0x39, 100), (3, 0x35, 0), (3, 0x36, 0),
             (3, 0x2f, 1), (3, 0x39, 101), (3, 0x35, 100), (3, 0x36, 200), (1, 0x14a, 1), (0, 0, 0)],
            [(3, 0x2f, 0), (3, 0x35, 50), (3, 0x36, 0), (3, 0x2f, 1), (3, 0x35, 100), (3, 0x36, 100), (0, 0, 0)],
            [(3, 0x2f, 0), (3, 0x39, -1), (3, 0x2f, 1), (3, 0x39, -1), (1, 0x14a, 0), (0, 0, 0)]])

    def test_a_double_tap_is_one_command(self):
        phone, lines, pushed = android_app.Phone.__new__(android_app.Phone), [], []
        phone.sh = lambda line, **_: lines.append(line) or self.LISTING
        phone.device = SimpleNamespace(call=lambda *args: pushed.append(Path(args[1]).read_bytes()))
        phone.double_tap(0.5, 0.25)
        self.assertEqual(lines[1].count("cat "), 6)
        tap = android_app.finger_frames([[(0.5, 0.25)] * 2], android_app.touch_device(self.LISTING)[1])
        self.assertEqual(pushed, tap * 2)


if __name__ == "__main__":
    unittest.main()
