"""ctest driver of apps/viewer (plan F2 Task 6). Runs the viewer once or twice and checks the result.

Usage:
    python tests/viewer/run_viewer.py --viewer <exe> --backend vulkan|d3d11 --check frames|resize|ui --work <dir>

Checks:
    frames  `--frames 120 --size 800x600 --screenshot "<work>/çıktı klasörü/ekran görüntüsü.png"` exits 0 within
            the timeout, the screenshot is written under that non-ASCII path with spaces, and its cube centre
            (400, 300) is not the background (51, 51, 51).
    resize  `--script resize --frames 60` exits 0 (validation errors would be exit 4); the log shows every
            script step with the client size the window really got, including 1x1 and minimised (0x0).
    ui      two runs with r.Viewer.ShowUI=0 / 1: the probe (200, 18) on the first panel's title bar (fixed
            position, where the cube never is) is the background with the UI off and differs from it with
            the UI on.
    click   UI input end to end: while the viewer runs, Win32 mouse messages are posted to its window (class
            eng.Window) at the r.Viewer.ShowUI checkbox of the CVar panel; the click goes Win32 message ->
            platform InputEvent -> ImGui hit test -> CVar set (Console) -> next frames without panels, so the
            final screenshot's probe (200, 18) shows the background like a ShowUI=0 run. The messages are
            posted after the viewer logs its first presented frame (the panels exist then). The checkbox position
            is the layout at 100 % display scaling (the panels are at fixed pixel positions).
    glb     plan F3 Task 8: `viewer <DamagedHelmet.glb>` (positional file) `--frames 120 --size 800x600` with
            r.Background=Color (blue): exits 0 with "validation messages: 0"; the screenshot's centre (400, 300) is the
            helmet (not the background colour) and the corner (790, 590) is the glTF scene's background colour.
    dragdrop plan F3 Task 8: the viewer starts on its default built-in scene; after its first presented frame a
            WM_DROPFILES message carrying DamagedHelmet.glb (an HDROP built here: DROPFILES + a UTF-16 file list,
            GlobalAlloc'ed, posted to the eng.Window) is posted; the viewer must log "viewer: dropped" and end on the
            dropped asset: corner = the glTF background colour (the built-in cube scene's is (51, 51, 51)), centre
            = the helmet.
    orbit   plan F3 Task 8: the orbit camera end to end: two `viewer <DamagedHelmet.glb>` runs, the second with a
            left-button drag posted between the panels ((400, 450) -> (520, 450)) and then the F key; then a third with
            only the drag; then a right-button drag (pan) and 6 wheel notches out (zoom). Drag, pan and zoom must each
            change the image against the undragged run (centre pixel; zoom: (400, 160), the centre stays on the target);
            F (fit) must bring the centre back (within 3).
    anim    plan F4 Task 7: BoxAnimated (r.Viewer.ShowUI=0, blue r.Background=Color, 800x600, fit camera):
            `--frames 30 --time 0.5` and `--frames 30 --time 2.0` (paused clock) differ at the box probe BOX_PROBE (the
            moving inner box is there at t = 0.5; at 2.0 it is above the fit camera's view: background); `--play
            --frames 60` from t = 0 equals `--time 1.0 --frames 1` there (+-2), and (the box visible at the probe)
            `--play --frames 30` equals `--time 0.5 --frames 1` (+-2) and is not the background; every run exits 0 with
            "validation messages: 0". Plan F5 Task 1 (f04 carry-over): the clock is checked where one frame matters, at
            the box-edge probe EDGE_PROBE: `--play --frames 6` equals `--time 0.1 --frames 1` (+-2) and the control
            `--play --frames 5` differs from it there by > 10 (sum of RGB).
    timeline  plan F5 Task 1: the viewer timeline driven by posted Win32 input, BoxAnimated with the panels on (800x600,
            blue background, `--time 0` paused): a posted Space key toggles play (log "viewer: play"); a drag on the
            Animation panel's time slider scrubs and pauses (log "viewer: scrub t=<s>"); a click on the Loop checkbox
            logs "[info] cvar r.Animation.Loop = 0 (Console)" (the viewer's cvar listener). The final screenshot equals
            (+-2 at BOX_PROBE, not the background there) a run with `--time <s>` at the logged scrub time. Widget
            positions: the fixed panel layout at 100 % display scaling (TIMELINE_*).
    dragdrop_anim  plan F4 Task 7: CesiumMan.gltf dropped over a playing BoxAnimated (`--play`, panels on): exit 0,
            "viewer: dropped", "validation messages: 0".
    layers  plan F4 Task 7: tests/assets/f04/layered_rig.gltf (600x600, r.Viewer.ShowUI=0, `--time 0` paused) with
            `--layer anim=walk,time=0.25` vs `--layer anim=walk,time=0.25 --layer anim=attack,time=0.25,root=spine`:
            they differ at the arm_L probe (walk's hanging arm vs attack's arm pointing forward) and are equal (+-2) at
            the leg_L probe; validation 0. The probes are the fit-camera pixels (scripts/make_f04_assets.py
            fit_camera_pixel) of the middle of arm_L / leg_L in walk's pose at t = 0.25.
    console plan F5 Task 7: tests/assets/f03/lights/directional.gltf (1280x720, panels on, r.IBL.Intensity=0.3, a box
            shadowing a wall), `--user-dir <work>/user`. A run without input is shadowed at SHADOW_PROBE; a second run
            gets a posted F1 (focus the console), the text `r.Shadow.Enable 0` as WM_CHAR messages and Enter: the log
            shows "viewer: console: r.Shadow.Enable 0" and the console's answer "viewer: console> r.Shadow.Enable = 0
            (Console)", and its final screenshot differs from the first run at SHADOW_PROBE (the shadow is gone).
    scalability  plan F5 Task 7: built-in cube (800x600), `--user-dir <work>/user` (emptied first). A click on the
            Scalability tab, on the ShadowQuality slider's level-0 end and on "Save": the log shows
            "viewer: sg ShadowQuality=0" and "viewer: saved <work>/user/Engine.ini", the file holds sg.ShadowQuality=0.
            A second run with the same --user-dir starts at level 0: "[info] cvar sg.ShadowQuality = 0 (UserIni)".
    captable  plan F5 Task 7: DamagedHelmet (800x600). A run with the Capabilities tab opened by a click differs from
            a run without the click at CAPTABLE_PROBE (inside the CVar panel area), and logs "viewer: capabilities <n>
            rows" followed by n "viewer: capability <feature> | <state> | <detail> | <cvar>" lines (n > 0).
    material  plan F6 Task 9: the Material tab of the CVar panel (800x600, panels on). MaterialsVariantsShoe: a run
            without input vs a run with clicks on the Material tab, the variant combo and its "beach" item: the second
            logs "viewer: variant beach" and differs at MATERIAL_PROBE (the shoe) by > 30 (sum of RGB). ClearCoatTest:
            clicks on the Material tab and the Clearcoat checkbox log "[info] cvar r.Material.Clearcoat = 0 (Console)"
            (the viewer's cvar listener). Every run exits 0 with "validation messages: 0".
    interact  plan F16 Task 7: tests/assets/f16/click.gltf (a click on node 0 makes it blue; 800x600, panels on). Five runs:
            still = no input: the graph starts ("viewer: interact start"), nothing else happens;
            click = a click on the CVar panel and one on its Interact tab reach no graph; the pointer over node 0 logs
            "viewer: interact hover 0", over a panel and after WM_MOUSELEAVE "viewer: interact hover none"; a drag that
            goes 40 pixels away and comes back is no select; a press and a release 3 pixels away is the only
            "viewer: interact select", and the node is blue;
            drag = a drag of 40 pixels that ends on node 0 logs no select, and orbits (the image differs from still); the
            hover ends while it lasts;
            off = --no-interact: the same click logs nothing and changes nothing;
            cap = r.Interactivity.MaxWorkPerTick=1: the click stops the graph for good, the viewer logs "viewer: interact
            stop", and the tab's Start button starts it again.
    restart_pending  plan F5 Task 7: a vulkan run whose console sets `r.RHI.PreferredBackend d3d11` logs
            "pending: r.RHI.PreferredBackend=d3d11" and stays on vulkan; "Save" (Scalability tab) writes the pending
            value to <work>/user/Engine.ini, and a second run without --backend with that --user-dir starts on d3d11.
Every run has --marked-input: the viewer takes only the mouse messages that this script marks, so the real mouse cursor may
rest over its window. An unmarked move before each posted mouse message shows it.
A viewer that exits 3 AND logs "backend not available:" (device creation failed: the backend is absent on this
machine) gives exit 77 = ctest Skipped. Any other exit 3 (e.g. a tier rejection on a present backend) is a
failure (plan F3 Task 1).

The viewer is never killed: a run that does not exit within the timeout is reported as a HANG with its
command line, and the test fails (plan F2 Global Constraints: agents never kill a process).
Exit code 0 = pass, 1 = fail. Stdlib only.
"""
from __future__ import annotations

