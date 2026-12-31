#!/usr/bin/env python3
"""Installs the viewer's APK on an emulator and uses it as a person would (plan F11 Task 7).

    python3 scripts/ci/android_app.py engine-viewer.apk --out android-app [--model other.glb] [--options "validation vulkan11"] [--quick]

start         the first frame is on the screen: the model in the middle, not one colour
touch         a finger turns the model, two fingers zoom it, a double tap brings the start view back
open          the button "Open" and the system's file picker: another model, then a broken file, which changes nothing
home          20 times to the home screen and back: the same process, the window released and made again
rotate        the screen turned and turned back: the picture has the new shape
reopen        a new activity takes the place of the old one in the same process
--quick       only start
--model       the file for `open`; without it that check is left out
Every check prints one line. After each the engine's log must hold no failure and no validation message, and the system no crash.
Pictures go to --out; small copies of them are printed as base64, to be looked at where only the log can be read.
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


# --- the app ----------------------------------------------------------------------------------------------------------

class Phone:
    def __init__(self, device, out):
        self.device, self.out = device, out
        self.pictures = 0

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

    def fingers(self, paths):
        listing = self.sh("getevent -p")
        device, axes = touch_device(listing)
        print(f"two fingers on {device}, axes {axes}; names: {re.findall(r'name: +(.*)', listing)}")
        with tempfile.TemporaryDirectory() as tmp:
            frames = finger_frames(paths, axes)
            names = []
            for i, f in enumerate(frames):
                (Path(tmp) / f"touch{i:03}").write_bytes(f)
                names.append(f"/data/local/tmp/touch{i:03}")
                self.device.call("push", str(Path(tmp) / f"touch{i:03}"), names[-1])
        self.sh(" ; ".join(f"cat {n} > {device} ; usleep 30000" for n in names))


    def tap(self, *texts, seconds=30):
        """Taps the element with one of these texts as soon as it is there."""
        end = time.monotonic() + seconds
        while True:
            xml = self.sh("rm -f /data/local/tmp/ui.xml; uiautomator dump --windows /data/local/tmp/ui.xml > /dev/null 2>&1 ; "
                          "cat /data/local/tmp/ui.xml", check=False, timeout=60)
            if at := element(xml, *texts):
                self.sh(f"input tap {at[0]} {at[1]}")
                return
            if time.monotonic() > end:
                self.picture("no-element")
                raise Failed(f"nothing on the screen says {' or '.join(texts)}: " + ", ".join(
                    t for t in re.findall(r'(?:text|content-desc)="([^"]+)"', xml)))
            time.sleep(0.5)

    def pick(self, name):
        """Opens a file of the Download folder with the app's button and the system's picker."""
        self.tap("Open")
        self.tap(name)


def check_start(phone, o):
    phone.sh(f"am force-stop {PACKAGE}")
    phone.device.call("install", "-r", str(o.apk), timeout=300)
    phone.sh(f"setprop debug.eng.viewer '{o.options}'")
    phone.sh("logcat -G 16M; logcat -b all -c", check=False)
    phone.sh("input keyevent KEYCODE_WAKEUP; wm dismiss-keyguard", check=False)
    phone.sh("settings put system accelerometer_rotation 0; settings put system user_rotation 0; sleep 2")
    phone.start()
    log = phone.wait("viewer: first frame presented", seconds=240)
    if "validation" in o.options.split() and "VK_LAYER_KHRONOS_validation" not in log:
        raise Failed("the validation layer is not on:\n" + log)
    if "vulkan11" in o.options.split() and "render passes" not in log:
        raise Failed("the device does not run as Vulkan 1.1:\n" + log)
    if not shows_model(phone.still("start")):
        raise Failed("the middle of the screen shows no model")
    return next(line for line in log.splitlines() if "viewer: window" in line).split("viewer: ")[1].strip()


def check_touch(phone, o):
    start = phone.still("before-touch")
    w, h, _ = start
    y = h // 2
    phone.sh(f"input swipe {w // 4} {y} {w * 3 // 4} {y} 400")
    turned = phone.still("turned")
    phone.fingers([[(0.5, 0.45 - 0.01 * i) for i in range(12)], [(0.5, 0.55 + 0.01 * i) for i in range(12)]])
    zoomed = phone.still("zoomed")
    phone.sh(f"input tap {w // 2} {y} ; input tap {w // 2} {y}")
    back = phone.still("double-tap")
    values = {"turned": difference(start, turned), "zoomed": difference(turned, zoomed), "back": difference(start, back)}
    text = ", ".join(f"{k} {v:.2f}" for k, v in values.items())
    if values["turned"] < 2 or values["zoomed"] < 2 or values["back"] > 0.5:
        raise Failed(f"mean differences of the pictures (0..255): {text}")
    return text


def check_open(phone, o):
    pid, before = phone.pid(), phone.still("before-open")
    broken = o.out / "broken.glb"
    broken.write_bytes(b"glTF" + bytes(60))
    phone.sh("mkdir -p /sdcard/Download")
    phone.device.call("push", str(o.model), "/sdcard/Download/other model ü.glb")
    phone.device.call("push", str(broken), "/sdcard/Download/broken.glb")
    phone.pick("other model ü.glb")
    phone.wait("viewer: opened other model ü.glb", seconds=120)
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
    resized = phone.log().count("viewer: window resized")
    phone.sh("settings put system user_rotation 1")
    phone.wait("viewer: window resized", resized + 1)
    turned = phone.still("rotated")
    phone.sh("settings put system user_rotation 0")
    back = phone.still("upright-again")
    if (turned[0] > turned[1]) == (before[0] > before[1]) or not shows_model(turned):
        raise Failed(f"turned: {turned[0]}x{turned[1]}, before {before[0]}x{before[1]}, model {shows_model(turned)}")
    d = difference(before, back)
    if d > 0.5:
        raise Failed(f"turned back, the picture is another one, mean difference {d:.2f}")
    return f"{before[0]}x{before[1]} -> {turned[0]}x{turned[1]} -> back, picture difference {d:.2f}"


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


CHECKS = {"start": check_start, "touch": check_touch, "open": check_open, "home": check_home, "rotate": check_rotate, "reopen": check_reopen}


def annotate(kind, title, text):
    """GitHub shows an annotation without a login, unlike the log and the artifacts. It cuts one at 4096 characters."""
    if os.environ.get("GITHUB_ACTIONS"):
        text = text if len(text) < 3600 else text[:1200] + "\n...\n" + text[-2400:]
        print(f"::{kind} title={title}::" + text.replace("%", "%25").replace("\r", "").replace("\n", "%0A"))


def main(argv):
    ap = argparse.ArgumentParser(prog="android_app.py", allow_abbrev=False)
    ap.add_argument("apk", type=Path)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--options", default="", choices=["", "validation", "vulkan11", "validation vulkan11"])
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--model", type=Path)
    o = ap.parse_args(argv)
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
        if (o.quick and name != "start") or (name == "open" and not o.model):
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
        sys.stdout.flush()
    (o.out / "engine.log").write_text(phone.log(), encoding="utf-8")
    print(f"android_app: {'failed' if failed else 'passed'} ({o.apk.name}, options '{o.options}')")
    annotate("notice", f"app {o.out.name}", "\n".join(results))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main(sys.argv[1:]))
