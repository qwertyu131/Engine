#!/usr/bin/env python3
"""Installs the viewer's APK on an emulator and uses it as a person would (plan F11 Tasks 7 and 8).

    python3 scripts/ci/android_app.py engine-viewer.apk --out android-app [--model other.glb] [--options "validation vulkan11"] [--quick]

start         the first frame is on the screen: the model in the middle, not one colour
touch         a finger turns the model, two fingers zoom it, a double tap brings the start view back
panel         the button "Panel": the panel lies beside or under the image, every part to tap has 48 dp, a finger sets a slider
audio         the section Audio: the sound system starts, its switches work, the user refuses the microphone and the app goes on; no sound
              outside the app, and no step opens the microphone
open          the button "Open" and the system's file picker: another model, then a broken file, which changes nothing
intent        the same two files from another app (ACTION_VIEW)
home          20 times to the home screen and back: the same process, the window released and made again
rotate        the screen turned and turned back, five times: the picture has the new shape
tablet        a screen of 800 x 1280 dp, upright and turned, with the panel beside the image; then narrower, as in split screen
reopen        a new activity takes the place of the old one in the same process
--quick       only start
--model       the file for `open` and `intent`; without it those checks are left out
Every check prints one line. After each the engine's log must hold no failure and no validation message, and the system no crash.
Pictures go to --out; small copies of them are printed as base64, to be looked at where only the log can be read. On GitHub the two
of the tablet are also annotations ("picture <run> <name> <part>/<parts> of <size>"; the parts joined are the base64 of a PNG), which need no login.
Needs `adb root`: two fingers are written to the touch screen's device. Exit code: 0 all passed, 1 not, 2 usage.
"""
import argparse
import base64
import html
import os
import re
import struct
import sys
import tempfile
import time
import traceback
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import android_run  # noqa: E402

PACKAGE = "eng.viewer"
ACTIVITY = f"{PACKAGE}/{PACKAGE}.EngineActivity"


class Failed(Exception):
    pass


# --- pictures: (width, height, RGBA bytes) ----------------------------------------------------------------------------

def parse_screencap(raw):
    """The output of `screencap` without -p: width, height, format (1 = RGBA8), colour space, pixels."""
    width, height, kind = struct.unpack_from("<III", raw, 0)
    head = len(raw) - width * height * 4
    if kind != 1 or head not in (12, 16):
        raise Failed(f"screencap: format {kind}, {len(raw)} bytes for {width}x{height}")
    return width, height, raw[head:]