import argparse
import importlib.util
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
TIMEOUT_S = 60
SKIP = 77
CHECKBOX = (27, 356)  # r.Viewer.ShowUI checkbox centre, client pixels (CVar panel at (10, 320))
BACKGROUND = (51, 51, 51)
UI_PROBE = (200, 18)  # title bar of the Device panel (near black; the background is (51, 51, 51))


def _decode():
    spec = importlib.util.spec_from_file_location("run_golden", REPO / "scripts" / "run_golden.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.decode_png


decode_png = _decode()


def _make_f04():
    spec = importlib.util.spec_from_file_location("make_f04_assets", REPO / "scripts" / "make_f04_assets.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


BACKEND_ABSENT = "backend not available:"  # the viewer's device-creation message for an absent backend


def backend_absent(rc: int | None, out: str) -> bool:
    """True only for the absent-backend exit: exit 3 with the backend-absent text."""
    return rc == 3 and BACKEND_ABSENT in out


# The viewer runs with --marked-input: it takes only the mouse messages whose wParam has this bit (Window.h,
# WindowDesc::markedMouseOnly), so the real mouse cursor over its window changes nothing.
MOUSE_MARK = 1 << 32
STRAY = (774, 523)  # where a real cursor could rest: on no control and no node that a check uses


def post_mouse_message(user32, hwnd, msg: int, wp: int, lp: int) -> None:
    """Posts one mouse message of a check. An unmarked move to STRAY goes before it, like one of a real cursor that rests
    there: every check also shows that such a move has no effect."""
    user32.PostMessageW(hwnd, 0x0200, wp & 1, (STRAY[1] << 16) | STRAY[0])
    user32.PostMessageW(hwnd, msg, wp | MOUSE_MARK, lp)


def post_click(x: int, y: int) -> bool:
    """Finds the viewer window and posts move / down / up messages at client (x, y). Windows only."""
    import ctypes
    import time
    user32 = ctypes.windll.user32
    user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
    hwnd = find_viewer_window()
    if not hwnd:
        print("click: viewer window not found")
        return False
    time.sleep(0.3)  # a few more frames with the panels up
    lp = (y << 16) | (x & 0xFFFF)
    WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, MK_LBUTTON = 0x0200, 0x0201, 0x0202, 0x0001
    for msg, wp in ((WM_MOUSEMOVE, 0), (WM_LBUTTONDOWN, MK_LBUTTON), (WM_LBUTTONUP, 0)):
        post_mouse_message(user32, hwnd, msg, wp, lp)
        time.sleep(0.1)
    print(f"click: posted at ({x}, {y})", flush=True)
    return True


viewer_pid: int | None = None  # the viewer run() started last; the posted input goes to this process's window only


def find_viewer_window():
    """The eng.Window of the viewer that run() started. Another viewer on the desktop (a second build tree running the
    same tests) has the same window class, so the class alone would send the input to the wrong process."""
    import ctypes
    import time
    user32 = ctypes.windll.user32
    user32.FindWindowExW.restype = ctypes.c_void_p
    user32.FindWindowExW.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_wchar_p, ctypes.c_wchar_p]
    user32.GetWindowThreadProcessId.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_ulong)]
    for _ in range(100):  # up to ~10 s for the window to appear
        hwnd = user32.FindWindowExW(None, None, "eng.Window", None)
        while hwnd:
            pid = ctypes.c_ulong(0)
            user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
            if viewer_pid is None or pid.value == viewer_pid:
                return hwnd
            hwnd = user32.FindWindowExW(None, hwnd, "eng.Window", None)
        time.sleep(0.1)
    return None


def wait_logged(live: list[str], needle: str, timeout: float) -> bool:
    """Polls the live log of a running viewer for `needle` instead of a fixed sleep. Gives up after `timeout` s, or when
    the viewer logged its last line (its frames are over)."""
    import time
    end = time.monotonic() + timeout
    while True:
        lines = list(live)
        if any(needle in line for line in lines):
            return True
        if time.monotonic() >= end or any(line.startswith("viewer: validation messages:") for line in lines):
            return False
        time.sleep(0.05)


def post_drop(path: Path) -> bool:
    """Posts WM_DROPFILES with an HDROP naming `path` to the viewer window. Windows only."""
    import ctypes
    import struct as st
    import time
    kernel32 = ctypes.windll.kernel32
    user32 = ctypes.windll.user32
    kernel32.GlobalAlloc.restype = ctypes.c_void_p
    kernel32.GlobalAlloc.argtypes = [ctypes.c_uint, ctypes.c_size_t]
    kernel32.GlobalLock.restype = ctypes.c_void_p
    kernel32.GlobalLock.argtypes = [ctypes.c_void_p]
    kernel32.GlobalUnlock.argtypes = [ctypes.c_void_p]
    user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
    hwnd = find_viewer_window()
    if not hwnd:
        print("drop: viewer window not found")
        return False
    # DROPFILES {DWORD pFiles; POINT pt; BOOL fNC; BOOL fWide} = 20 bytes, then the double-NUL-terminated UTF-16 list.
    files = (str(path.resolve()) + "\0\0").encode("utf-16-le")
    body = st.pack("<IiiII", 20, 10, 10, 0, 1) + files
    GMEM_MOVEABLE, GMEM_ZEROINIT = 0x0002, 0x0040
    h = kernel32.GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, len(body))
    ptr = kernel32.GlobalLock(h)
    if not h or not ptr:
        print("drop: GlobalAlloc / GlobalLock failed")
        return False
    ctypes.memmove(ptr, body, len(body))
    kernel32.GlobalUnlock(h)
    WM_DROPFILES = 0x0233
    if not user32.PostMessageW(hwnd, WM_DROPFILES, h, 0):
        print("drop: PostMessageW failed")
        return False
    print(f"drop: posted WM_DROPFILES {path}", flush=True)
    time.sleep(0.2)
    return True


def post_drag(x0: int, y0: int, x1: int, y1: int, fit: bool, right: bool = False, wheel: int = 0) -> bool:
    """Posts a left- (or right-) button drag (down at (x0, y0), moves to (x1, y1), up), optionally the F key, or (with
    `wheel` notches and no movement) WM_MOUSEWHEEL at (x0, y0). Windows only."""
    import ctypes
    import time
    user32 = ctypes.windll.user32
    user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
    hwnd = find_viewer_window()
    if not hwnd:
        print("drag: viewer window not found")
        return False
    time.sleep(0.3)
    WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, MK_LBUTTON = 0x0200, 0x0201, 0x0202, 0x0001
    WM_RBUTTONDOWN, WM_RBUTTONUP, MK_RBUTTON, WM_MOUSEWHEEL = 0x0204, 0x0205, 0x0002, 0x020A
    WM_KEYDOWN, WM_KEYUP = 0x0100, 0x0101
    if right:
        WM_LBUTTONDOWN, WM_LBUTTONUP, MK_LBUTTON = WM_RBUTTONDOWN, WM_RBUTTONUP, MK_RBUTTON

    def lp(x: int, y: int) -> int:
        return (y << 16) | (x & 0xFFFF)

    post_mouse_message(user32, hwnd, WM_MOUSEMOVE, 0, lp(x0, y0))
    time.sleep(0.1)
    if wheel:
        # wParam high word = signed wheel delta (120 per notch); lParam = screen coordinates (not used by the viewer)
        post_mouse_message(user32, hwnd, WM_MOUSEWHEEL, ((wheel * 120) & 0xFFFF) << 16, lp(x0, y0))
        time.sleep(0.2)
        print(f"wheel: posted {wheel} notch(es) at ({x0}, {y0})", flush=True)
        return True
    post_mouse_message(user32, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lp(x0, y0))
    time.sleep(0.1)
    for i in range(1, 7):
        post_mouse_message(user32, hwnd, WM_MOUSEMOVE, MK_LBUTTON, lp(x0 + (x1 - x0) * i // 6, y0 + (y1 - y0) * i // 6))
        time.sleep(0.05)
    post_mouse_message(user32, hwnd, WM_LBUTTONUP, 0, lp(x1, y1))
    time.sleep(0.2)
    if fit:
        user32.PostMessageW(hwnd, WM_KEYDOWN, ord("F"), 0)
        time.sleep(0.05)
        user32.PostMessageW(hwnd, WM_KEYUP, ord("F"), 0)
    print(f"drag: posted ({x0}, {y0}) -> ({x1}, {y1}){' + F' if fit else ''}", flush=True)
    return True


def post_mouse(steps: list[tuple[str, int, int]]) -> bool:
    """Posts left-button and pointer messages: ("move" | "down" | "up" | "leave", client x, y). Windows only."""
    import ctypes
    import time
    user32 = ctypes.windll.user32
    user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
    hwnd = find_viewer_window()
    if not hwnd:
        print("mouse: viewer window not found")
        return False
    WM = {"move": 0x0200, "down": 0x0201, "up": 0x0202, "leave": 0x02A3}
    held = 0
    for what, x, y in steps:
        held = {"down": 1, "up": 0}.get(what, held)  # MK_LBUTTON
        lp = 0 if what == "leave" else (y << 16) | (x & 0xFFFF)
        post_mouse_message(user32, hwnd, WM[what], held if what != "leave" else 0, lp)
        time.sleep(0.05)
    print("mouse: posted " + ", ".join(f"{w} ({x}, {y})" for w, x, y in steps), flush=True)
    return True


def post_key(vk: int) -> bool:
    """Posts WM_KEYDOWN / WM_KEYUP of virtual key `vk` to the viewer window. Windows only."""
    import ctypes
    import time
    user32 = ctypes.windll.user32
    user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
    hwnd = find_viewer_window()
    if not hwnd:
        print("key: viewer window not found")
        return False
    WM_KEYDOWN, WM_KEYUP = 0x0100, 0x0101
    user32.PostMessageW(hwnd, WM_KEYDOWN, vk, 0)
    time.sleep(0.05)
    user32.PostMessageW(hwnd, WM_KEYUP, vk, 0)
    time.sleep(0.2)
    print(f"key: posted vk 0x{vk:02x}", flush=True)
    return True


def post_chars(text: str) -> bool:
    """Posts `text` to the viewer window as WM_CHAR messages (one per character, no key-downs). Windows only."""
    import ctypes
    import time
    user32 = ctypes.windll.user32
    user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
    hwnd = find_viewer_window()
    if not hwnd:
        print("chars: viewer window not found")
        return False
    WM_CHAR = 0x0102
    for ch in text:
        user32.PostMessageW(hwnd, WM_CHAR, ord(ch), 0)
        time.sleep(0.03)
    time.sleep(0.2)
    print(f"chars: posted '{text}'", flush=True)
    return True


def run(cmd: list[str], during=None, live: list[str] | None = None) -> tuple[int | None, str]:
    """Runs the viewer; `during` is called once the viewer logged its first presented frame. `live`, when given, is
    the list the log lines are appended to while the viewer runs (a `during` can poll it)."""
    import threading
    global viewer_pid
    cmd = [cmd[0], "--marked-input", *cmd[1:]]
    print("run:", subprocess.list2cmdline(cmd), flush=True)
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8",
                            errors="replace")
    viewer_pid = proc.pid
    lines: list[str] = live if live is not None else []
    first = threading.Event()

    def reader():
        for line in proc.stdout:
            lines.append(line)
            if "first frame presented" in line:
                first.set()
        first.set()

    t = threading.Thread(target=reader, daemon=True)
    t.start()
    if during is not None:
        if not first.wait(TIMEOUT_S) or proc.poll() is not None or not during():
            print("FAIL: could not drive the running viewer")
    try:
        proc.wait(timeout=TIMEOUT_S)
    except subprocess.TimeoutExpired:
        print(f"HANG: viewer did not exit within {TIMEOUT_S} s (not killed): {subprocess.list2cmdline(cmd)}")
        return None, ""
    t.join(5)
    out = "".join(lines)
    sys.stdout.write(out)
    return proc.returncode, out


def pixel(png: Path, x: int, y: int) -> tuple[int, int, int, int]:
    w, h, px = decode_png(png.read_bytes())
    if not (0 <= x < w and 0 <= y < h):
        raise ValueError(f"probe ({x}, {y}) outside {w}x{h}")
    i = (y * w + x) * 4
    return tuple(px[i:i + 4])


BOX_PROBE = (400, 40)  # BoxAnimated inner box at t = 0.5 (fit camera, 800x600); background at t = 0, 1.0, 2.0
# Plan F5 Task 1: the inner box's top edge moves from y = 25 (t = 5/60) to y = 11 (t = 6/60 = 0.1) at x = 400 (fit
# camera, 800x600, blue background, panels off). Measured 2026-12-03 with the F4 viewer on vulkan and d3d11 alike:
# --time 0.1 (173, 129, 184) = --play --frames 6; --time 0.0833 (0, 0, 255) = --play --frames 5 (the background).
EDGE_PROBE = (400, 18)
# Plan F5 Task 1, viewer timeline: Animation panel widgets at 800x600 (panel at (460, 490), 100 % scaling), measured
# on a screenshot of the F4 viewer: Play button (467..503, 517..536), Loop checkbox (512..531, 517..536), time slider
# (468..681, 540..558; BoxAnimated duration 3.708 s: x 502 is about t = 0.5).
TIMELINE_LOOP = (521, 527)
TIMELINE_SLIDER_FROM = (560, 549)
TIMELINE_SLIDER_TO = (502, 549)
VK_SPACE = 0x20


def sample_model(name: str) -> Path:
    return REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models" / name / "glTF" / f"{name}.gltf"


def check_animation(check: str, base: list[str], work: Path) -> int:
    """Plan F4 Task 7 viewer checks (see the module docstring)."""
    def shot_run(name: str, args: list[str], during=None) -> tuple[int, Path | None]:
        shot = work / f"{name}.png"
        shot.unlink(missing_ok=True)
        rc, out = run(base + args + ["--screenshot", str(shot)], during=during)
        if backend_absent(rc, out):
            return SKIP, None
        if rc != 0 or "validation messages: 0" not in out:
            print(f"FAIL: {name}: exit {rc} (or validation messages)")
            return 1, None
        if check == "dragdrop_anim" and "viewer: dropped" not in out:
            print("FAIL: the viewer did not log the dropped file")
            return 1, None
        return 0, shot

    def diff(p: tuple, q: tuple) -> int:
        return sum(abs(p[c] - q[c]) for c in range(3))

    noui = ["--cvar", "r.Viewer.ShowUI=0"]
    blue = ["--cvar", "r.Background=Color", "--cvar", "r.Background.Color=0,0,1"]
    if check == "anim":
        box = str(sample_model("BoxAnimated"))
        shots = {}
        for name, args in (("t0.5", ["--frames", "30", "--time", "0.5"]), ("t2.0", ["--frames", "30", "--time", "2.0"]),
                           ("play60", ["--play", "--frames", "60"]), ("t1.0", ["--time", "1.0", "--frames", "1"]),
                           ("play30", ["--play", "--frames", "30"]), ("t0.5once", ["--time", "0.5", "--frames", "1"])):
            rc, shot = shot_run(name, [box, "--size", "800x600"] + noui + blue + args)
            if rc == SKIP:
                print("SKIP: backend not available on this machine (viewer exit 3)")
                return SKIP
            if rc:
                return 1
            shots[name] = pixel(shot, *BOX_PROBE)
            print(f"anim {name}: box probe {BOX_PROBE} = {shots[name]}")
        if diff(shots["t0.5"], shots["t2.0"]) < 60:
            print("FAIL: --time 0.5 and --time 2.0 look the same at the box probe")
            return 1
        for played, still in (("play60", "t1.0"), ("play30", "t0.5once")):
            if any(abs(shots[played][c] - shots[still][c]) > 2 for c in range(3)):
                print(f"FAIL: {played} differs from {still} at the box probe (> 2)")
                return 1
        if shots["play30"][2] >= 250 and shots["play30"][0] <= 5:
            print("FAIL: --play --frames 30 shows the background at the box probe (the box should be there at 0.5)")
            return 1
        # Plan F5 Task 1: one frame of the --play clock is visible at the box-edge probe.
        edge = {}
        for name, args in (("play6", ["--play", "--frames", "6"]), ("t0.1", ["--time", "0.1", "--frames", "1"]),
                           ("play5", ["--play", "--frames", "5"])):
            rc, shot = shot_run(f"edge_{name}", [box, "--size", "800x600"] + noui + blue + args)
            if rc:
                return rc
            edge[name] = pixel(shot, *EDGE_PROBE)
            print(f"anim {name}: edge probe {EDGE_PROBE} = {edge[name]}")
        if any(abs(edge["play6"][c] - edge["t0.1"][c]) > 2 for c in range(3)):
            print("FAIL: --play --frames 6 differs from --time 0.1 at the edge probe (> 2)")
            return 1
        if diff(edge["play5"], edge["t0.1"]) <= 10:
            print("FAIL: the control --play --frames 5 equals --time 0.1 at the edge probe (the probe cannot see one "
                  "frame)")
            return 1
        return 0
    if check == "timeline":
        return check_timeline(base, work, shot_run, blue)
    if check == "dragdrop_anim":
        rc, _ = shot_run("dragdrop_anim", [str(sample_model("BoxAnimated")), "--play", "--frames", "300", "--size",
                                           "800x600"], during=lambda: post_drop(sample_model("CesiumMan")))
        if rc == SKIP:
            print("SKIP: backend not available on this machine (viewer exit 3)")
        return rc
    # layers
    mk = _make_f04()
    rig = REPO / "tests" / "assets" / "f04" / "layered_rig.gltf"
    probes = layered_rig_probes(mk, rig, 600)
    shots = {}
    walk = ["--layer", "anim=walk,time=0.25"]
    for name, extra in (("walk", walk), ("layered", walk + ["--layer", "anim=attack,time=0.25,root=spine"])):
        rc, shot = shot_run(f"layers_{name}", [str(rig), "--size", "600x600", "--time", "0", "--frames", "10"] + noui +
                            extra)
        if rc == SKIP:
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc:
            return 1
        shots[name] = {k: pixel(shot, *p) for k, p in probes.items()}
        print(f"layers {name}: " + ", ".join(f"{k} {probes[k]} = {v}" for k, v in shots[name].items()))
    if diff(shots["walk"]["arm_L"], shots["layered"]["arm_L"]) < 60:
        print("FAIL: the layered rig does not differ from walk alone at the arm_L probe")
        return 1
    if any(abs(shots["walk"]["leg_L"][c] - shots["layered"]["leg_L"][c]) > 2 for c in range(3)):
        print("FAIL: the layered rig differs from walk alone at the leg_L probe (> 2)")
        return 1
    return 0


def check_timeline(base: list[str], work: Path, shot_run, blue: list[str]) -> int:
    """Plan F5 Task 1: Space toggles play, a slider drag scrubs and pauses, the Loop checkbox sets r.Animation.Loop."""
    import re
    import time
    box = str(sample_model("BoxAnimated"))

    def drive() -> bool:
        if not post_key(VK_SPACE):
            return False
        time.sleep(0.5)
        if not post_drag(*TIMELINE_SLIDER_FROM, *TIMELINE_SLIDER_TO, False):
            return False
        time.sleep(0.5)
        return post_click(*TIMELINE_LOOP)

    shot = work / "timeline.png"
    shot.unlink(missing_ok=True)
    # vsync on: 900 frames take ~15 s, the input lands in the middle of the run
    rc, out = run(base + [box, "--size", "800x600"] + blue + ["--time", "0", "--frames", "900", "--screenshot",
                                                                 str(shot)], during=drive)
    if backend_absent(rc, out):
        print("SKIP: backend not available on this machine (viewer exit 3)")
        return SKIP
    if rc != 0 or "validation messages: 0" not in out:
        print(f"FAIL: timeline run: exit {rc} (or validation messages)")
        return 1
    for needle in ("viewer: play", "[info] cvar r.Animation.Loop = 0 (Console)"):
        if needle not in out:
            print(f"FAIL: '{needle}' not in the viewer log")
            return 1
    scrubs = re.findall(r"viewer: scrub t=([0-9.eE+-]+)", out)
    if not scrubs:
        print("FAIL: 'viewer: scrub t=<s>' not in the viewer log")
        return 1
    if out.index("viewer: play") > out.index("viewer: scrub t="):
        print("FAIL: the scrub was logged before play")
        return 1
    t = scrubs[-1]
    print(f"timeline: scrubbed to t = {t}")
    got = pixel(shot, *BOX_PROBE)
    rc, still = shot_run("timeline_still", [box, "--size", "800x600"] + blue + ["--time", t, "--frames", "30"])
    if rc:
        return rc
    want = pixel(still, *BOX_PROBE)
    print(f"timeline: box probe {BOX_PROBE} after the scrub {got}, --time {t} {want}")
    if any(abs(got[c] - want[c]) > 2 for c in range(3)):
        print(f"FAIL: the scrubbed frame differs from --time {t} at the box probe (> 2): the scrub did not pause there")
        return 1
    if got[2] >= 250 and got[0] <= 5:
        print("FAIL: the box probe shows the background (pick a slider position where the box is at the probe)")
        return 1
    return 0


# Plan F5 Task 7: the shadow of the box on the wall of tests/assets/f03/lights/directional.gltf (fit camera, 1280x720,
# r.IBL.Intensity=0.3), between the left and right panel columns. Measured 2026-12-03 with the F5 Task 6 viewer on
# d3d11: (88, 92, 95) with shadows, (238, 234, 230) with r.Shadow.Enable=0.
SHADOW_PROBE = (730, 360)
# Plan F5 Task 7: the debug UI's tab bar in the CVar panel (window at (10, 320), 330 wide, 100 % display scaling): the
# tab centres and the widgets of the Scalability tab, measured on a screenshot of the F5 Task 7 viewer (800x600):
# tab bar y 371..389, ShadowQuality slider (18..168, 393..411), Save button (112..146, 578..596).
# Plan F6 Task 9: the sixth tab (Material) makes the tab bar shrink its tabs (ImGuiTabBarFlags_FittingPolicyShrink),
# and the selected tab keeps more width. Re-measured on screenshots of the F6 Task 9 viewer (800x600, MaterialsVariantsShoe)
# with CVars selected / with another tab selected: Scalability x 120..163 / 122..171, Capabilities 172..215 / 178..227,
# Material 272..315 / 282..330; the centres below are inside both.
TAB_SCALABILITY = (142, 380)
TAB_CAPABILITIES = (196, 380)
TAB_MATERIAL = (298, 380)
# Plan F6 Task 9, Material tab widgets (same screenshots): the variant combo (18..330, 393..411); its open list below it
# (default y 427, midnight 444, beach 461, street 478); the Clearcoat checkbox (19..35, 417..433).
MAT_COMBO = (170, 402)
MAT_COMBO_BEACH = (60, 461)
MAT_CLEARCOAT = (27, 425)
SCAL_SHADOW_LOW_END = (22, 402)  # the ShadowQuality slider's left (level 0) end
SCAL_SAVE = (129, 587)           # the "Save" button
# Inside the Capabilities table (the "IBL diffuse" row right of its name); with the tab closed the CVars tab's input
# box of r.Asset.MaxJointsPerSkin... is there (blue).
CAPTABLE_PROBE = (150, 494)
# Plan F16 Task 7, 800x600: the CVar panel's title bar, the Interact tab (only a scene with a graph has it), and a pixel of
# node 0 of click.gltf between the panels.
INTERACT_TITLE = (150, 330)
TAB_INTERACT = (312, 380)
INTERACT_START = (38, 402)  # the tab's "Start" button
NODE_PROBE = (400, 300)
VK_RETURN, VK_F1 = 0x0D, 0x70


def check_console(base: list[str], work: Path) -> int:
    """Plan F5 Task 7: the console sets r.Shadow.Enable 0 (see the module docstring)."""
    import time
    scene = REPO / "tests" / "assets" / "f03" / "lights" / "directional.gltf"
    user = work / "user"
    shutil.rmtree(user, ignore_errors=True)
    common = [str(scene), "--size", "1280x720", "--cvar", "r.IBL.Intensity=0.3", "--user-dir", str(user)]
    text = "r.Shadow.Enable 0"

    def drive() -> bool:
        if not post_key(VK_F1):
            return False
        time.sleep(0.3)
        if not post_chars(text):
            return False
        return post_key(VK_RETURN)

    px = {}
    for name, frames, during in (("still", "30", None), ("console", "900", drive)):
        shot = work / f"console_{name}.png"
        shot.unlink(missing_ok=True)
        rc, out = run(base + common + ["--frames", frames, "--screenshot", str(shot)], during=during)
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0 or "validation messages: 0" not in out:
            print(f"FAIL: {name}: exit {rc} (or validation messages)")
            return 1
        if name == "console":
            for needle in (f"viewer: console: {text}\n", "viewer: console> r.Shadow.Enable = 0 (Console)"):
                if needle not in out:
                    print(f"FAIL: '{needle.strip()}' not in the viewer log")
                    return 1
        px[name] = pixel(shot, *SHADOW_PROBE)
        print(f"console {name}: shadow probe {SHADOW_PROBE} = {px[name]}")
    if sum(px["still"][:3]) > 400:
        print("FAIL: the run without input is not shadowed at the probe")
        return 1
    if sum(px["console"][c] - px["still"][c] for c in range(3)) < 150:
        print("FAIL: the console's r.Shadow.Enable 0 did not remove the shadow at the probe")
        return 1
    return 0


def check_scalability(base: list[str], work: Path) -> int:
    """Plan F5 Task 7: the ShadowQuality slider, Save, and the next start at the saved level."""
    import time
    user = work / "user"
    shutil.rmtree(user, ignore_errors=True)

    def drive() -> bool:
        for p in (TAB_SCALABILITY, SCAL_SHADOW_LOW_END, SCAL_SAVE):
            if not post_click(*p):
                return False
            time.sleep(0.3)
        return True

    rc, out = run(base + ["--size", "800x600", "--frames", "900", "--user-dir", str(user)], during=drive)
    if backend_absent(rc, out):
        print("SKIP: backend not available on this machine (viewer exit 3)")
        return SKIP
    if rc != 0 or "validation messages: 0" not in out:
        print(f"FAIL: first run: exit {rc} (or validation messages)")
        return 1
    ini = user / "Engine.ini"
    for needle in ("viewer: sg ShadowQuality=0", f"viewer: saved {ini}"):
        if needle not in out:
            print(f"FAIL: '{needle}' not in the viewer log")
            return 1
    if not ini.is_file() or "sg.ShadowQuality=0\n" not in ini.read_text(encoding="utf-8"):
        print(f"FAIL: {ini} does not hold sg.ShadowQuality=0")
        return 1
    rc, out = run(base + ["--size", "800x600", "--frames", "30", "--user-dir", str(user)])
    if rc != 0 or "validation messages: 0" not in out:
        print(f"FAIL: second run: exit {rc} (or validation messages)")
        return 1
    if "[info] cvar sg.ShadowQuality = 0 (UserIni)" not in out:
        print("FAIL: the second run did not start at sg.ShadowQuality = 0 (UserIni)")
        return 1
    return 0


def check_captable(base: list[str], work: Path) -> int:
    """Plan F5 Task 7: the Capabilities tab opened by a click shows the table and logs its rows."""
    import re
    helmet = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models" / "DamagedHelmet" / "glTF-Binary" / \
        "DamagedHelmet.glb"
    px = {}
    for name, during in (("closed", None), ("open", lambda: post_click(*TAB_CAPABILITIES))):
        shot = work / f"captable_{name}.png"
        shot.unlink(missing_ok=True)
        rc, out = run(base + [str(helmet), "--size", "800x600", "--frames", "600", "--user-dir", str(work / "user"),
                              "--screenshot", str(shot)], during=during)
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0 or "validation messages: 0" not in out:
            print(f"FAIL: {name}: exit {rc} (or validation messages)")
            return 1
        px[name] = pixel(shot, *CAPTABLE_PROBE)
        print(f"captable {name}: probe {CAPTABLE_PROBE} = {px[name]}")
        if name == "open":
            m = re.findall(r"viewer: capabilities (\d+) rows", out)
            if not m:
                print("FAIL: 'viewer: capabilities <n> rows' not in the viewer log")
                return 1
            n = int(m[-1])
            rows = re.findall(r"^viewer: capability .+ \| (ON|FALLBACK|OFF) \| .*$", out, re.M)
            print(f"captable: {n} rows logged as the table size, {len(rows)} row lines")
            if n <= 0 or len(rows) < n or len(rows) % n:
                print("FAIL: the logged row lines do not match the table size")
                return 1
    if sum(abs(px["open"][c] - px["closed"][c]) for c in range(3)) < 60:
        print("FAIL: the panel area looks the same with the Capabilities tab open")
        return 1
    return 0


# Plan F6 Task 9: a point of the MaterialsVariantsShoe body (fit camera, 800x600, panels on), clear of the panels; it is
# blue with the default materials and changes with the "beach" variant (measured on the F6 Task 9 viewer screenshots).
MATERIAL_PROBE = (430, 330)


def check_material(base: list[str], work: Path) -> int:
    """Plan F6 Task 9: the Material tab's variant combo and a material switch (see the module docstring)."""
    shoe = sample_model("MaterialsVariantsShoe")
    clear = sample_model("ClearCoatTest")

    tab = (TAB_MATERIAL, "viewer: material tab shown")
    combo = (MAT_COMBO, "viewer: variant list open")
    beach = (MAT_COMBO_BEACH, "viewer: variant beach\n")
    clearcoat = (MAT_CLEARCOAT, "[info] cvar r.Material.Clearcoat = 0 (Console)")

    def clicks(live: list[str], steps) -> bool:
        """Each click is posted once (a second click would close the combo or set the checkbox back), and the next one
        only after the viewer logged the state the click leads to."""
        for point, needle in steps:
            if not post_click(*point):
                return False
            if not wait_logged(live, needle, 20.0):
                print(f"drive: '{needle.strip()}' not logged after the click at {point}")
                return False
        return True

    px = {}
    for name, scene, steps in (("still", shoe, ()), ("variant", shoe, (tab, combo, beach)),
                               ("clearcoat", clear, (tab, clearcoat))):
        live: list[str] = []
        shot = work / f"material_{name}.png"
        shot.unlink(missing_ok=True)
        rc, out = run(base + [str(scene), "--size", "800x600", "--frames", "1200" if steps else "600", "--user-dir",
                              str(work / "user"), "--screenshot", str(shot)],
                      during=(lambda: clicks(live, steps)) if steps else None, live=live)
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0 or "validation messages: 0" not in out:
            print(f"FAIL: {name}: exit {rc} (or validation messages)")
            return 1
        for _, needle in steps:
            if needle not in out:
                print(f"FAIL: {name}: '{needle.strip()}' not in the viewer log")
                return 1
        px[name] = pixel(shot, *MATERIAL_PROBE)
        print(f"material {name}: probe {MATERIAL_PROBE} = {px[name]}")
    d = sum(abs(px["variant"][c] - px["still"][c]) for c in range(3))
    if d <= 30:
        print(f"FAIL: the beach variant did not change the shoe at the probe (difference {d})")
        return 1
    return 0


def check_interact(base: list[str], work: Path) -> int:
    """Plan F16 Task 7: pointer, click, drag and the Interact tab on a behaviour graph (see the module docstring)."""
    scene = REPO / "tests" / "assets" / "f16" / "click.gltf"
    x, y = NODE_PROBE
    start = "viewer: interact start"
    select = "viewer: interact select"
    hover, away = "viewer: interact hover 0", "viewer: interact hover none"

    def wait_count(live: list[str], needle: str, count: int) -> bool:
        """Like wait_logged, for the `count`-th line that begins with `needle`."""
        import time
        end = time.monotonic() + 20.0
        while time.monotonic() < end:
            if sum(line.startswith(needle) for line in list(live)) >= count:
                return True
            time.sleep(0.05)
        print(f"drive: '{needle}' not logged {count} time(s)")
        return False

    def drive_click(live: list[str]) -> bool:
        return (wait_count(live, start, 1)
                and post_mouse([("move", *INTERACT_TITLE), ("down", *INTERACT_TITLE), ("up", *INTERACT_TITLE)])
                and post_mouse([("move", *TAB_INTERACT), ("down", *TAB_INTERACT), ("up", *TAB_INTERACT)])
                and wait_count(live, "viewer: interact tab shown", 1)
                and post_mouse([("move", x, y)]) and wait_count(live, hover, 1)
                and post_mouse([("move", *INTERACT_TITLE)]) and wait_count(live, away, 1)
                and post_mouse([("move", x, y)]) and wait_count(live, hover, 2)
                and post_mouse([("leave", 0, 0)]) and wait_count(live, away, 2)
                # away and back: the button comes up where it went down, but the pointer moved 40 pixels between them
                and post_mouse([("move", x, y), ("down", x, y), ("move", x, y + 20), ("move", x, y + 40),
                                ("move", x, y + 20), ("move", x, y), ("up", x, y)])
                and post_mouse([("move", x, y), ("down", x, y), ("move", x + 2, y + 2), ("up", x + 2, y + 2)])
                and wait_count(live, select, 1))

    def drive_drag(live: list[str]) -> bool:
        return (wait_count(live, start, 1) and post_mouse([("move", x, y - 20)]) and wait_count(live, hover, 1)
                and post_mouse([("down", x, y - 20)] + [("move", x, y - 20 + 10 * i) for i in range(1, 5)])
                and wait_count(live, away, 1)  # no pointer for the graph while the camera moves
                and post_mouse([("up", x, y + 20)]) and wait_count(live, hover, 2))

    def drive_off(live: list[str]) -> bool:
        return post_mouse([("move", x, y), ("down", x, y), ("up", x, y)])

    def drive_cap(live: list[str]) -> bool:
        # The click needs more work than the cap: the graph stops for good, and the tab can start it again.
        return (wait_count(live, start, 1) and post_mouse([("move", x, y), ("down", x, y), ("up", x, y)])
                and wait_count(live, "viewer: interact log 2 KHR_interactivity: the behaviour graph is stopped: ", 1)
                and wait_count(live, "viewer: interact stop", 1)
                and post_mouse([("move", *TAB_INTERACT), ("down", *TAB_INTERACT), ("up", *TAB_INTERACT)])
                and wait_count(live, "viewer: interact tab shown", 1)
                and post_mouse([("move", *INTERACT_START), ("down", *INTERACT_START), ("up", *INTERACT_START)])
                and wait_count(live, start, 2))

    images, logs = {}, {}
    for name, drive, extra in (("still", None, []), ("click", drive_click, []), ("drag", drive_drag, []),
                               ("off", drive_off, ["--no-interact"]),
                               ("cap", drive_cap, ["--cvar", "r.Interactivity.MaxWorkPerTick=1"])):
        live: list[str] = []
        driven = {"ok": drive is None}
        shot = work / f"interact_{name}.png"
        shot.unlink(missing_ok=True)

        def during(drive=drive, live=live, driven=driven) -> bool:
            driven["ok"] = drive(live)
            return driven["ok"]

        # vsync on: 900 frames take ~15 s, the input lands in the middle of the run
        rc, out = run(base + [str(scene), "--size", "800x600", "--frames", "1200" if drive else "120", "--user-dir",
                              str(work / "user"), "--screenshot", str(shot)] + extra,
                      during=during if drive else None, live=live)
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0 or "validation messages: 0" not in out:
            print(f"FAIL: {name}: exit {rc} (or validation messages)")
            return 1
        if not driven["ok"]:
            print(f"FAIL: {name}: the input had not the expected effect")
            return 1
        logs[name] = [line.rstrip() for line in out.splitlines() if line.startswith("viewer: interact")]
        images[name] = decode_png(shot.read_bytes())
        print(f"interact {name}: node 0 {NODE_PROBE} = {pixel(shot, *NODE_PROBE)}, {len(logs[name])} interact lines")

    # The free column between the panels: only the scene.
    def column(name: str) -> bytes:
        w, h, px = images[name]
        return b"".join(bytes(px[(row * w + 345) * 4:(row * w + 455) * 4]) for row in range(h))

    def probe(name: str) -> tuple:
        w, _, px = images[name]
        return tuple(px[(y * w + x) * 4:(y * w + x) * 4 + 3])

    selects = {name: sum(line.startswith(select) for line in lines) for name, lines in logs.items()}
    if selects != {"still": 0, "click": 1, "drag": 0, "off": 0, "cap": 1}:
        print(f"FAIL: '{select}' lines: {selects}")
        return 1
    if any(line.startswith("viewer: interact error") for lines in logs.values() for line in lines):
        print(f"FAIL: an 'interact error' line: {logs}")
        return 1
    if logs["still"] != [start] or logs["off"]:
        print(f"FAIL: unexpected interact lines: still {logs['still']}, --no-interact {logs['off']}")
        return 1
    tab = next(i for i, line in enumerate(logs["click"]) if line.startswith("viewer: interact tab shown"))
    if logs["click"][:tab] != [start]:
        print(f"FAIL: a click on a panel reached the graph: {logs['click'][:tab]}")
        return 1
    if probe("still")[0] - probe("still")[2] < 40 or probe("click")[2] - probe("click")[0] < 40:
        print("FAIL: the click did not turn node 0 from orange to blue")
        return 1
    if column("still") != column("off"):
        print("FAIL: --no-interact: the click changed the scene")
        return 1
    if column("still") == column("drag") or probe("drag")[2] > probe("drag")[0]:
        print("FAIL: the drag did not orbit, or it was a click")
        return 1
    return 0


def check_restart_pending(viewer: str, work: Path) -> int:
    """Plan F5 Task 7: a RequiresRestart cvar set from the console is pending, saved, and applied at the next start."""
    import time
    user = work / "user"
    shutil.rmtree(user, ignore_errors=True)
    text = "r.RHI.PreferredBackend d3d11"
    ini = user / "Engine.ini"
    live: list[str] = []

    def logged(needle: str, timeout: float) -> bool:
        """F6 Task 3 review: a posted Save click that had not landed after 0.3 s left Engine.ini unwritten once in a
        full ctest run."""
        return wait_logged(live, needle, timeout)

    def drive() -> bool:
        if not post_key(VK_F1):
            return False
        time.sleep(0.3)
        if not post_chars(text) or not post_key(VK_RETURN):
            return False
        # The console line is waited for, never retyped (a second Enter would run the command twice).
        if not logged(f"viewer: console: {text}", 10.0):
            print("drive: the console command was not logged within 10 s")
            return False
        # Scalability tab + Save, reposted until the save is logged and Engine.ini exists (both clicks are idempotent).
        for attempt in range(5):
            for p in (TAB_SCALABILITY, SCAL_SAVE):
                if not post_click(*p):
                    return False
                time.sleep(0.3)
            if logged("viewer: saved", 2.0) and ini.is_file():
                return True
            print(f"drive: Save not logged after attempt {attempt + 1}: reposting the clicks")
        return False

    rc, out = run([viewer, "--backend", "vulkan", "--size", "800x600", "--frames", "900", "--user-dir", str(user)],
                  during=drive, live=live)
    if backend_absent(rc, out):
        print("SKIP: backend not available on this machine (viewer exit 3)")
        return SKIP
    if rc != 0 or "validation messages: 0" not in out:
        print(f"FAIL: first run: exit {rc} (or validation messages)")
        return 1
    for needle in (f"viewer: console: {text}\n", "pending: r.RHI.PreferredBackend=d3d11",
                   "[info] viewer: backend vulkan:", "(wall clock, vulkan,"):
        if needle not in out:
            print(f"FAIL: '{needle.strip()}' not in the viewer log (the run must stay on vulkan)")
            return 1
    if not ini.is_file() or "r.RHI.PreferredBackend=d3d11\n" not in ini.read_text(encoding="utf-8"):
        print(f"FAIL: {ini} does not hold the pending r.RHI.PreferredBackend=d3d11")
        return 1
    rc, out = run([viewer, "--size", "800x600", "--frames", "30", "--user-dir", str(user)])
    if backend_absent(rc, out):
        print("SKIP: d3d11 not available on this machine (viewer exit 3)")
        return SKIP
    if rc != 0 or "[info] viewer: backend d3d11:" not in out:
        print(f"FAIL: second run without --backend: exit {rc}, or not started on d3d11 (r.RHI.PreferredBackend)")
        return 1
    return 0


def layered_rig_probes(mk, rig: Path, size: int) -> dict[str, tuple[int, int]]:
    """Fit-camera pixels of the middle of arm_L / leg_L (0.4 down their box) in walk's pose at t = 0.25: walk turns
    arm_L by -20 deg and leg_L by +30 deg about X (scripts/make_f04_assets.py layered_rig)."""
    import json
    import math
    doc = json.loads(rig.read_text(encoding="utf-8"))
    acc = doc["accessors"][doc["meshes"][0]["primitives"][0]["attributes"]["POSITION"]]
    worlds = {}
    for name, parent, t, _ in mk.RIG_BONES:
        b = worlds[mk.RIG_BONES[parent][0]] if parent >= 0 else (0.0, 0.0, 0.0)
        worlds[name] = tuple(b[k] + t[k] for k in range(3))
    out = {}
    for bone, deg in (("arm_L", -20.0), ("leg_L", 30.0)):
        a = math.radians(deg)
        j = worlds[bone]  # joint at rest; the local point (0, -0.4, 0) rotated about X by `a`
        p = (j[0], j[1] - 0.4 * math.cos(a), j[2] - 0.4 * math.sin(a))
        out[bone] = mk.fit_camera_pixel([(acc["min"], acc["max"])], p, size)
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--viewer", required=True)
    ap.add_argument("--backend", required=True)
    ap.add_argument("--check", required=True, choices=["frames", "resize", "ui", "click", "glb", "dragdrop", "orbit",
                                                       "anim", "dragdrop_anim", "layers", "timeline", "console",
                                                       "scalability", "captable", "restart_pending",
                                                       "material", "interact"])
    ap.add_argument("--work", required=True)
    a = ap.parse_args(argv)
    work = Path(a.work)
    work.mkdir(parents=True, exist_ok=True)
    base = [a.viewer, "--backend", a.backend]

    if a.check == "console":
        return check_console(base, work)
    if a.check == "scalability":
        return check_scalability(base, work)
    if a.check == "captable":
        return check_captable(base, work)
    if a.check == "material":
        return check_material(base, work)
    if a.check == "interact":
        return check_interact(base, work)
    if a.check == "restart_pending":
        return check_restart_pending(a.viewer, work)

    if a.check == "frames":
        shot = work / "çıktı klasörü" / "ekran görüntüsü.png"
        if shot.parent.exists():
            shutil.rmtree(shot.parent)
        rc, out = run(base + ["--frames", "120", "--size", "800x600", "--screenshot", str(shot)])
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0:
            print(f"FAIL: exit {rc}")
            return 1
        if not shot.is_file():
            print(f"FAIL: screenshot not written: {shot}")
            return 1
        got = pixel(shot, 400, 300)
        print(f"cube centre (400, 300) = {got}")
        if all(abs(got[c] - BACKGROUND[c]) <= 3 for c in range(3)):
            print("FAIL: the cube centre shows the background")
            return 1
        return 0

    if a.check in ("anim", "dragdrop_anim", "layers", "timeline"):
        return check_animation(a.check, base, work)

    if a.check == "orbit":
        helmet = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models" / "DamagedHelmet" / "glTF-Binary" / \
            "DamagedHelmet.glb"
        centres, tops = {}, {}
        for name, during in (("still", None), ("drag", lambda: post_drag(400, 450, 520, 450, False)),
                             ("dragfit", lambda: post_drag(400, 450, 520, 450, True)),
                             ("pan", lambda: post_drag(400, 450, 520, 450, False, right=True)),
                             ("zoom", lambda: post_drag(400, 450, 400, 450, False, wheel=-6))):
            shot = work / f"orbit_{name}.png"
            shot.unlink(missing_ok=True)
            rc, out = run(base + [str(helmet), "--frames", "240", "--size", "800x600", "--screenshot", str(shot),
                                  "--cvar", "r.Background=Color", "--cvar", "r.Background.Color=0,0,1"], during=during)
            if backend_absent(rc, out):
                print("SKIP: backend not available on this machine (viewer exit 3)")
                return SKIP
            if rc != 0 or "validation messages: 0" not in out:
                print(f"FAIL: {name}: exit {rc}")
                return 1
            centres[name] = pixel(shot, 400, 300)
            tops[name] = pixel(shot, 400, 160)  # the helmet's top edge region: zooming out leaves the background
            print(f"orbit {name}: centre (400, 300) = {centres[name]}, (400, 160) = {tops[name]}")
        diff = sum(abs(centres["drag"][c] - centres["still"][c]) for c in range(3))
        if diff < 30:
            print("FAIL: the drag did not rotate the camera (centre unchanged)")
            return 1
        if any(abs(centres["dragfit"][c] - centres["still"][c]) > 3 for c in range(3)):
            print("FAIL: F did not restore the fit camera")
            return 1
        # zoom keeps the orbit target at the centre: its effect is checked off-centre
        for name, what, px in (("pan", "the right drag did not pan", centres), ("zoom", "the wheel did not zoom", tops)):
            if sum(abs(px[name][c] - px["still"][c]) for c in range(3)) < 30:
                print(f"FAIL: {what} (centre unchanged)")
                return 1
        return 0

    if a.check in ("glb", "dragdrop"):
        helmet = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models" / "DamagedHelmet" / "glTF-Binary" / \
            "DamagedHelmet.glb"
        if not helmet.is_file():
            print(f"FAIL: {helmet} missing (run scripts/fetch_assets.py)")
            return 1
        shot = work / f"{a.check}.png"
        shot.unlink(missing_ok=True)
        blue = ["--cvar", "r.Background=Color", "--cvar", "r.Background.Color=0,0,1"]
        if a.check == "glb":
            rc, out = run(base + [str(helmet), "--frames", "120", "--size", "800x600", "--screenshot", str(shot)] + blue)
        else:
            rc, out = run(base + ["--frames", "300", "--size", "800x600", "--screenshot", str(shot)] + blue,
                          during=lambda: post_drop(helmet))
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0:
            print(f"FAIL: exit {rc}")
            return 1
        if "validation messages: 0" not in out:
            print("FAIL: 'validation messages: 0' not in the viewer log")
            return 1
        if a.check == "dragdrop" and "viewer: dropped" not in out:
            print("FAIL: the viewer did not log the dropped file")
            return 1
        centre, corner = pixel(shot, 400, 300), pixel(shot, 790, 590)
        print(f"{a.check}: centre (400, 300) = {centre}, corner (790, 590) = {corner}")
        if not (corner[0] <= 3 and corner[1] <= 3 and corner[2] >= 252):
            print("FAIL: the corner is not the glTF scene's background colour (0, 0, 255)")
            return 1
        if abs(centre[0] - corner[0]) + abs(centre[1] - corner[1]) + abs(centre[2] - corner[2]) < 60:
            print("FAIL: the centre shows the background, not the model")
            return 1
        return 0

    if a.check == "resize":
        rc, out = run(base + ["--script", "resize", "--frames", "60"])
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0:
            print(f"FAIL: exit {rc}")
            return 1
        for needle in ("script: client 800x600", "script: client 1x1", "script: minimised client 0x0",
                       "script: restored", "script: client 1280x720", "validation messages: 0"):
            if needle not in out:
                print(f"FAIL: '{needle}' not in the viewer log")
                return 1
        return 0

    if a.check == "click":
        shot = work / "click.png"
        shot.unlink(missing_ok=True)
        # vsync on: 600 frames take several seconds, the click lands in the middle of the run
        rc, out = run(base + ["--frames", "600", "--size", "800x600", "--screenshot", str(shot)],
                      during=lambda: post_click(*CHECKBOX))
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0:
            print(f"FAIL: exit {rc}")
            return 1
        got = pixel(shot, *UI_PROBE)
        print(f"after the click: probe {UI_PROBE} = {got} (background {BACKGROUND})")
        if not all(abs(got[c] - BACKGROUND[c]) <= 3 for c in range(3)):
            print("FAIL: the panels are still drawn: the click did not turn r.Viewer.ShowUI off")
            return 1
        return 0

    shots = {}
    for ui in (0, 1):
        shot = work / f"ui{ui}.png"
        shot.unlink(missing_ok=True)
        rc, out = run(base + ["--frames", "30", "--size", "800x600", "--cvar", f"r.Viewer.ShowUI={ui}",
                              "--screenshot", str(shot)])
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0:
            print(f"FAIL: ShowUI={ui}: exit {rc}")
            return 1
        shots[ui] = pixel(shot, *UI_PROBE)
        print(f"ShowUI={ui}: probe {UI_PROBE} = {shots[ui]}")
    if not all(abs(shots[0][c] - BACKGROUND[c]) <= 3 for c in range(3)):
        print("FAIL: with the UI off the probe is not the background")
        return 1
    if all(abs(shots[1][c] - BACKGROUND[c]) <= 3 for c in range(3)):
        print("FAIL: with the UI on the probe is still the background")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