def smaller(image, width):
    w, h, px = image
    step = max(1, w // width)
    rows = [b"".join(px[(y * w + x) * 4:(y * w + x) * 4 + 4] for x in range(0, w - step + 1, step)) for y in range(0, h - step + 1, step)]
    return len(rows[0]) // 4, len(rows), b"".join(rows)


def png(image):
    w, h, px = image
    rows = b"".join(b"\0" + b"".join(px[(y * w + x) * 4:(y * w + x) * 4 + 3] for x in range(w)) for y in range(h))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def middle(image, part=0.5):
    """The pixels of the middle `part` of the width and height, every 4th in both directions, as RGB tuples."""
    w, h, px = image
    out = []
    for y in range(int(h * (1 - part) / 2), int(h * (1 + part) / 2), 4):
        for x in range(int(w * (1 - part) / 2), int(w * (1 + part) / 2), 4):
            i = (y * w + x) * 4
            out.append(tuple(px[i:i + 3]))
    return out


def crop(image, x0, y0, x1, y1):
    w, _, px = image
    return x1 - x0, y1 - y0, b"".join(px[(y * w + x0) * 4:(y * w + x1) * 4] for y in range(y0, y1))


def changed(a, b):
    """The share of the pixels of the middles that differ by more than 8 of 255 in a channel."""
    pa, pb = middle(a), middle(b)
    return 1.0 if len(pa) != len(pb) else sum(max(abs(x - y) for x, y in zip(p, q)) > 8 for p, q in zip(pa, pb)) / len(pa)


def difference(a, b):
    """The mean difference of the middles, 0..255."""
    pa, pb = middle(a), middle(b)
    if len(pa) != len(pb):
        return 255.0
    return sum(abs(x - y) for p, q in zip(pa, pb) for x, y in zip(p, q)) / (3 * len(pa))


def shows_model(image):
    """Enough different colours in the middle. An empty scene has one colour, or a smooth background."""
    return len({tuple(c >> 4 for c in p) for p in middle(image)}) >= 12


# --- two fingers ------------------------------------------------------------------------------------------------------

EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
SLOT, TOUCH_MAJOR, POS_X, POS_Y, TRACKING, PRESSURE, BTN_TOUCH = 0x2f, 0x30, 0x35, 0x36, 0x39, 0x3a, 0x14a


def touch_device(listing):
    """(device, {axis: maximum}) of the multi-touch screen in the output of `getevent -p`. The emulator has one for each display it
    can have, in any order: `..._multi_touch_1` is the first display's."""
    found = []
    for block in re.split(r"(?m)^add device ", listing)[1:]:
        device = re.search(r": (/dev/input/event\d+)", block)
        axes = {int(a, 16): int(m) for a, m in re.findall(r"\b([0-9a-f]{4})\s+: value -?\d+, min -?\d+, max (-?\d+)", block)}
        if device and POS_X in axes and POS_Y in axes:
            found.append((not re.search(r'name:\s+"\w*_multi_touch_1"', block), device[1], axes))
    if not found:
        raise Failed("no touch screen in getevent -p")
    return min(found, key=lambda f: f[0])[1:]


def finger_frames(paths, axes):
    """The events of fingers that go down, move along `paths` (lists of (x, y) in 0..1 of the screen, equally long) and go up:
    one bytes object per moment."""
    def event(kind, code, value):
        return struct.pack("<qqHHi", 0, 0, kind, code, value)
    frames = []
    for i in range(len(paths[0])):
        data = b""
        for slot, path in enumerate(paths):
            data += event(EV_ABS, SLOT, slot)
            if i == 0:
                data += event(EV_ABS, TRACKING, 100 + slot)
            data += event(EV_ABS, POS_X, round(path[i][0] * axes[POS_X])) + event(EV_ABS, POS_Y, round(path[i][1] * axes[POS_Y]))
            for axis in (PRESSURE, TOUCH_MAJOR):
                if axis in axes:
                    data += event(EV_ABS, axis, max(1, axes[axis] // 4))
        if i == 0:
            data += event(EV_KEY, BTN_TOUCH, 1)
        frames.append(data + event(EV_SYN, 0, 0))
    up = b"".join(event(EV_ABS, SLOT, slot) + event(EV_ABS, TRACKING, -1) for slot in range(len(paths)))
    frames.append(up + event(EV_KEY, BTN_TOUCH, 0) + event(EV_SYN, 0, 0))
    return frames


# --- the screen's elements --------------------------------------------------------------------------------------------

def element(xml, *texts):
    """The middle of the first element in a `uiautomator dump` whose text or description is one of `texts`, in any case."""
    wanted = {t.lower() for t in texts}
    for node in re.findall(r"<node [^>]*>", xml):
        attributes = {k: html.unescape(v) for k, v in re.findall(r'([\w-]+)="([^"]*)"', node)}
        if {attributes.get("text", "").lower(), attributes.get("content-desc", "").lower()} & wanted:
            box = [int(n) for n in re.findall(r"\d+", attributes.get("bounds", ""))]
            if len(box) == 4 and box[2] > box[0] and box[3] > box[1]:
                return (box[0] + box[2]) // 2, (box[1] + box[3]) // 2
    return None


def logged_button(log, *texts):
    """The middle of the app's button in the last "viewer: button <x> <y> <width> <height> <text>" line with one of `texts`."""
    found = [m for m in re.findall(r"viewer: button (-?\d+) (-?\d+) (\d+) (\d+) (.*)", log) if m[4].strip() in texts]
    if not found:
        return None
    x, y, w, h = (int(n) for n in found[-1][:4])
    return x + w // 2, y + h // 2


def tablet_screen(physical_width):
    """(dpi, width, height, width of a part in split screen): 800 x 1280 dp and 533 dp. Android 10 makes no screen larger than twice the
    real one."""
    return (240, 1200, 1920, 800) if physical_width * 2 >= 1200 else (120, 600, 960, 400)


# --- the panel --------------------------------------------------------------------------------------------------------

def panel_layout(log):
    """(where, image width, image height, window width, window height) of the last "viewer: panel ..." line about the layout."""
    found = re.findall(r"viewer: panel (closed|beside|below), image (\d+)x(\d+) of (\d+)x(\d+)", log)
    if not found:
        raise Failed("the log has no line about the panel")
    return found[-1][0], *(int(n) for n in found[-1][1:])


def panel_targets(log):
    """{name: (x, y, width, height)} of the last complete list of what can be tapped."""
    parts = re.split(r"viewer: targets (\d+)", log)
    for count, text in reversed(list(zip(parts[1::2], parts[2::2]))):
        found = re.findall(r"viewer: target (-?\d+) (-?\d+) (\d+) (\d+) (.*)", text)
        if len(found) >= int(count):
            return {m[4].strip(): tuple(int(n) for n in m[:4]) for m in found[:int(count)]}
    return {}


def hidden_by(layout, targets, name, dpi):
    """The pixels by which the panel must scroll until `name` is in it: more than 0 when it is below, less when it is above, 0 when it can
    be tapped. The section's combo does not scroll, nor does its open list, without "section" in the targets; at the bottom 48 dp are left
    for the bar of the system."""
    if name == "section" or "section" not in targets:
        return 0
    _, y, _, h = targets[name]
    top = targets["section"][1] + targets["section"][3]
    bottom = layout[4] - 48 * dpi // 160
    return max(0, y + h - bottom) + min(0, y - top)


def panel_problems(layout, targets, dpi):
    """What is wrong with the panel at `dpi`: its place, and parts that are too small for a finger or outside of it."""
    where, iw, ih, w, h = layout
    out = []
    if where != ("beside" if w >= 600 * dpi / 160 else "below"):
        out.append(f"the panel is {where} in a window of {w * 160 // dpi} dp")
    if (iw >= w if where == "beside" else ih >= h):
        out.append(f"the image {iw}x{ih} leaves no room in {w}x{h}")
    if not targets:
        out.append("nothing to tap")
    for name, (x, y, tw, th) in targets.items():
        if min(tw, th) < 48 * dpi / 160 - 1:
            out.append(f"{name}: {tw}x{th} pixels, 48 dp are {48 * dpi / 160:.0f}")
        if x + tw > w + 1 or (x < iw if where == "beside" else y < ih):
            out.append(f"{name} at {x},{y} is not in the panel")
    return out


# --- the app ----------------------------------------------------------------------------------------------------------

class Phone:
    def __init__(self, device, out):
        self.device, self.out = device, out
        self.pictures = 0
        self.sdk = int(self.sh("getprop ro.build.version.sdk"))

    def sh(self, command, check=True, timeout=60):
        return self.device.call("shell", command, check=check, timeout=timeout).stdout

    def log(self):
        return self.sh("logcat -d -v brief -s engine:V", timeout=60)

    def pid(self):
        return self.sh(f"pidof {PACKAGE}", check=False).strip()

    def problems(self):
        """What must never be in the logs."""
        log = self.log()
        bad = [line for line in log.splitlines() if "viewer: failed" in line or "[error]" in line or "[fatal]" in line]
        bad += [line for line in log.splitlines() if (m := re.search(r"validation messages: (\d+)", line)) and m[1] != "0"]
        crash = self.sh("logcat -b crash -d -v brief", check=False)
        if PACKAGE in crash or "eng_viewer" in crash:
            bad += crash.splitlines()[-60:]
        return bad

    def wait(self, text, count=1, seconds=60):
        """Until the engine has logged `text` `count` times in all."""
        end = time.monotonic() + seconds
        while True:
            log = self.log()
            if log.count(text) >= count:
                return log
            if bad := self.problems():
                raise Failed(f"waiting for '{text}': " + "\n".join(bad))
            if time.monotonic() > end:
                raise Failed(f"no '{text}' ({count}) after {seconds} s; the log ends with\n" + "\n".join(log.splitlines()[-25:]))
            time.sleep(0.3)

    def start(self):
        return self.sh(f"am start -W -n {ACTIVITY}", timeout=120)

    def picture(self, name):
        with tempfile.TemporaryDirectory() as tmp:
            raw = Path(tmp) / "screen.raw"
            self.sh("screencap /data/local/tmp/screen.raw")
            self.device.call("pull", "/data/local/tmp/screen.raw", str(raw))
            image = parse_screencap(raw.read_bytes())
        self.pictures += 1
        stem = f"{self.pictures:02}-{name}"
        (self.out / f"{stem}.png").write_bytes(png(image))
        print(f"picture {stem} {image[0]}x{image[1]}: {base64.b64encode(png(smaller(image, 160))).decode()}")
        return image

    def still(self, name):
        """A picture after the app has drawn its last frame: two in a row are equal."""
        last = None
        for _ in range(20):
            time.sleep(0.7)
            self.sh("screencap /data/local/tmp/screen.raw")
            now = self.sh("md5sum /data/local/tmp/screen.raw").split()[0]
            if now == last:
                break
            last = now
        return self.picture(name)

    def double_tap(self, x, y):
        """Two taps within 0.2 s, x and y in 0..1 of the screen. Two `input tap` start a program each, which can take longer than the
        time between the taps of a double tap."""
        tap = [[(x, y)] * 2]
        self.fingers(tap, tap)

    def fingers(self, *strokes):
        """Each stroke is the paths of its fingers, as for finger_frames()."""
        listing = self.sh("getevent -p")
        device, axes = touch_device(listing)
        print(f"fingers on {device}, axes {axes}; names: {re.findall(r'name: +(.*)', listing)}")
        with tempfile.TemporaryDirectory() as tmp:
            frames = [f for paths in strokes for f in finger_frames(paths, axes)]
            names = []
            for i, f in enumerate(frames):
                (Path(tmp) / f"touch{i:03}").write_bytes(f)
                names.append(f"/data/local/tmp/touch{i:03}")
                self.device.call("push", str(Path(tmp) / f"touch{i:03}"), names[-1])
        self.sh(" ; ".join(f"cat {n} > {device} ; usleep 30000" for n in names))


    def tap(self, *texts, seconds=30):
        """Taps the element with one of these texts as soon as it is there. Before Android 11 uiautomator sees only the window that
        has the focus, not the app's buttons; those say in the log where they are."""
        windows = "--windows " if self.sdk >= 30 else ""
        end = time.monotonic() + seconds
        while True:
            xml = self.sh(f"rm -f /data/local/tmp/ui.xml; uiautomator dump {windows}/data/local/tmp/ui.xml 2>&1 ; "
                          "cat /data/local/tmp/ui.xml", check=False, timeout=60)
            at, focus = element(xml, *texts), ""
            if not at and self.sdk < 30:
                focus = self.sh("dumpsys window | grep mCurrentFocus", check=False)
                if PACKAGE in focus:
                    at = logged_button(self.log(), *texts)
            if at:
                self.sh(f"input tap {at[0]} {at[1]}")
                return
            if time.monotonic() > end:
                self.picture("no-element")
                raise Failed(f"nothing on the screen says {' or '.join(texts)}: " + ", ".join(
                    t for t in re.findall(r'(?:text|content-desc)="([^"]+)"', xml)) +
                    f"; uiautomator: {xml[:300]}; focus: {focus.strip()}; buttons: {re.findall(r'viewer: button .*', self.log())[-2:]}")
            time.sleep(0.5)

    def dpi(self):
        return int(re.findall(r"density: (\d+)", self.sh("wm density"))[-1])  # the override comes last

    def turn(self, rotation):
        """Turns the screen. The system leaves a request out at times; a repeated one is reported, it is not the app's fault."""
        # Android 10 was seen with its sensor in charge again although accelerometer_rotation had been set to 0.
        lock = "set-user-rotation" if self.sdk < 31 else "user-rotation"
        for attempt in range(1, 4):
            self.sh(f"settings put system accelerometer_rotation 0; settings put system user_rotation {rotation}; "
                    f"wm {lock} lock {rotation} || true")
            for _ in range(20):
                w, h = (int(n) for n in self.sh("screencap /data/local/tmp/size.raw; head -c 8 /data/local/tmp/size.raw | "
                                                "od -An -t u4").split())
                if (w > h) == (rotation % 2 == 1):
                    if attempt > 1:
                        annotate("warning", "app rotate", f"the system turned the screen at request {attempt}")
                    return
                time.sleep(0.5)
            self.sh(f"settings put system user_rotation {1 - rotation % 2}; sleep 2")
        raise Failed(f"the system does not turn the screen to {rotation}: " + self.sh("dumpsys window displays | grep -i rotation | head -20", False))

    def window_state(self):
        """What the system knows about the app's window and its surface, for a report."""
        return self.sh("date; dumpsys window windows | grep -A60 'Window #.*eng.viewer/' | grep -E 'Window #|mFrame|Surface|mDrawState|"
                       "mGlobalConfiguration|mOverrideConfiguration|mLastReportedConfig|mOrientationChanging|frame=' | cut -c1-260 | head -50; "
                       "dumpsys window displays | grep -E 'cur=|mRotation|mCurrentFocus|mFocusedApp' | cut -c1-200 | head -20; "
                       "dumpsys SurfaceFlinger | grep -A12 -E 'Layer.*eng.viewer' | cut -c1-200 | head -60", check=False)

    def panel(self, open_it):
        """Opens or closes the panel; returns its layout."""
        if (panel_layout(self.log())[0] != "closed") != open_it:
            n = self.log().count("viewer: panel closed")
            self.tap("Panel")
            end = time.monotonic() + 30
            while (panel_layout(self.log())[0] != "closed") != open_it or (not open_it and self.log().count("viewer: panel closed") == n):
                if time.monotonic() > end:
                    raise Failed("the button Panel does nothing")
                time.sleep(0.3)
            self.settle()
        return panel_layout(self.log())

    def settle(self):
        """Until the app logs nothing new: what it draws has its place."""
        last = None
        for _ in range(40):
            time.sleep(0.5)
            now = self.log()
            if now == last:
                return
            last = now

    def resize(self, command, width, height):
        """Runs a command that changes the screen, and waits until the app says that it has drawn in the new size: a line more than
        before the command, because the log still has those of an earlier time in this size."""
        before = self.log().count(f"of {width}x{height}")
        self.sh(command)
        self.wait(f"of {width}x{height}", before + 1)
        self.settle()

    def tap_target(self, name):
        last = None
        for _ in range(5):
            targets = panel_targets(self.log())
            if name not in targets:
                self.picture("no-target")
                raise Failed(f"no {name} in the panel: {', '.join(targets)}")
            x, y, w, h = targets[name]
            way = hidden_by(panel_layout(self.log()), targets, name, self.dpi())
            if not way or (way > 0 and y == last and y + h <= panel_layout(self.log())[4]):  # the end of the panel: no bar below it
                break
            last = y
            way = max(way, 120 * self.dpi() // 160) if way > 0 else min(way, -120 * self.dpi() // 160)  # a shorter one is a tap
            px, py = targets["section"][0] + targets["section"][2] // 2, targets["section"][1] + targets["section"][3] + 24
            bottom = panel_layout(self.log())[4] - 48 * self.dpi() // 160 - 24
            ends = (bottom, max(py, bottom - way)) if way > 0 else (py, min(bottom, py - way))
            self.sh(f"input swipe {px} {ends[0]} {px} {ends[1]} 600")
            self.settle()
        else:
            self.picture("not-reached")
            raise Failed(f"{name} at {x},{y} stays outside of the panel")
        self.sh(f"input tap {x + w // 2} {y + h // 2}")
        self.settle()

    def section(self, name):
        n = self.log().count(f"viewer: panel section {name}")
        self.tap_target("section")
        self.tap_target(name)
        self.wait(f"viewer: panel section {name}", n + 1, seconds=20)
        self.settle()

    def view(self, name):
        """Opens a file of the Download folder as another app does: the shell user hands it over."""
        path = f"/sdcard/Download/{name}"
        self.sh(f"content call --uri content://media --method scan_volume --arg external_primary; "
                f"am broadcast -a android.intent.action.MEDIA_SCANNER_SCAN_FILE -d file://{path}", check=False)
        end = time.monotonic() + 40
        while not (row := re.search(r"_id=(\d+)", self.sh(
                f"content query --uri content://media/external/file --projection _id --where \"_display_name='{name}'\"", check=False))):
            if time.monotonic() > end:
                raise Failed(f"the system does not list {name}")
            time.sleep(1)
        answer = self.sh(f"su 2000 am start -W -a android.intent.action.VIEW -d content://media/external/file/{row[1]} "
                         f"-t model/gltf-binary --grant-read-uri-permission -n {ACTIVITY} 2>&1", check=False)
        print(f"intent for {name}: {answer.strip()}")

    def pick(self, name):
        """Opens a file of the Download folder with the app's button and the system's picker."""
        self.tap("Open")
        self.tap(name)


def start_problems(log, options):
    """What is missing in the log of a first start with these options."""
    gles, bad = "gles" in options, []
    backend = "gles" if gles else "vulkan"
    level = "Low" if gles and "gles: OpenGL ES 3.2" not in log else "Medium"  # Low on tier 0
    if not re.search(rf"viewer: window \d+x\d+, {backend}, ", log):
        bad.append(f"the app does not draw with {backend}")
    if gles and "viewer: backend: gles is used. vulkan: " not in log:
        bad.append("the log does not say the reason why the app does not use Vulkan")
    if "validation" in options and not gles and "VK_LAYER_KHRONOS_validation" not in log:
        bad.append("the validation layer is not on")
    if "validation" in options and gles and not re.search(r"gles: OpenGL ES .*, debug output on", log):
        bad.append("the debug output of OpenGL ES is not on")
    if "vulkan11" in options and "render passes" not in log:
        bad.append("the device does not run as Vulkan 1.1")
    if f"viewer: first start: scalability {level}" not in log:
        bad.append(f"the first start does not say that it sets {level}")
    return bad


def check_start(phone, o):
    phone.sh(f"am force-stop {PACKAGE}")
    phone.device.call("install", "-r", str(o.apk), timeout=300)
    phone.sh(f"pm clear {PACKAGE}")  # a first start
    phone.sh(f"setprop debug.eng.viewer '{(o.options + ' targets').strip()}'")
    phone.sh("logcat -G 16M; logcat -b all -c", check=False)
    phone.sh("input keyevent KEYCODE_WAKEUP; wm dismiss-keyguard", check=False)
    phone.sh("settings put system accelerometer_rotation 0; settings put system user_rotation 0; sleep 2")
    phone.start()
    log = phone.wait("viewer: first frame presented", seconds=240)
    if bad := start_problems(log, o.options.split()):
        raise Failed("; ".join(bad) + ":\n" + log)
    if not shows_model(phone.still("start")):
        raise Failed("the middle of the screen shows no model")
    text = next(line for line in log.splitlines() if "viewer: window" in line).split("viewer: ")[1].strip()
    if panel_layout(phone.log())[0] != "closed":
        raise Failed("the panel is open at the start")
    return f"{text}, {re.search('scalability [A-Z][a-z]+', log)[0]}"


def check_touch(phone, o):
    start = phone.still("before-touch")
    w, h, _ = start
    y = h // 2
    phone.sh(f"input swipe {w // 4} {y} {w * 3 // 4} {y} 400")
    turned = phone.still("turned")
    phone.fingers([[(0.5, 0.45 - 0.01 * i) for i in range(12)], [(0.5, 0.55 + 0.01 * i) for i in range(12)]])
    zoomed = phone.still("zoomed")
    phone.double_tap(0.5, 0.5)
    back = phone.still("double-tap")
    if changed(start, turned) < 0.05:
        raise Failed(f"the finger changed only {changed(start, turned):.1%} of the picture")
    values = {"turned": difference(start, turned), "zoomed": difference(turned, zoomed), "back": difference(start, back)}
    text = ", ".join(f"{k} {v:.2f}" for k, v in values.items())
    if values["turned"] < 2 or values["zoomed"] < 2 or values["back"] > 0.5:
        raise Failed(f"mean differences of the pictures (0..255): {text}")
    return text


def picture_with_panel(phone, name):
    """A picture with the open panel, whose layout is right and which has the model in the image's part."""
    layout, targets, dpi = panel_layout(phone.log()), panel_targets(phone.log()), phone.dpi()
    image = phone.still(name)
    where, iw, ih, w, h = layout
    bad = panel_problems(layout, targets, dpi)
    if (w, h) != image[:2]:
        bad.append(f"the window is {w}x{h}, the screen {image[0]}x{image[1]}")
    elif not shows_model(crop(image, 0, 0, iw, ih)):
        bad.append(f"no model in the image, {iw}x{ih}")
    if bad:
        raise Failed("; ".join(bad))
    return image, f"{w * 160 // dpi}x{h * 160 // dpi} dp: panel {where}, image {iw}x{ih} of {w}x{h}, {len(targets)} targets"


def check_panel(phone, o):
    before = phone.still("panel-closed")
    phone.panel(True)
    first, text = picture_with_panel(phone, "panel-open")
    _, iw, ih, _, _ = panel_layout(phone.log())
    phone.section("Scalability")
    scalability, _ = picture_with_panel(phone, "panel-scalability")
    if changed(crop(first, 0, 0, iw, ih), crop(scalability, 0, 0, iw, ih)) > 0.01:
        raise Failed("the choice of a section moved the model")
    # A finger on the panel: sideways on a slider it sets the value, the model stays.
    x, y, w, h = panel_targets(phone.log())["ShadowQuality"]
    phone.sh(f"input swipe {x + w // 4} {y + h // 2} {x + w - 4} {y + h // 2} 500")
    phone.wait("viewer: sg ShadowQuality=4", seconds=20)
    after = phone.still("panel-slider")
    if changed(crop(first, 0, 0, iw, ih), crop(after, 0, 0, iw, ih)) > 0.01:
        raise Failed("a finger on the panel moved the model")
    # On the image it turns the model, up to the edge of the panel and beyond.
    phone.sh(f"input swipe {iw // 4} {ih // 2} {iw * 3 // 4} {ih // 2} 400")
    if (share := changed(crop(after, 0, 0, iw, ih), crop(phone.still("panel-turned"), 0, 0, iw, ih))) < 0.05:
        raise Failed(f"with the panel open the finger changed only {share:.1%} of the image")
    phone.double_tap(iw / 2 / before[0], ih / 2 / before[1])
    phone.section("Asset")
    phone.panel(False)
    d = difference(before, phone.still("panel-closed-again"))
    if d > 0.5:
        raise Failed(f"with the panel closed again the picture is another one, mean difference {d:.2f}")
    return text


def check_intent(phone, o):
    pid, before = phone.pid(), phone.still("before-intent")
    phone.device.call("push", str(o.first_model), "/sdcard/Download/from-app.glb")
    phone.device.call("push", str(o.out / "broken.glb"), "/sdcard/Download/broken-app.glb")
    phone.view("from-app.glb")
    phone.wait("viewer: loaded from-app.glb", seconds=120)
    opened = phone.still("intent")
    if difference(before, opened) < 2 or not shows_model(opened):
        raise Failed(f"mean difference {difference(before, opened):.2f}, model {shows_model(opened)}")
    phone.view("broken-app.glb")
    phone.wait("viewer: cannot open broken-app.glb")
    time.sleep(5)  # the message goes away
    kept = difference(opened, phone.still("intent-broken"))
    if kept > 0.5 or phone.pid() != pid:
        raise Failed(f"after the broken file: mean difference {kept:.2f}, process {pid} -> {phone.pid()}")
    # The reason stays readable in the panel.
    phone.panel(True)
    picture_with_panel(phone, "intent-broken-panel")
    phone.panel(False)
    return f"another model (difference {difference(before, opened):.2f}); a broken file keeps it ({kept:.2f})"


def check_open(phone, o):
    pid, before = phone.pid(), phone.still("before-open")
    broken = o.out / "broken.glb"
    broken.write_bytes(b"glTF" + bytes(60))
    phone.sh("mkdir -p /sdcard/Download")
    phone.device.call("push", str(o.model), "/sdcard/Download/other model ü.glb")
    phone.device.call("push", str(broken), "/sdcard/Download/broken.glb")
    phone.pick("other model ü.glb")
    phone.wait("viewer: loaded other model ü.glb", seconds=120)
    opened = phone.still("opened")
    if difference(before, opened) < 2 or not shows_model(opened):
        raise Failed(f"mean difference to the first model {difference(before, opened):.2f}, model {shows_model(opened)}")
    phone.pick("broken.glb")
    phone.wait("viewer: cannot open broken.glb")
    time.sleep(5)  # the message goes away
    kept = difference(opened, phone.still("after-broken"))
    if kept > 0.5 or phone.pid() != pid:
        raise Failed(f"after the broken file: mean difference {kept:.2f}, process {pid} -> {phone.pid()}")
    left = phone.sh(f"ls /data/data/{PACKAGE}/cache | grep opened || true").split()
    if left:
        raise Failed(f"copies that nobody deleted: {left}")
    return f"another model (difference {difference(before, opened):.2f}); a broken file keeps it ({kept:.2f})"


def check_home(phone, o):
    pid, before = phone.pid(), phone.still("before-home")
    released, again = (phone.log().count(t) for t in ("viewer: window released", "viewer: window back"))
    for i in range(1, 21):
        phone.sh("input keyevent KEYCODE_HOME")
        phone.wait("viewer: window released", released + i)
        phone.start()
        phone.wait("viewer: window back", again + i)
    if phone.pid() != pid:
        raise Failed(f"another process: {pid} -> {phone.pid()}")
    d = difference(before, phone.still("after-home"))
    if d > 0.5:
        raise Failed(f"the picture is another one, mean difference {d:.2f}")
    return f"20 times, the same process {pid}, picture difference {d:.2f}"


def check_rotate(phone, o):
    before = phone.still("upright")
    for i in range(5):
        for rotation, size in ((1, "wide"), (0, "high")):
            resized = phone.log().count("viewer: window resized")
            phone.turn(rotation)
            try:
                phone.wait("viewer: window resized", resized + 1)
            except Failed as e:
                raise Failed(f"turn {i + 1} to {size}: {e}\n{phone.window_state()}") from e
            if rotation == 1 and i == 0:
                turned = phone.still("rotated")
    back = phone.still("upright-again")
    if (turned[0] > turned[1]) == (before[0] > before[1]) or not shows_model(turned):
        raise Failed(f"turned: {turned[0]}x{turned[1]}, before {before[0]}x{before[1]}, model {shows_model(turned)}")
    d = difference(before, back)
    if d > 0.5:
        raise Failed(f"turned back, the picture is another one, mean difference {d:.2f}")
    return f"{before[0]}x{before[1]} -> {turned[0]}x{turned[1]} -> back, 5 times, picture difference {d:.2f}"


def check_tablet(phone, o):
    pid, starts = phone.pid(), phone.log().count("viewer: first frame presented")
    before = phone.still("before-tablet")
    results = []
    reset = "settings put system user_rotation 0; wm size reset; wm density reset"
    try:
        dpi, w, h, part = tablet_screen(int(re.search(r"Physical size: (\d+)x", phone.sh("wm size"))[1]))
        phone.resize(f"wm density {dpi}; wm size {w}x{h}", w, h)
        phone.panel(True)
        upright, text = picture_with_panel(phone, "tablet-upright")
        results.append(text)
        phone.section("Capabilities")
        picture_with_panel(phone, "tablet-upright-capabilities")
        phone.turn(1)
        phone.wait(f"of {h}x{w}")
        phone.settle()
        turned, text = picture_with_panel(phone, "tablet-turned")
        results.append(text)
        phone.section("Scalability")
        picture_with_panel(phone, "tablet-turned-scalability")
        phone.turn(0)
        phone.settle()
        phone.resize(f"wm size {part}x{h}", part, h)  # what is left of it in split screen
        results.append(picture_with_panel(phone, "tablet-split")[1])
        phone.resize(f"wm size {w}x{h}", w, h)
        phone.section("Asset")
        phone.panel(False)
    except BaseException:
        phone.sh(reset, check=False)
        raise
    phone.resize(reset, before[0], before[1])
    show(f"{o.out.name} tablet-upright", upright)
    show(f"{o.out.name} tablet-turned", turned)
    if phone.pid() != pid or phone.log().count("viewer: first frame presented") != starts or "viewer: closed" in phone.log():
        raise Failed(f"the app started again: process {pid} -> {phone.pid()}")
    d = difference(before, phone.still("after-tablet"))
    if d > 0.5:
        raise Failed(f"on the first screen again the picture is another one, mean difference {d:.2f}")
    return "; ".join(results) + "; no restart"


def check_reopen(phone, o):
    pid, frames = phone.pid(), phone.log().count("viewer: first frame presented")
    phone.sh(f"am start -W --activity-clear-task -n {ACTIVITY}", timeout=120)
    phone.wait("viewer: closed")
    phone.wait("viewer: first frame presented", frames + 1, seconds=240)
    if not shows_model(phone.still("reopened")):
        raise Failed("the middle of the screen shows no model")
    if phone.pid() != pid:
        raise Failed(f"another process: {pid} -> {phone.pid()}")
    return f"the same process {pid}"


NO = ("Don\u2019t allow", "Don't allow", "Deny")  # the button of the system's question, by the version of Android


def requested_permissions(dump):
    """What the app's manifest asks for, in the text of `dumpsys package`."""
    rows = dump.partition("requested permissions:")[2].splitlines()[1:]
    end = next((i for i, row in enumerate(rows) if not re.match(r"\s+[\w.]+(: restricted=\w+)?\s*$", row)), len(rows))
    return [row.strip().partition(":")[0] for row in rows[:end]]


def audio_problems(log, requested, used):
    """What is wrong after the user refused the microphone twice. `requested`: what `dumpsys package` lists as asked for in the manifest;
    `used`: `appops get <package> RECORD_AUDIO`, which has a time as soon as the app has tried to open the microphone."""
    bad = []
    if requested != ["android.permission.RECORD_AUDIO"]:
        bad.append(f"the app asks for {requested}")
    if re.search(r"\b(?:time|rejectTime)=", used):
        bad.append(f"the app tried to open the microphone: {used.strip()}")
    if "viewer: microphone OPEN" in log:
        bad.append("the microphone was open")
    for text in ("viewer: microphone refused: microphone: permission was not asked; call requestMicrophone() first",
                 "viewer: microphone refused: microphone: access denied by the system",
                 "viewer: audio error: microphone: access denied by the system"):
        if text not in log:
            bad.append(f"no '{text}'")
    return bad


def check_audio(phone, o):
    """The emulator runs without sound and without a microphone of the host (android_emulator.sh), and nobody allows the app to use one: no
    step here plays a sound or opens the microphone."""
    pid, before = phone.pid(), phone.still("before-audio")
    if "viewer: audio open" in phone.log():
        raise Failed("the sound system runs although nobody opened the section Audio")
    phone.sh(f"pm revoke {PACKAGE} android.permission.RECORD_AUDIO")
    phone.panel(True)
    phone.section("Audio")
    log = phone.wait("viewer: audio open: ")
    if "viewer: audio open: running" not in log:
        raise Failed(next(line for line in log.splitlines() if "viewer: audio open" in line))
    layout = picture_with_panel(phone, "audio")[1]
    for name in ("HRTF (headphones)", "Echo cancellation", "Noise suppression", "Gain control"):
        for state in ("on", "off"):  # as it was, for the next checks
            n = len(re.findall(r"viewer: audio switch ", phone.log()))
            phone.tap_target(name)
            log = phone.wait("viewer: audio switch ", n + 1, seconds=20)
            if not re.findall(r"viewer: audio switch .*", log)[-1].strip().endswith(state):
                raise Failed(f"{name} is not {state}")
    for n in (1, 2):  # from Android 11 on the second refusal is the last one: after it the system asks no more
        phone.tap_target("Start the microphone")
        phone.wait("viewer: microphone: the user is asked", n)
        if n == 1:
            phone.picture("microphone-question")
        phone.tap(*NO)
        phone.wait("viewer: audio error: microphone: access denied by the system", n)
        phone.settle()
    if phone.sdk >= 30:  # before, "Deny" alone never was the last answer
        phone.tap_target("Start the microphone")
        phone.wait("viewer: audio error: microphone: access denied by the system", 3)
    phone.picture("audio-refused")
    asked = requested_permissions(phone.sh(f"dumpsys package {PACKAGE}"))
    if bad := audio_problems(phone.log(), asked, phone.sh(f"appops get {PACKAGE} RECORD_AUDIO", check=False)):
        raise Failed("; ".join(bad))
    for _ in range(2):  # not in front: no sound, and the device is free for others
        suspended, running = (phone.log().count(t) for t in ("viewer: audio suspended", "viewer: audio running"))
        phone.sh("input keyevent KEYCODE_HOME")
        phone.wait("viewer: audio suspended", suspended + 1)
        phone.start()
        phone.wait("viewer: audio running", running + 1)
    phone.section("Asset")
    phone.panel(False)
    d = difference(before, phone.still("after-audio"))
    if d > 0.5 or phone.pid() != pid:
        raise Failed(f"afterwards the picture is another one ({d:.2f}), or the process: {pid} -> {phone.pid()}")
    devices = ", ".join(re.findall(r"viewer: audio ((?:out|in)put: .*)", phone.log())[:4])
    return f"{layout}; {devices}; asked and refused, the microphone was never opened"


CHECKS = {"start": check_start, "touch": check_touch, "panel": check_panel, "audio": check_audio, "open": check_open, "intent": check_intent,
          "home": check_home, "rotate": check_rotate, "tablet": check_tablet, "reopen": check_reopen}


def annotate(kind, title, text):
    """GitHub shows an annotation without a login, unlike the log and the artifacts. It cuts one at 4096 characters."""
    if os.environ.get("GITHUB_ACTIONS"):
        text = text if len(text) < 3600 else text[:1200] + "\n...\n" + text[-2400:]
        print(f"::{kind} title={title}::" + text.replace("%", "%25").replace("\r", "").replace("\n", "%0A"))


def show(name, image, parts=4, size=3500):
    """The picture in at most `parts` notices of GitHub, which shows ten per step: as large as it fits, with 16 steps per channel."""
    for step in range(1, image[0] + 1):
        w, h, px = smaller(image, image[0] // step)
        text = base64.b64encode(png((w, h, px.translate(bytes(i // 16 * 17 for i in range(256)))))).decode()
        if len(text) <= parts * size:
            break
    pieces = [text[i:i + size] for i in range(0, len(text), size)]
    for i, piece in enumerate(pieces, 1):
        annotate("notice", f"picture {name} {i}/{len(pieces)} of {image[0]}x{image[1]}", piece)


def main(argv):
    ap = argparse.ArgumentParser(prog="android_app.py", allow_abbrev=False)
    ap.add_argument("apk", type=Path)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--options", default="", choices=["", "validation", "vulkan11", "validation vulkan11", "gles", "validation gles"])
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--model", type=Path)
    ap.add_argument("--first-model", type=Path, help="the model of the APK, which `intent` opens again")
    o = ap.parse_args(argv)
    if bool(o.model) != bool(o.first_model):
        ap.error("--model and --first-model go together")
    if not o.apk.is_file():
        ap.error(f"no {o.apk}")
    o.out.mkdir(parents=True, exist_ok=True)
    try:
        phone = Phone(android_run.Device(android_run.find_adb()), o.out)
    except android_run.RunError as e:
        print(f"android_app: {e}", file=sys.stderr)
        return e.code
    failed = 0
    results = []
    for name, check in CHECKS.items():
        if (o.quick and name != "start") or (name in ("open", "intent") and not o.model):
            continue
        begin = time.monotonic()
        try:
            result = check(phone, o)
            if bad := phone.problems():
                raise Failed("\n".join(bad))
            results.append(f"ok      {name} ({time.monotonic() - begin:.0f} s): {result}")
            print(results[-1])
        except (Failed, android_run.RunError) as e:
            failed += 1
            results.append(f"FAILED  {name} ({time.monotonic() - begin:.0f} s)")
            print(f"{results[-1]}: {e}")
            annotate("error", f"app {name}", str(e))
            if name == "start":
                break  # the others need the app
        except Exception:  # a mistake in this script, readable without a login as well
            failed += 1
            results.append(f"FAILED  {name}: the script itself")
            print(f"{results[-1]}\n{traceback.format_exc()}")
            annotate("error", f"app {name}", traceback.format_exc())
        sys.stdout.flush()
    (o.out / "engine.log").write_text(phone.log(), encoding="utf-8")
    print(f"android_app: {'failed' if failed else 'passed'} ({o.apk.name}, options '{o.options}')")
    annotate("notice", f"app {o.out.name}", "\n".join(results))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main(sys.argv[1:]))
