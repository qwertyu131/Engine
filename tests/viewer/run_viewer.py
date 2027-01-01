"""ctest driver of apps/viewer (plan F2 Task 6). Runs the viewer once or twice and checks the result.

Usage:
    python tests/viewer/run_viewer.py --viewer <exe> --backend vulkan|d3d11|d3d12|gles --check frames|resize|ui --work <dir>
                                      [--golden <exe>] [--shader-dir <dir>] [--script-input]

Input (plan F12 Task 10): on Windows as messages to the viewer's window, on X11 as real input of the X server
(drive_x11.py), on Wayland (ENG_WINDOW_SYSTEM=wayland), on macOS and with --script-input as --script actions of the viewer. The words
"posted" and "Win32" below are those of Windows.

Checks:
    frames  `--frames 120 --size 800x600 --screenshot "<work>/çıktı klasörü/ekran görüntüsü.png"` exits 0 within
            the timeout, the screenshot is written under that non-ASCII path with spaces, and its cube centre
            (400, 300) is not the background (51, 51, 51).
    resize  `--script resize --frames 60` exits 0 (validation errors would be exit 4); the log shows every
            script step with the client size the window really got, including 1x1 and minimised (0x0). On macOS the last
            height may be the one that the work area of the screen (in the log) leaves, instead of 720.
    ui      two runs with r.Viewer.ShowUI=0 / 1: the probe (200, 18) on the first panel's title bar (fixed
            position, where the cube never is) is the background with the UI off and differs from it with
            the UI on.
    backend_switch  plan F7 Task 6: CesiumMan paused at 0.6 s, the camera rotated by a posted drag, then vulkan -> d3d12 ->
            d3d11 -> vulkan (`--script switch:`, GPU-based validation on) with a screenshot before the first and after each
            switch: the first and the last are sha256-equal, each is within mean FLIP 0.02 of the first; GetWindowRect is
            the same before and after every switch; exit 0.
    backend_switch_variant  the same switches with variant 1 ("beach") of MaterialsVariantsShoe chosen in the Material tab.
    backend_switch_fail  `switch:d3d12` with a shader directory without dxil: back on vulkan, the reason logged, exit 0.
    backend_switch_async  plan F7 Task 10: without --frames the scene of a switch loads in the background (DamagedHelmet, vulkan
            -> d3d12): the new window renders at least one frame meanwhile; WM_CLOSE during that load ends the viewer, exit 0.
    own_window  plan F7 Task 3: two viewers are open; the click of `click` reaches the one the script drives (the
            eng.Window of its own process), the other one keeps its panels.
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
            = the helmet. Plan F7 Task 7: the file loads in the background ("viewer: loading", then "viewer: loaded ...
            after <n> frames" with n > 0). A second run drops ABeautifulGame.gltf and, while it loads, the helmet: the
            first load is cancelled and only the helmet is shown.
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
    splats    plan F6b Task 5: tests/assets/f06b/sh3.gltf (25 splats, SH degree 3; 800x600, panels on). Every run logs
            "viewer: splats 1 primitives, 25 splats". Against a run without input: dragging the SH degree slider of the
            Splats tab to 0 logs "[info] cvar r.Splat.SHDegree = 0 (Console)", unticking r.Splat.Enable logs
            "[info] cvar r.Splat.Enable = 0 (Console)", and each changes SPLATS_PROBE by > 30 (sum of RGB).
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
            Two more runs switch the backend: the running graph starts again, one that --no-interact kept off stays off.
    restart_pending  plan F5 Task 7: a vulkan run whose console sets `r.RHI.PreferredBackend d3d11` logs
            "pending: r.RHI.PreferredBackend=d3d11" and stays on vulkan; "Save" (Scalability tab) writes the pending
            value to <work>/user/Engine.ini, and a second run without --backend with that --user-dir starts on d3d11.
    compare  plan F8 Task 13: `--backend <A>,<B>` = a pair. `--compare <A>,<B> --compare-out <png>` (DamagedHelmet, 400x300,
            blue background): exit 0, a PNG of 800x300 with the model in both halves, and the FLIP value of the log is the one
            of `golden compare` on the halves (0 for a pair of the same backend). A run with the pair reversed has the same
            halves, reversed. With the pair vulkan,d3d11 also the errors: an unknown backend and an incomplete command line are
            exit 2, a backend that this build does not have (metal) is exit 3, and so is one that this machine does not have
            (vulkan with VK_DRIVER_FILES naming no driver; the loader ignores the variable in an elevated process, and then
            this case is not checked, which the log says).
    compare_window  plan F8 Task 13: the same pair without --compare-out: the window logs a FLIP value once the picture stands
            still, D switches the difference view, a drag turns the camera of both sides (another value), WM_CLOSE ends it.
    post     plan F8 Task 13: the Frame tab of the CVar panel (DamagedHelmet, 800x600): a click on r.TAA.Enable, a drag of
            r.ScreenPercentage to 25 and the choice of SSAO are logged by the cvar listener, and the tab logs the render size
            and the frame graph's numbers ("viewer: frame tab render 200x150 of 800x600, graph <p> passes, ...").
    script_input  plan F12 Task 9 (Windows and Linux): the input actions of --script, without a message to the window (Box.glb,
            r.Viewer.ShowUI=0). `drag:300,300,420,300@20;shot:<png>@40` turns the camera: more than 5 % of the pixels differ from
            the run without the drag, and also after `rightdrag:` and `wheel:` (Task 10), and `type:` writes into the console; a `key:F` after it fits the camera again: the image is that of the run without the drag.
            Panels are drawn, and a `click:` on the checkbox of r.Viewer.ShowUI takes them away. `drop:<Box.glb>@10` over the built-in cube logs
            what a real drop does. An unknown action, key or position is exit 2.
    audio    plan F17 Task 17: the Audio tab (only a build with ENG_AUDIO=ON; BoxAnimated, 800x600). No run opens a sound device or a
            microphone: ENG_AUDIO_NO_HARDWARE=1 for every viewer that this script starts. A --frames run without --audio has no line of
            the audio library. With --audio it logs the refusal "audio: hardware is blocked by ENG_AUDIO_NO_HARDWARE" without a click
            and goes on. An interactive run (neither option) has no line until its tab is clicked, then the same one. With au.Enable=0
            (no device, the clock runs) the tab is used: volume, mute, a file that is not there, a tone on the node, whose
            level shows (AUDIO_LEVEL) and which ends, and Record, which has no microphone: no "microphone OPEN", no file.
    audio_minimise  plan F17, closing batch before Task 10 (Windows): viewer_audio_test, the viewer on scripted devices
            (ScriptedMicrophone.cpp), so that its microphone can be open. Record, then the window is minimised: the microphone is
            closed and its recording is a whole WAV file; the sound of 3 s goes on to its end, neither cut nor held, before the
            window comes back; the window that comes back does not open the microphone again.
    upscaler plan F9 Task 10: the section "upscaler" of the Frame tab (DamagedHelmet, 1280x800). Closed, it asks for nothing. A
            click on it lists the five upscalers, each with its state and the provider or the true reason for this build
            (--sdks) and backend; DLSS is only "not checked", so NVIDIA's driver is not asked. The choice of FSR1, of the
            quality Performance and of FSR is logged as "viewer: upscaler=<kind> render=<w>x<h>".
    upscaler_dlss  plan F9 Task 10, only with the DLSS SDK: the button "Check DLSS" gives its version, and choosing DLSS
            shows NVIDIA's attribution. **This makes NVIDIA's driver contact NVIDIA.**
    compare_fsr, compare_dlss  plan F9 Task 10: `--backend <A>,<B>` = a pair; `--compare` with r.Upscaler.Mode set. Each side
            logs its render size and the provider, or the reason why the mode is off, and both show the model.
Every run on Windows has --marked-input: the viewer takes only the mouse messages that this script marks, so the real mouse
cursor may rest over its window. An unmarked move before each posted mouse message shows it.
A viewer that exits 3 AND logs "backend not available:" (device creation failed: the backend is absent on this
machine) gives exit 77 = ctest Skipped. Any other exit 3 (e.g. a tier rejection on a present backend) is a
failure (plan F3 Task 1).

A run that does not exit within the timeout is reported as a HANG with its command line, the last lines of its log, the CPU
time and the frames of its last second, and the test fails. Then this script ends that viewer, which it started itself, by its
handle: it would load the machine until the whole test run ends (plan F10 M1b). It ends no other process.
Exit code 0 = pass, 1 = fail. Stdlib only.
"""
from __future__ import annotations

import argparse
import contextlib
import importlib.util
import os
import shutil
import re
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
os.environ["ENG_AUDIO_NO_HARDWARE"] = "1"  # plan F17: no viewer that a test starts opens a sound device or a microphone
TIMEOUT_SCALE = int(os.environ.get("ENG_TEST_TIMEOUT_SCALE", "1"))  # cmake/TestTimeouts.cmake
TIMEOUT_S = 60 * TIMEOUT_SCALE
SKIP = 77
CHECKBOX = (27, 356)  # r.Viewer.ShowUI checkbox centre, client pixels (CVar panel at (10, 320))
BACKGROUND = (51, 51, 51)
UI_PROBE = (200, 18)  # title bar of the Device panel (near black; the background is (51, 51, 51))


def _run_golden():
    spec = importlib.util.spec_from_file_location("run_golden", REPO / "scripts" / "run_golden.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["run_golden"] = mod  # its dataclasses need the module registered
    spec.loader.exec_module(mod)
    return mod


_golden = _run_golden()
decode_png = _golden.decode_png


def pinned(cmd: list[str]) -> list[str]:
    """`cmd` with the F8 pins (plan F8 Task 1: tests/golden/f08/pins.json) before its own arguments, so the probes and the
    timing checks written before F8 see the renders they were made for; a --cvar of `cmd` comes later and wins."""
    pins = [a for pin in _golden.load_pins(_golden.PINS_FILE, added=True) for a in ("--cvar", pin)]
    return [cmd[0], *pins, *cmd[1:]]


def _make_f04():
    spec = importlib.util.spec_from_file_location("make_f04_assets", REPO / "scripts" / "make_f04_assets.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


BACKEND_ABSENT = "backend not available:"  # the viewer's device-creation message for an absent backend


def backend_absent(rc: int | None, out: str) -> bool:
    """True only for the absent-backend exit: exit 3 with the backend-absent text."""
    return rc == 3 and BACKEND_ABSENT in out


_viewer_pid: int | None = None  # process id of the viewer the running check drives (set by run() / drive_viewer())


def drive_viewer(pid: int | None) -> None:
    """Selects the process whose window the post_* helpers use."""
    global _viewer_pid
    _viewer_pid = pid


_viewer_log: list[str] = []  # the log lines of that viewer so far (set by run())

# The viewer takes only the mouse messages whose wParam has this bit when it runs with --marked-input (Window.h,
# WindowDesc::markedMouseOnly), so the real mouse cursor over its window changes nothing.
MOUSE_MARK = 1 << 32
STRAY = (774, 523)  # where a real cursor could rest: on no control and no node that a check uses


def post_mouse_message(user32, hwnd, msg: int, wp: int, lp: int) -> bool:
    """Posts one mouse message of a check. An unmarked move to STRAY goes before it, like one of a real cursor that rests
    there: every check also shows that such a move has no effect."""
    user32.PostMessageW(hwnd, 0x0200, wp & 1, (STRAY[1] << 16) | STRAY[0])
    return bool(user32.PostMessageW(hwnd, msg, wp | MOUSE_MARK, lp))


def post_message(user32, hwnd, msg: int, wp: int, lp: int) -> bool:
    """Posts one message; a mouse message (WM_MOUSEFIRST .. WM_MOUSELAST, WM_MOUSELEAVE) with the mark."""
    if 0x0200 <= msg <= 0x020E or msg == 0x02A3:
        return post_mouse_message(user32, hwnd, msg, wp, lp)
    return bool(user32.PostMessageW(hwnd, msg, wp, lp))


# A driver finds the window of a running viewer, reads its frame counter and sends it input: Win32Driver, and X11Driver of
# drive_x11.py. ScriptDriver has no window. An input event is a tuple:
#   ("move" | "down" | "up" | "right down" | "right up" | "leave", client x, y), ("wheel", x, y, notches),
#   ("key", name of eng::platform::Key, down), ("char", character)
class Win32Driver:
    """Window messages, posted to the window of the viewer's process."""
    marked_input = True  # the viewer gets --marked-input
    KEYS = {"Enter": 0x0D, "Space": 0x20, "F": ord("F"), "F1": 0x70, "F12": 0x7B}
    POINTER = {"move": 0x0200, "down": 0x0201, "up": 0x0202, "right down": 0x0204, "right up": 0x0205}

    @staticmethod
    def _user32():
        import ctypes
        user32 = ctypes.WinDLL("user32")
        user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
        return user32

    def windows(self, pid: int) -> list[int]:
        """The top-level viewer windows (class eng.Window) of process `pid`."""
        import ctypes
        from ctypes import wintypes
        user32 = ctypes.WinDLL("user32")
        enum_proc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        user32.EnumWindows.argtypes = [enum_proc, wintypes.LPARAM]
        user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
        user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
        found: list[int] = []

        def visit(hwnd, _):
            owner = wintypes.DWORD()
            user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
            if owner.value == pid:
                name = ctypes.create_unicode_buffer(64)
                user32.GetClassNameW(hwnd, name, len(name))
                if name.value == "eng.Window":
                    found.append(hwnd)
            return True

        user32.EnumWindows(enum_proc(visit), 0)
        return found

    def frames(self, hwnd: int) -> int:
        """The window property that apps/viewer counts its frames in."""
        import ctypes
        user32 = ctypes.WinDLL("user32")
        user32.GetPropW.argtypes = [ctypes.c_void_p, ctypes.c_wchar_p]
        user32.GetPropW.restype = ctypes.c_void_p
        return user32.GetPropW(hwnd, "eng.Viewer.Frames") or 0

    def send(self, hwnd: int, event: tuple, held: int) -> bool:
        """`held`: the mouse buttons that are down after the event, 1 = left, 2 = right (MK_LBUTTON, MK_RBUTTON)."""
        kind, *a = event
        if kind == "key":
            message = (0x0100 if a[1] else 0x0101, self.KEYS[a[0]], 0)
        elif kind == "char":
            message = (0x0102, ord(a[0]), 0)
        elif kind == "leave":
            message = (0x02A3, 0, 0)
        elif kind == "wheel":
            # wParam high word = signed wheel delta (120 per notch); lParam = screen coordinates (not used by the viewer)
            message = (0x020A, ((a[2] * 120) & 0xFFFF) << 16, (a[1] << 16) | (a[0] & 0xFFFF))
        else:
            message = (self.POINTER[kind], held, (a[1] << 16) | (a[0] & 0xFFFF))
        return post_message(self._user32(), hwnd, *message)

    def close(self, hwnd: int) -> bool:
        return post_message(self._user32(), hwnd, 0x0010, 0, 0)  # WM_CLOSE

    def minimise(self, hwnd: int, on: bool) -> None:
        """Minimises the window or brings it back; the window of the user keeps the focus."""
        import ctypes
        user32 = ctypes.WinDLL("user32")
        user32.ShowWindowAsync.argtypes = [ctypes.c_void_p, ctypes.c_int]
        user32.ShowWindowAsync(hwnd, 7 if on else 4)  # SW_SHOWMINNOACTIVE, SW_SHOWNOACTIVATE

    def drop(self, hwnd: int, path: Path) -> bool:
        """WM_DROPFILES with an HDROP naming `path`."""
        import ctypes
        import struct as st
        kernel32 = ctypes.WinDLL("kernel32")
        kernel32.GlobalAlloc.restype = ctypes.c_void_p
        kernel32.GlobalAlloc.argtypes = [ctypes.c_uint, ctypes.c_size_t]
        kernel32.GlobalLock.restype = ctypes.c_void_p
        kernel32.GlobalLock.argtypes = [ctypes.c_void_p]
        kernel32.GlobalUnlock.argtypes = [ctypes.c_void_p]
        # DROPFILES {DWORD pFiles; POINT pt; BOOL fNC; BOOL fWide} = 20 bytes, then the double-NUL-terminated UTF-16 list.
        files = (str(path) + "\0\0").encode("utf-16-le")
        body = st.pack("<IiiII", 20, 10, 10, 0, 1) + files
        GMEM_MOVEABLE, GMEM_ZEROINIT = 0x0002, 0x0040
        h = kernel32.GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, len(body))
        ptr = kernel32.GlobalLock(h)
        if not h or not ptr:
            print("drop: GlobalAlloc / GlobalLock failed")
            return False
        ctypes.memmove(ptr, body, len(body))
        kernel32.GlobalUnlock(h)
        return post_message(self._user32(), hwnd, 0x0233, h, 0)


def _native_driver():
    if sys.platform == "win32":
        return Win32Driver()
    if sys.platform == "darwin":
        return None
    spec = importlib.util.spec_from_file_location("drive_x11", Path(__file__).with_name("drive_x11.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.X11Driver()


_driver = _native_driver()


class ScriptDriver:
    """Input without a window (plan F12 Task 10): what a check does while the viewer runs becomes --script actions, before the
    viewer starts. The log lines that the check waits for are looked for when it has ended. For Wayland, where no other
    client can send input, for macOS, where that needs a permission of the user, and for dropped files on Linux."""
    FIRST_FRAME = 5
    PAUSE = 2  # frames between two actions: as wait_frames

    def __init__(self):
        self.actions: list[str] = []
        self.awaited: list[str] = []
        self.frame = self.FIRST_FRAME

    def add(self, action: str, frames: int) -> bool:
        """`action` begins at the next free frame and has one event in each of `frames` frames."""
        self.actions.append(f"{action}@{self.frame}")
        print(f"script: {self.actions[-1]}", flush=True)
        self.frame += frames + self.PAUSE
        return True


MACOS = sys.platform == "darwin"
TITLE_BAR = 40  # points: the highest title bar that --check resize accepts on macOS
WAYLAND = sys.platform not in ("win32", "darwin") and os.environ.get("ENG_WINDOW_SYSTEM") == "wayland"
_NO_DRIVER = "on macOS this script cannot find a window or send it input"
NEEDS_WINDOW = {"own_window": _NO_DRIVER, "compare_window": _NO_DRIVER} if MACOS else {
    "own_window": "on Wayland nobody but the compositor can find a window or send it input",
    "compare_window": "the window of --compare is an X11 window"}
use_script = False  # --script-input, or a window that no driver reaches: Wayland, macOS (main)
_script: ScriptDriver | None = None  # while run() makes the script of a check


def viewer_windows(pid: int) -> list[int]:
    """The windows of the viewer process `pid`."""
    return _driver.windows(pid)


def find_viewer_window(pid: int | None = None) -> int | None:
    """The window of the viewer process `pid` (default: the one this script started last), never another viewer's:
    several lanes and tests may have one open."""
    import time
    pid = _viewer_pid if pid is None else pid
    if pid is None:
        print("find_viewer_window: no viewer started")
        return None
    for _ in range(100):  # up to ~10 s for the window to appear
        windows = viewer_windows(pid)
        if windows:
            return windows[0]
        time.sleep(0.1)
    return None


WAIT_S = 30.0 * TIMEOUT_SCALE  # bound of every wait for the running viewer


def presented_frames(hwnd: int) -> int:
    """The frames the viewer of window `hwnd` has presented (0: none yet, or the window is gone)."""
    return _driver.frames(hwnd)


def wait_until(reached, what: str, timeout: float = WAIT_S) -> bool:
    """Polls `reached()` until it is true; False (and a message) after `timeout` seconds."""
    import time
    end = time.monotonic() + timeout
    while not reached():
        if time.monotonic() > end:
            print(f"wait: no {what} within {timeout:g} s", flush=True)
            return False
        time.sleep(0.005)
    return True


def wait_frames(hwnd: int, n: int = 2) -> bool:
    """Waits until the viewer has presented `n` more frames. The viewer polls its messages at the start of a frame, so a
    message posted before the call is handled after 2 (the first one may have polled already)."""
    start = presented_frames(hwnd)
    return wait_until(lambda: presented_frames(hwnd) >= start + n, f"{n} more frames (after {start})")


def wait_log(needle: str, timeout: float = WAIT_S) -> bool:
    """Waits until the running viewer has logged a line with `needle`."""
    if _script:
        _script.awaited.append(needle)
        return True
    return wait_until(lambda: any(needle in line for line in list(_viewer_log)), f"'{needle}' in the viewer log", timeout)


def post_steps(hwnd: int, events, what: str) -> bool:
    """Sends input events (Win32Driver) one after another; each is handled by a frame before the next one is sent."""
    held = 0
    for event in events:
        held = {"down": 1, "right down": 2, "up": 0, "right up": 0, "leave": 0}.get(event[0], held)
        if not _driver.send(hwnd, event, held):
            print(f"{what}: the input was not sent", flush=True)
            return False
        if not wait_frames(hwnd):
            return False
    return True


def post_close() -> bool:
    """Closes the viewer window as its close button does: the end of a run without --frames."""
    hwnd = find_viewer_window()
    if not hwnd or not _driver.close(hwnd):
        print("close: viewer window not found, or the message was not sent")
        return False
    print("close: asked the window to close", flush=True)
    return True


def post_events(events, what: str) -> bool:
    """post_steps to the window of the running viewer."""
    hwnd = find_viewer_window()
    if not hwnd:
        print(f"{what}: viewer window not found")
        return False
    return post_steps(hwnd, events, what)


def post_click(x: int, y: int) -> bool:
    """Moves to client (x, y) and clicks the left button."""
    if _script:
        return _script.add(f"click:{x},{y}", 3)
    if not post_events((("move", x, y), ("down", x, y), ("up", x, y)), "click"):
        return False
    print(f"click: posted at ({x}, {y})", flush=True)
    return True


def post_drop(path: Path) -> bool:
    """Drops the file `path` onto the viewer window."""
    path = path.resolve()
    if _script:
        return _script.add(f"drop:{path}", 1) and wait_log("viewer: dropped")
    hwnd = find_viewer_window()
    if not hwnd or not _driver.drop(hwnd, path):
        print("drop: viewer window not found, or the message was not sent")
        return False
    print(f"drop: posted {path}", flush=True)
    return wait_log("viewer: dropped")


def post_drag(x0: int, y0: int, x1: int, y1: int, fit: bool, right: bool = False, wheel: int = 0) -> bool:
    """A left- (or right-) button drag (down at (x0, y0), moves to (x1, y1), up), optionally the F key, or (with `wheel`
    notches and no movement) the wheel at (x0, y0)."""
    if _script:
        if wheel:
            return _script.add(f"wheel:{x0},{y0},{wheel}", 2)
        return _script.add(f"{'rightdrag' if right else 'drag'}:{x0},{y0},{x1},{y1}", 9) and (not fit or post_key("F"))
    steps = [("move", x0, y0)]
    if wheel:
        if not post_events([*steps, ("wheel", x0, y0, wheel)], "wheel"):
            return False
        print(f"wheel: posted {wheel} notch(es) at ({x0}, {y0})", flush=True)
        return True
    button = "right " if right else ""
    steps.append((button + "down", x0, y0))
    steps += [("move", x0 + (x1 - x0) * i // 6, y0 + (y1 - y0) * i // 6) for i in range(1, 7)]
    steps.append((button + "up", x1, y1))
    if fit:
        steps += [("key", "F", True), ("key", "F", False)]
    if not post_events(steps, "drag"):
        return False
    print(f"drag: posted ({x0}, {y0}) -> ({x1}, {y1}){' + F' if fit else ''}", flush=True)
    return True


def post_mouse(steps: list[tuple[str, int, int]]) -> bool:
    """Left-button and pointer events: ("move" | "down" | "up" | "leave", client x, y)."""
    if not post_events(steps, "mouse"):
        return False
    print("mouse: posted " + ", ".join(f"{w} ({x}, {y})" for w, x, y in steps), flush=True)
    return True


def post_key(name: str) -> bool:
    """Presses and releases the key `name` (eng::platform::Key)."""
    if _script:
        return _script.add(f"key:{name}", 2)
    if not post_events((("key", name, True), ("key", name, False)), "key"):
        return False
    print(f"key: posted {name}", flush=True)
    return True


def post_chars(text: str) -> bool:
    """Types `text`. On Windows as WM_CHAR messages (one per character, no key-downs)."""
    if _script:
        return _script.add(f"type:{text}", len(text))
    if not post_events([("char", ch) for ch in text], "chars"):
        return False
    print(f"chars: posted '{text}'", flush=True)
    return True


def drop_log_error(out: str, dropped: Path, replaced: Path | None = None) -> str | None:
    """What the viewer log lacks for a file dropped onto the window (plan F7 Task 7), None when it is complete.
    `replaced`: a file dropped just before, whose load `dropped` must have cancelled."""
    path = str(dropped.resolve())
    for line in ("dropped", "loading"):
        if f"viewer: {line} {path}\n" not in out:
            return f"no 'viewer: {line} {path}'"
    loaded = re.search(r"viewer: loaded " + re.escape(path) + r" after (\d+) frames", out)
    if not loaded:
        return f"no 'viewer: loaded {path} after <n> frames'"
    if int(loaded.group(1)) < 1:
        return "no frame was rendered while the file loaded"
    if replaced:
        old = str(replaced.resolve())
        if f"viewer: cancelled loading {old}\n" not in out:
            return f"no 'viewer: cancelled loading {old}'"
        if f"viewer: loaded {old}" in out:
            return f"the cancelled {old} was shown"
    return None


def settle(n: int = 5) -> bool:
    """Lets the panels take over the last input (a combo opens, a tab is selected, an input box gets the focus)."""
    if _script:
        _script.frame += n
        return True
    hwnd = find_viewer_window()
    return hwnd is not None and wait_frames(hwnd, n)


HANG_LINES = 40  # of the log of a viewer that does not exit


def cpu_seconds(proc: subprocess.Popen) -> float | None:
    """The CPU time that the child has used so far, kernel and user; None = not known. Windows only."""
    if sys.platform != "win32":
        return None
    import ctypes
    from ctypes import wintypes
    kernel32 = ctypes.WinDLL("kernel32")
    kernel32.GetProcessTimes.argtypes = [wintypes.HANDLE, *[ctypes.POINTER(ctypes.c_uint64)] * 4]
    created, exited, kernel, user = (ctypes.c_uint64() for _ in range(4))
    if not kernel32.GetProcessTimes(int(proc._handle), *map(ctypes.byref, (created, exited, kernel, user))):
        return None
    return (kernel.value + user.value) / 1e7


def end_hung(proc: subprocess.Popen, lines: list[str], what: str) -> None:
    """Reports a viewer that did not exit: the last lines of its log, and whether it still works or only waits. Then ends it.
    `proc` is a child of this script; its handle, not its process id, names it."""
    import time

    def state() -> tuple[float, float | None, int]:
        frames = max(map(presented_frames, viewer_windows(proc.pid)), default=0) if sys.platform == "win32" else 0
        return time.monotonic(), cpu_seconds(proc), frames

    print(f"HANG: {what}")
    print(f"HANG: the last lines of its log ({len(lines)} in all):\n" + "".join(lines[-HANG_LINES:]))
    before = state()
    with contextlib.suppress(subprocess.TimeoutExpired):
        proc.wait(timeout=1)
    after = state()
    seconds = after[0] - before[0]
    if before[1] is None or after[1] is None:
        print(f"HANG: process {proc.pid}: CPU time not known")
    else:
        print(f"HANG: process {proc.pid} used {after[1] - before[1]:.2f} s of CPU time in the last {seconds:.1f} s "
              f"({after[1]:.2f} s in all)")
    print(f"HANG: it has presented {after[2]} frames, {after[2] - before[2]} of them in the last {seconds:.1f} s")
    proc.kill()
    try:
        print(f"HANG: process {proc.pid} ended by this script (exit {proc.wait(timeout=30)})", flush=True)
    except subprocess.TimeoutExpired as e:
        print(f"HANG: process {proc.pid} could not be ended: {e}", flush=True)


def run(cmd: list[str], during=None, env: dict[str, str] | None = None) -> tuple[int | None, str]:
    """Runs the viewer; `during` is called once the viewer logged its first presented frame (it can
    wait for the frame counter, wait_frames, or for a log line, wait_log). With `use_script` it is called before the start
    and makes a script (ScriptDriver); a log line that it waits for and that never comes is then exit code 1.
    `env` adds environment variables."""
    import threading
    script = ScriptDriver() if use_script and during is not None else None
    if script:
        global _script
        _script = script
        try:
            during()
        finally:
            _script = None
        frames = int(cmd[cmd.index("--frames") + 1]) if "--frames" in cmd else None
        if frames is not None and script.frame > frames:  # the viewer would drop the last input without a word
            print(f"FAIL: the script needs {script.frame} frames, the viewer draws {frames}")
            return 1, ""
        cmd, during = [*cmd, "--script", ";".join(script.actions)], None
    if _driver and _driver.marked_input:
        cmd = [cmd[0], "--marked-input", *cmd[1:]]
    print("run:", subprocess.list2cmdline(cmd), flush=True)
    proc = subprocess.Popen(pinned(cmd), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8",
                            errors="replace", env={**os.environ, **env} if env else None)
    drive_viewer(proc.pid)
    lines: list[str] = []
    global _viewer_log
    _viewer_log = lines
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
        end_hung(proc, lines, f"viewer did not exit within {TIMEOUT_S} s: {subprocess.list2cmdline(cmd)}")
        return None, ""
    t.join(5)
    out = "".join(lines)
    sys.stdout.write(out)
    missing = [needle for needle in script.awaited if needle not in out] if script else []
    if missing and proc.returncode == 0:
        print(f"FAIL: not in the viewer log: {missing}")
        return 1, out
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
    box = str(sample_model("BoxAnimated"))

    def drive() -> bool:
        return (post_key("Space") and wait_log("viewer: play") and
                post_drag(*TIMELINE_SLIDER_FROM, *TIMELINE_SLIDER_TO, False) and wait_log("viewer: scrub t=") and
                post_click(*TIMELINE_LOOP) and wait_log("cvar r.Animation.Loop = 0"))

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


def check_console(base: list[str], work: Path) -> int:
    """Plan F5 Task 7: the console sets r.Shadow.Enable 0 (see the module docstring)."""
    scene = REPO / "tests" / "assets" / "f03" / "lights" / "directional.gltf"
    user = work / "user"
    shutil.rmtree(user, ignore_errors=True)
    common = [str(scene), "--size", "1280x720", "--cvar", "r.IBL.Intensity=0.3", "--user-dir", str(user)]
    text = "r.Shadow.Enable 0"

    def drive() -> bool:
        return (post_key("F1") and settle() and post_chars(text) and post_key("Enter") and
                wait_log(f"viewer: console: {text}"))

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
    user = work / "user"
    shutil.rmtree(user, ignore_errors=True)

    def drive() -> bool:
        for p in (TAB_SCALABILITY, SCAL_SHADOW_LOW_END, SCAL_SAVE):
            if not post_click(*p) or not settle():
                return False
        return wait_log("viewer: saved")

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

    def clicks(steps) -> bool:
        """Each click is posted once (a second click would close the combo or set the checkbox back), and the next one
        only after the viewer logged the state the click leads to."""
        for point, needle in steps:
            if not post_click(*point):
                return False
            if not wait_log(needle, 20.0):
                print(f"drive: '{needle.strip()}' not logged after the click at {point}")
                return False
        return True

    px = {}
    for name, scene, steps in (("still", shoe, ()), ("variant", shoe, (tab, combo, beach)),
                               ("clearcoat", clear, (tab, clearcoat))):
        shot = work / f"material_{name}.png"
        shot.unlink(missing_ok=True)
        rc, out = run(base + [str(scene), "--size", "800x600", "--frames", "1200" if steps else "600", "--user-dir",
                              str(work / "user"), "--screenshot", str(shot)],
                      during=(lambda: clicks(steps)) if steps else None)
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


def window_rect(hwnd: int) -> tuple[int, int, int, int] | None:
    """GetWindowRect (outer rectangle, screen pixels); None when the window is gone."""
    import ctypes
    from ctypes import wintypes
    user32 = ctypes.WinDLL("user32")
    user32.GetWindowRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
    r = wintypes.RECT()
    return (r.left, r.top, r.right, r.bottom) if user32.GetWindowRect(hwnd, ctypes.byref(r)) else None


def rect_after(log: str) -> tuple[int, int, int, int] | None:
    """The viewer's window rectangle once it logged `log` (the switch replaces the window)."""
    found: list[tuple[int, int, int, int]] = []

    def seen() -> bool:
        for hwnd in viewer_windows(_viewer_pid):
            if (r := window_rect(hwnd)) is not None:
                found.append(r)
        return bool(found)

    return found[-1] if wait_log(log, TIMEOUT_S) and wait_until(seen, "viewer window") else None


def mean_flip(golden: str, a: Path, b: Path) -> float | None:
    """The mean FLIP of two PNGs (`golden compare`)."""
    import json
    out = a.with_suffix(".flip.json")
    out.unlink(missing_ok=True)
    p = subprocess.run([golden, "compare", "--test", str(a), "--ref", str(b), "--out-diff", str(a.with_suffix(".diff.png")),
                        "--threshold-flip", "1", "--json", str(out)], capture_output=True, text=True, encoding="utf-8",
                       errors="replace")
    if p.returncode != 0 or not out.is_file():
        print(f"golden compare failed (exit {p.returncode}): {p.stdout}{p.stderr}")
        return None
    return json.loads(out.read_text(encoding="utf-8"))["flipMean"]


# Plan F7 Task 6: frames of the switches; the first shot is taken after the posted input (frame counter, SWITCH_READY).
SWITCH_ORDER = ("vulkan", "d3d12", "d3d11", "vulkan")
SWITCH_FIRST_SHOT = 400
SWITCH_STEP = 60
SWITCH_MAX_FLIP = 0.02


def switch_run(viewer: str, work: Path, scene: Path, extra: list[str], post) -> tuple[int, dict[str, Path], str]:
    """vulkan -> d3d12 -> d3d11 -> vulkan with a screenshot before the first and after each switch; `post()` drives the
    viewer before the first screenshot. (exit code 0 / 1 / SKIP, shots by "<n>_<backend>", log)."""
    shots = {f"{i}_{b}": work / f"switch_{i}_{b}.png" for i, b in enumerate(SWITCH_ORDER)}
    args: list[str] = []
    for i, (name, shot) in enumerate(shots.items()):
        shot.unlink(missing_ok=True)
        if i:
            args += ["--script", f"switch:{SWITCH_ORDER[i]}@{SWITCH_FIRST_SHOT + i * SWITCH_STEP - SWITCH_STEP // 2}"]
        args += ["--script", f"shot:{shot}@{SWITCH_FIRST_SHOT + i * SWITCH_STEP}"]
    rects: list = []

    def drive() -> bool:
        if not post():
            return False
        hwnd = find_viewer_window()
        if presented_frames(hwnd) >= SWITCH_FIRST_SHOT:
            print(f"drive: the input took {presented_frames(hwnd)} frames, the first screenshot is frame {SWITCH_FIRST_SHOT}")
            return False
        rects.append(window_rect(hwnd))
        for a, b in zip(SWITCH_ORDER, SWITCH_ORDER[1:]):
            rects.append(rect_after(f"viewer: backend {a} -> {b}"))
        return True

    driven: list[bool] = []
    rc, out = run([viewer, "--backend", SWITCH_ORDER[0], str(scene), "--size", "800x600", "--gpu-validation", "--user-dir",
                   str(work / "user"), "--frames", str(SWITCH_FIRST_SHOT + len(shots) * SWITCH_STEP)] + extra + args,
                  during=lambda: driven.append(drive()) or driven[-1])
    if backend_absent(rc, out):
        print("SKIP: backend not available on this machine (viewer exit 3)")
        return SKIP, shots, out
    if rc != 0 or "validation messages: 0" not in out or driven != [True]:
        print(f"FAIL: exit {rc}, or validation messages, or the viewer was not driven")
        return 1, shots, out
    for a, b in zip(SWITCH_ORDER, SWITCH_ORDER[1:]):
        if f"viewer: backend {a} -> {b}\n" not in out or f"[info] viewer: backend {b}: " not in out:
            print(f"FAIL: the switch {a} -> {b} is not in the viewer log")
            return 1, shots, out
    print(f"switch: window rectangles {rects}")
    if None in rects or len(set(rects)) != 1 or len(rects) != len(SWITCH_ORDER):
        print("FAIL: a switch moved or resized the window")
        return 1, shots, out
    missing = [str(p) for p in shots.values() if not p.is_file()]
    if missing:
        print(f"FAIL: screenshots not written: {missing}")
        return 1, shots, out
    return 0, shots, out


def check_switch_images(shots: dict[str, Path], golden: str) -> int:
    """The first and the last (both vulkan) are byte-identical, every one is within SWITCH_MAX_FLIP of the first."""
    import hashlib
    paths = list(shots.values())
    sha = [hashlib.sha256(p.read_bytes()).hexdigest() for p in paths]
    print("switch: sha256 " + ", ".join(f"{n} {h[:16]}" for n, h in zip(shots, sha)))
    if sha[0] != sha[-1]:
        print("FAIL: the image after switching back differs from the first one")
        return 1
    for name, p in list(shots.items())[1:]:
        flip = mean_flip(golden, p, paths[0])
        print(f"switch: {name} vs the first: mean FLIP {flip}")
        if flip is None or flip > SWITCH_MAX_FLIP:
            print(f"FAIL: {name} is not within mean FLIP {SWITCH_MAX_FLIP} of the first screenshot")
            return 1
    return 0


def check_backend_switch(viewer: str, golden: str, work: Path) -> int:
    """Plan F7 Task 6: CesiumMan paused at 0.6 s with a rotated camera survives three backend switches."""
    man = sample_model("CesiumMan")
    noui = ["--cvar", "r.Viewer.ShowUI=0", "--time", "0.6"]
    rc, shots, _ = switch_run(viewer, work, man, noui, lambda: post_drag(300, 450, 420, 420, False))
    if rc:
        return rc
    still = work / "switch_not_rotated.png"
    still.unlink(missing_ok=True)
    rc, _ = run([viewer, "--backend", "vulkan", str(man), "--size", "800x600", "--frames", "5", "--screenshot", str(still)] + noui)
    flip = mean_flip(golden, still, shots["0_vulkan"]) if rc == 0 else None
    print(f"switch: fit camera vs rotated camera: mean FLIP {flip}")
    if flip is None or flip <= SWITCH_MAX_FLIP:
        print("FAIL: the drag did not rotate the camera, so the switches prove nothing about it")
        return 1
    return check_switch_images(shots, golden)


def check_backend_switch_variant(viewer: str, golden: str, work: Path) -> int:
    """Plan F7 Task 6: variant 1 ("beach") of MaterialsVariantsShoe, chosen in the Material tab, survives the switches."""
    shoe = sample_model("MaterialsVariantsShoe")

    def choose() -> bool:
        for p in (TAB_MATERIAL, MAT_COMBO, MAT_COMBO_BEACH):
            if not post_click(*p) or not settle():
                return False
        return wait_log("viewer: variant beach") and post_click(*CHECKBOX) and settle()  # then the panels off

    rc, shots, out = switch_run(viewer, work, shoe, [], choose)
    if rc:
        return rc
    still = work / "switch_default_variant.png"
    still.unlink(missing_ok=True)
    rc, _ = run([viewer, "--backend", "vulkan", str(shoe), "--size", "800x600", "--frames", "5", "--screenshot", str(still),
                 "--cvar", "r.Viewer.ShowUI=0"])
    if rc != 0:
        return 1
    for name, p in shots.items():
        d = sum(abs(pixel(p, *MATERIAL_PROBE)[c] - pixel(still, *MATERIAL_PROBE)[c]) for c in range(3))
        print(f"switch: {name}: probe {MATERIAL_PROBE} differs from the default materials by {d}")
        if d <= 30:
            print(f"FAIL: {name} does not show the beach variant")
            return 1
    return check_switch_images(shots, golden)


def check_backend_switch_fail(viewer: str, golden: str, shader_dir: Path, work: Path) -> int:
    """Plan F7 Task 6: a target without its shaders: the reason is logged, vulkan comes back with the same image, exit 0."""
    if not (shader_dir / "spirv.shaderpack").is_file() or not (shader_dir / "dxil.shaderpack").is_file():
        print(f"FAIL: {shader_dir} has no spirv / dxil shader pack")
        return 1
    copy = work / "shaders_without_dxil"
    shutil.rmtree(copy, ignore_errors=True)
    shutil.copytree(shader_dir, copy, ignore=lambda _d, names: [n for n in names if n.startswith("dxil")])
    shots = {n: work / f"switch_fail_{n}.png" for n in ("before", "after")}
    for p in shots.values():
        p.unlink(missing_ok=True)
    rc, out = run([viewer, "--backend", "vulkan", str(sample_model("CesiumMan")), "--size", "800x600", "--time", "0.6", "--cvar",
                   "r.Viewer.ShowUI=0", "--shader-dir", str(copy), "--frames", "20", "--script", f"shot:{shots['before']}@8",
                   "--script", "switch:d3d12@10", "--script", f"shot:{shots['after']}@15"])
    if backend_absent(rc, out):
        print("SKIP: backend not available on this machine (viewer exit 3)")
        return SKIP
    if rc != 0 or "validation messages: 0" not in out:
        print(f"FAIL: exit {rc} (or validation messages)")
        return 1
    for needle in ("viewer: backend vulkan -> d3d12 failed: ", "viewer: back on vulkan\n", "(wall clock, vulkan,"):
        if needle not in out:
            print(f"FAIL: '{needle.strip()}' not in the viewer log")
            return 1
    if not all(p.is_file() for p in shots.values()) or shots["before"].read_bytes() != shots["after"].read_bytes():
        print("FAIL: the image after the failed switch differs from the one before")
        return 1
    return 0


def check_backend_switch_async(viewer: str, work: Path) -> int:
    """Plan F7 Task 10 Step 0: without --frames a switch loads the scene in the background: the new window renders meanwhile,
    and closing it then ends the viewer."""
    helmet = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models" / "DamagedHelmet" / "glTF-Binary" / "DamagedHelmet.glb"
    cmd = [viewer, "--backend", "vulkan", str(helmet), "--size", "800x600", "--no-autodetect", "--user-dir", str(work / "user"),
           "--script", "switch:d3d12@600"]  # after the first load (65 frames measured): the driver starts with its first frame
    loading, switched = f"viewer: loading {helmet}\n", "viewer: backend vulkan -> d3d12\n"

    def drive(reached, what: str) -> bool:
        ok = wait_until(reached, what, TIMEOUT_S)
        return post_close() and ok  # always: a run without --frames ends only this way

    for name, during in (("show", lambda: drive(lambda: switched in _viewer_log, "switch")),
                         ("close", lambda: drive(lambda: _viewer_log.count(loading) == 2, "second load"))):
        rc, out = run(cmd, during=during)
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0 or "validation messages: 0" not in out:
            print(f"FAIL: {name}: exit {rc} (or validation messages)")
            return 1
        frames = re.findall(r"viewer: loaded " + re.escape(str(helmet)) + r" after (\d+) frames", out)
        print(f"switch: {name}: frames rendered during the loads: {frames}")
        if name == "show" and (len(frames) != 2 or int(frames[1]) < 1):
            print("FAIL: the new window rendered no frame while the scene loaded")
            return 1
        if name == "close" and (len(frames) != 1 or switched in out):
            print("FAIL: the window was not closed during the load of the switch")
            return 1
    return 0


# Plan F6b Task 5: the Splats tab is the seventh tab, and only for a scene with splats, so the tabs shrink again there
# (the six-tab positions above stay valid for every other scene).
TAB_SPLATS = (298, 380)
SPLATS_ENABLE = (27, 402)
SPLATS_SH_FROM, SPLATS_SH_TO = (150, 425), (22, 425)
SPLATS_PROBE = (400, 300)
SPLATS_SH_LOG = "[info] cvar r.Splat.SHDegree = 0 (Console)"
SPLATS_ENABLE_LOG = "[info] cvar r.Splat.Enable = 0 (Console)"


def check_splats(base: list[str], work: Path) -> int:
    """Plan F6b Task 5: the Splats tab's SH degree slider and r.Splat.Enable (see the module docstring)."""
    scene = REPO / "tests" / "assets" / "f06b" / "sh3.gltf"

    def tab() -> bool:
        return post_click(*TAB_SPLATS) and settle()

    px = {}
    for name, during, needle in (
            ("still", None, None),
            ("degree0", lambda: tab() and post_drag(*SPLATS_SH_FROM, *SPLATS_SH_TO, False) and wait_log(SPLATS_SH_LOG),
             SPLATS_SH_LOG),
            ("disabled", lambda: tab() and post_click(*SPLATS_ENABLE) and wait_log(SPLATS_ENABLE_LOG),
             SPLATS_ENABLE_LOG)):
        shot = work / f"splats_{name}.png"
        shot.unlink(missing_ok=True)
        rc, out = run(base + [str(scene), "--size", "800x600", "--frames", "900", "--user-dir", str(work / "user"),
                              "--screenshot", str(shot)], during=during)
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0 or "validation messages: 0" not in out:
            print(f"FAIL: {name}: exit {rc} (or validation messages)")
            return 1
        for text in ("viewer: splats 1 primitives, 25 splats\n", needle):
            if text and text not in out:
                print(f"FAIL: {name}: '{text.strip()}' not in the viewer log")
                return 1
        px[name] = pixel(shot, *SPLATS_PROBE)
        print(f"splats {name}: probe {SPLATS_PROBE} = {px[name]}")
    for name in ("degree0", "disabled"):
        d = sum(abs(px[name][c] - px["still"][c]) for c in range(3))
        if d <= 30:
            print(f"FAIL: {name} did not change the image at the probe (difference {d})")
            return 1
    return 0


def check_interact(base: list[str], work: Path) -> int:
    """Plan F16 Task 7: pointer, click, drag and the Interact tab on a behaviour graph, a backend switch (see the module docstring)."""
    scene = REPO / "tests" / "assets" / "f16" / "click.gltf"
    x, y = NODE_PROBE
    start = "viewer: interact start"
    select = "viewer: interact select"
    hover, away = "viewer: interact hover 0", "viewer: interact hover none"

    def wait_count(needle: str, count: int) -> bool:
        """Like wait_log, for the `count`-th line that begins with `needle`."""
        return wait_until(lambda: sum(line.startswith(needle) for line in list(_viewer_log)) >= count,
                          f"'{needle}' {count} time(s) in the viewer log")

    def drive_click() -> bool:
        return (wait_count(start, 1)
                and post_mouse([("move", *INTERACT_TITLE), ("down", *INTERACT_TITLE), ("up", *INTERACT_TITLE)])
                and post_mouse([("move", *TAB_INTERACT), ("down", *TAB_INTERACT), ("up", *TAB_INTERACT)])
                and wait_count("viewer: interact tab shown", 1)
                and post_mouse([("move", x, y)]) and wait_count(hover, 1)
                and post_mouse([("move", *INTERACT_TITLE)]) and wait_count(away, 1)
                and post_mouse([("move", x, y)]) and wait_count(hover, 2)
                and post_mouse([("leave", 0, 0)]) and wait_count(away, 2)
                # away and back: the button comes up where it went down, but the pointer moved 40 pixels between them
                and post_mouse([("move", x, y), ("down", x, y), ("move", x, y + 20), ("move", x, y + 40),
                                ("move", x, y + 20), ("move", x, y), ("up", x, y)])
                and post_mouse([("move", x, y), ("down", x, y), ("move", x + 2, y + 2), ("up", x + 2, y + 2)])
                and wait_count(select, 1))

    def drive_drag() -> bool:
        return (wait_count(start, 1) and post_mouse([("move", x, y - 20)]) and wait_count(hover, 1)
                and post_mouse([("down", x, y - 20)] + [("move", x, y - 20 + 10 * i) for i in range(1, 5)])
                and wait_count(away, 1)  # no pointer for the graph while the camera moves
                and post_mouse([("up", x, y + 20)]) and wait_count(hover, 2))

    def drive_off() -> bool:
        return post_mouse([("move", x, y), ("down", x, y), ("up", x, y)])

    def drive_cap() -> bool:
        # The click needs more work than the cap: the graph stops for good, and the tab can start it again.
        return (wait_count(start, 1) and post_mouse([("move", x, y), ("down", x, y), ("up", x, y)])
                and wait_count("viewer: interact log 2 KHR_interactivity: the behaviour graph is stopped: ", 1)
                and wait_count("viewer: interact stop", 1)
                and post_mouse([("move", *TAB_INTERACT), ("down", *TAB_INTERACT), ("up", *TAB_INTERACT)])
                and wait_count("viewer: interact tab shown", 1)
                and post_mouse([("move", *INTERACT_START), ("down", *INTERACT_START), ("up", *INTERACT_START)])
                and wait_count(start, 2))

    images, logs = {}, {}
    for name, drive, extra in (("still", None, []), ("click", drive_click, []), ("drag", drive_drag, []),
                               ("off", drive_off, ["--no-interact"]),
                               ("cap", drive_cap, ["--cvar", "r.Interactivity.MaxWorkPerTick=1"])):
        driven = {"ok": drive is None}
        shot = work / f"interact_{name}.png"
        shot.unlink(missing_ok=True)

        def during(drive=drive, driven=driven) -> bool:
            driven["ok"] = drive()
            return driven["ok"]

        # vsync on: 900 frames take ~15 s, the input lands in the middle of the run
        rc, out = run(base + [str(scene), "--size", "800x600", "--frames", "1200" if drive else "120", "--user-dir",
                              str(work / "user"), "--screenshot", str(shot)] + extra,
                      during=during if drive else None)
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
    # A backend switch starts the graph again in the new renderer, and does not start one that does not run.
    other = "vulkan" if base[-1] == "d3d11" else "d3d11"
    for name, extra, starts in (("switch", [], 2), ("switch_off", ["--no-interact"], 0)):
        rc, out = run(base + [str(scene), "--size", "800x600", "--frames", "60", "--user-dir", str(work / "user"),
                              "--script", f"switch:{other}@30"] + extra)
        if rc != 0 or "validation messages: 0" not in out:
            print(f"FAIL: {name}: exit {rc} (or validation messages)")
            return 1
        lines = [line for line in out.splitlines() if line.startswith("viewer: interact")]
        if lines != [start] * starts or f"viewer: backend {base[-1]} -> {other}\n" not in out:
            print(f"FAIL: {name}: expected {starts} start(s) and a switch to {other}: {lines}")
            return 1
    return 0


# Plan F8 Task 13: `--compare`.
COMPARE_SIZE = (400, 300)
COMPARE_MAX_FLIP = 0.02  # as SWITCH_MAX_FLIP: two backends of one scene
COMPARE_LOG = re.compile(r"viewer: compare (\w+) (\w+) flip ([0-9.]+) psnr (\S+)\n")


def compare_scene(work: Path) -> list[str]:
    helmet = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models" / "DamagedHelmet" / "glTF-Binary" / "DamagedHelmet.glb"
    return [str(helmet), "--size", "{}x{}".format(*COMPARE_SIZE), "--user-dir", str(work / "user"),
            "--cvar", "r.Background=Color", "--cvar", "r.Background.Color=0,0,1"]


def halves(png: Path) -> tuple[bytes, bytes] | None:
    """The left and the right image of a --compare-out PNG as RGBA; None when it is not twice as wide as one."""
    w, h, px = decode_png(png.read_bytes())
    if (w, h) != (2 * COMPARE_SIZE[0], COMPARE_SIZE[1]):
        print(f"FAIL: {png} is {w}x{h}")
        return None
    row = w * 4
    return tuple(b"".join(px[y * row + x:y * row + x + row // 2] for y in range(h)) for x in (0, row // 2))


def write_png(path: Path, width: int, height: int, rgba: bytes) -> None:
    import struct as st
    import zlib

    def chunk(kind: bytes, data: bytes) -> bytes:
        return st.pack(">I", len(data)) + kind + data + st.pack(">I", zlib.crc32(kind + data))

    rows = b"".join(b"\0" + rgba[y * width * 4:(y + 1) * width * 4] for y in range(height))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", st.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def check_compare_errors(viewer: str, work: Path) -> int:
    out_png = work / "compare_error.png"
    for args, code, text in ((["--compare", "vulkan,bogus"], 2, "unknown backend 'bogus'"),
                             (["--compare", "bogus,metal"], 2, "unknown backend 'bogus'"),
                             (["--compare", "vulkan"], 2, "--compare expects <backendA>,<backendB>"),
                             (["--compare", "vulkan,d3d11", "--backend", "vulkan"], 2, "--compare does not go with --backend"),
                             (["--backend", "vulkan"], 2, "--compare-out needs --compare"),
                             (["--compare", "vulkan,metal"], 3, "backend 'metal' not available in this build")):
        out_png.unlink(missing_ok=True)
        rc, out = run([viewer, "--compare-out", str(out_png)] + args)
        if rc != code or text not in out or out_png.exists():
            print(f"FAIL: {args}: exit {rc} instead of {code}, or no '{text}' in the log, or an image was written")
            return 1
    # In the build, but not on this machine: the first renderer is already there when the second one fails.
    out_png.unlink(missing_ok=True)
    rc, out = run([viewer, "--compare-out", str(out_png), "--compare", "d3d11,vulkan"],
                  env={"VK_DRIVER_FILES": str(work / "no_driver.json")})
    if rc == 0 and "[info] viewer: backend vulkan:" in out:
        print("not checked: the Vulkan loader ignored VK_DRIVER_FILES (elevated process) and found a driver")
    elif not backend_absent(rc, out) or "validation messages: 0" not in out or out_png.exists():
        print(f"FAIL: vulkan without a driver: exit {rc} instead of 3, or no '{BACKEND_ABSENT}' in the log, or an image was written")
        return 1
    return 0


def check_compare(viewer: str, golden: str, pair: str, work: Path) -> int:
    """Plan F8 Task 13: --compare-out (see the module docstring)."""
    a, b = pair.split(",")
    if pair == "vulkan,d3d11" and check_compare_errors(viewer, work):
        return 1
    images = {}
    for first, second in dict.fromkeys(((a, b), (b, a))):
        # The non-ASCII path with a space is made by the viewer.
        shot = work / "çıktı klasörü" / f"{first} {second}.png"
        shutil.rmtree(shot.parent, ignore_errors=True)
        rc, out = run([viewer, "--compare", f"{first},{second}", "--compare-out", str(shot)] + compare_scene(work))
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        found = COMPARE_LOG.findall(out)
        if rc != 0 or "validation messages: 0" not in out or not shot.is_file() or len(found) != 1:
            print(f"FAIL: exit {rc}, or validation messages, or no {shot}, or not one line with the FLIP value")
            return 1
        if [m[:2] for m in found] != [(first, second)] or any(f"[info] viewer: backend {n}: " not in out for n in (first, second)):
            print(f"FAIL: not a comparison of {first} and {second}")
            return 1
        parts = halves(shot)
        if parts is None:
            return 1
        images[first, second] = parts
        pngs = [work / f"compare_{i}.png" for i in range(2)]
        for png, rgba in zip(pngs, parts):
            write_png(png, *COMPARE_SIZE, rgba)
            centre, corner = pixel(png, 200, 150), pixel(png, 395, 295)
            print(f"compare {first},{second}: {png.name}: centre {centre}, corner {corner}")
            if corner[:3] != (0, 0, 255) or sum(abs(centre[c] - corner[c]) for c in range(3)) < 60:
                print("FAIL: a half does not show the model on the background colour")
                return 1
        flip, logged = mean_flip(golden, *pngs), float(found[0][2])
        print(f"compare {first},{second}: mean FLIP {flip}, logged {logged}")
        if flip is None or abs(flip - logged) > 1e-5 or flip > COMPARE_MAX_FLIP or (first == second and parts[0] != parts[1]):
            print(f"FAIL: the FLIP value is not the one of the two images, or above {COMPARE_MAX_FLIP}")
            return 1
    if images[a, b] != images[b, a][::-1] and a != b:
        print("FAIL: the reversed pair does not show the reversed images")
        return 1
    return 0


def check_compare_window(viewer: str, pair: str, work: Path) -> int:
    """Plan F8 Task 13: the window of --compare (see the module docstring)."""
    a, b = pair.split(",")

    def values() -> list[str]:
        return [m[2] for m in COMPARE_LOG.findall("".join(list(_viewer_log)))]

    def turned() -> bool:
        # Two images of one backend are equal from every side: the second value says only that the picture changed.
        return len(set(values())) > 1 if a != b else len(values()) > 1

    def drive() -> bool:
        ok = (wait_until(lambda: len(values()) == 1, "first FLIP value", TIMEOUT_S) and post_chars("d") and
              wait_log("viewer: compare difference view on") and post_drag(100, 150, 220, 150, False) and
              wait_until(turned, "FLIP value of the turned camera", TIMEOUT_S))
        return post_close() and ok  # always: a run without --frames ends only this way

    driven: list[bool] = []
    rc, out = run([viewer, "--compare", pair] + compare_scene(work), during=lambda: driven.append(drive()) or driven[-1])
    if backend_absent(rc, out):
        print("SKIP: backend not available on this machine (viewer exit 3)")
        return SKIP
    if rc != 0 or "validation messages: 0" not in out or driven != [True]:
        print(f"FAIL: exit {rc}, or validation messages, or the window did not answer")
        return 1
    return 0


# Plan F8 Task 13, the Frame tab (six tabs, 100 % scaling): r.TAA.Enable, r.ScreenPercentage, r.AO.Mode and its SSAO item.
TAB_FRAME = (255, 380)
POST_TAA = (27, 402)
POST_PERCENT_FROM, POST_PERCENT_TO = (90, 448), (22, 448)
POST_AO, POST_AO_SSAO = (90, 471), (60, 507)
FRAME_LOG = re.compile(r"viewer: frame tab render (\d+x\d+) of 800x600, graph (\d+) passes, (\d+) barriers, (\d+) transient textures, (\d+) culled\n")


def check_post(base: list[str], work: Path) -> int:
    """Plan F8 Task 13: post effects, render size and frame graph numbers in the Frame tab (see the module docstring)."""
    def frames() -> list[tuple[str, ...]]:
        return FRAME_LOG.findall("".join(list(_viewer_log)))

    def drive() -> bool:
        return (post_click(*TAB_FRAME) and wait_until(lambda: len(frames()) == 1, "line of the Frame tab") and
                post_click(*POST_TAA) and wait_log("[info] cvar r.TAA.Enable = 1 (Console)") and
                post_drag(*POST_PERCENT_FROM, *POST_PERCENT_TO, False) and
                wait_until(lambda: frames()[-1][0] == "200x150", "render size 200x150") and
                post_click(*POST_AO) and settle() and post_click(*POST_AO_SSAO) and
                wait_log("[info] cvar r.AO.Mode = SSAO (Console)") and settle())

    shot = work / "post.png"
    shot.unlink(missing_ok=True)
    driven: list[bool] = []
    rc, out = run(base + compare_scene(work)[:1] + ["--size", "800x600", "--frames", "900", "--user-dir", str(work / "user"),
                                                    "--screenshot", str(shot)],
                  during=lambda: driven.append(drive()) or driven[-1])
    if backend_absent(rc, out):
        print("SKIP: backend not available on this machine (viewer exit 3)")
        return SKIP
    if rc != 0 or "validation messages: 0" not in out or driven != [True]:
        print(f"FAIL: exit {rc}, or validation messages, or the Frame tab did not answer")
        return 1
    lines = FRAME_LOG.findall(out)
    print(f"post: {lines}")
    first, last = lines[0], lines[-1]
    if first[0] != "800x600" or last[0] != "200x150" or int(last[1]) <= int(first[1]) or int(last[2]) <= int(first[2]) or \
            int(last[3]) <= int(first[3]):
        print("FAIL: TAA, SSAO and 25 % screen percentage do not show in the numbers of the frame")
        return 1
    return 0


# Plan F17 Task 17, 800x600: the Audio tab is the seventh one here, and only with --audio or in an interactive run, so the
# positions above stay valid for every other run. Its widgets, 100 % scaling.
TAB_AUDIO = (312, 380)
AUDIO_VOLUME_LOW_END = (22, 443)
AUDIO_MUTE = (252, 443)
AUDIO_LEVEL = (179, 466)  # the left end of the bar of the sound's bus
AUDIO_FILE = (100, 489)
AUDIO_LOOP = (175, 511)
AUDIO_PLAY = (243, 511)
AUDIO_RECORD = (42, 552)
# Plan F17 Task 16b: the boxes below Record; what the program must have for them, and their cvars.
AUDIO_SWITCHES = (((26, 573), "hrtf", "au.Hrtf.Enable"), ((87, 573), "voice", "au.Mic.EchoCancellation"),
                  ((148, 573), "voice", "au.Mic.NoiseSuppression"), ((216, 573), "voice", "au.Mic.AutoGain"))
AUDIO_BLOCKED = "viewer: audio error: audio: hardware is blocked by ENG_AUDIO_NO_HARDWARE"


def write_tone(path: Path, seconds: float) -> None:
    """A WAV file, 440 Hz at half of the full scale. Nobody hears it."""
    import array
    import math
    import wave
    rate = 48000
    with wave.open(str(path), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(rate)
        f.writeframes(array.array("h", (int(16384 * math.sin(2 * math.pi * 440 * i / rate))
                                        for i in range(int(seconds * rate)))).tobytes())


def check_audio(base: list[str], work: Path, has: list[str]) -> int:
    """Plan F17 Task 17: the Audio tab without any hardware (see the module docstring)."""
    common = base + [str(sample_model("BoxAnimated")), "--size", "800x600", "--user-dir", str(work / "user")]
    recordings = Path("Saved") / "Recordings"
    before = set(recordings.glob("*")) if recordings.is_dir() else set()

    def audio_lines(out: str) -> list[str]:
        return [line for line in out.splitlines() if re.search(r"\baudio\b|\bmicrophone\b", line, re.I)]

    # Not drawn: without --audio nothing of the library runs. --audio creates it at the start, and a refusal does not end the viewer.
    for extra, expected in (([], []), (["--audio"], [AUDIO_BLOCKED])):
        rc, out = run(common + ["--frames", "30"] + extra)
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0 or "validation messages: 0" not in out or audio_lines(out) != expected:
            print(f"FAIL: {extra}: exit {rc}, or validation messages, or other audio lines than {expected}: {audio_lines(out)}")
            return 1

    # The first use of the tab creates it. Only a window can end a run without --frames.
    if not use_script:
        early: list[str] = []

        def first_use() -> bool:
            early.extend(audio_lines("".join(list(_viewer_log))))
            ok = post_click(*TAB_AUDIO) and wait_log(AUDIO_BLOCKED) and settle()
            return post_close() and ok

        driven: list[bool] = []
        rc, out = run(common + ["--no-autodetect"], during=lambda: driven.append(first_use()) or driven[-1])
        if rc != 0 or "validation messages: 0" not in out or driven != [True] or early or \
                audio_lines(out) != ["viewer: audio tab shown", AUDIO_BLOCKED]:
            print(f"FAIL: first use: exit {rc}, or validation messages, or audio before the click {early}, or after it "
                  f"{audio_lines(out)}")
            return 1

    # The panel at work, on the clock without a device.
    silent, short, long = work / "not there.wav", work / "short.wav", work / "long.wav"
    silent.unlink(missing_ok=True)
    write_tone(short, 0.2)
    write_tone(long, 60)

    def play(path: Path) -> bool:  # the field selects its whole text when it is clicked
        return post_click(*AUDIO_FILE) and settle() and post_chars(os.path.relpath(path)) and post_key("Enter") and settle() and \
            post_click(*AUDIO_PLAY)

    def switch() -> bool:  # each box on and off; one without its code is greyed out and does nothing (looked at below)
        for at, needs, cvar in AUDIO_SWITCHES:
            for value in (1, 0):
                if not (post_click(*at) and (wait_log(f"[info] cvar {cvar} = {value} (Console)") if needs in has else settle())):
                    return False
        return True

    def use() -> bool:
        return (post_click(*TAB_AUDIO) and wait_log("viewer: audio tab shown") and settle() and
                post_click(*AUDIO_MUTE) and wait_log("[info] cvar au.Mute = 1 (Console)") and
                play(silent) and wait_log("viewer: audio error: ") and
                play(short) and wait_log("viewer: audio play short.wav on node 0") and wait_log("viewer: audio sound ended") and
                post_click(*AUDIO_RECORD) and wait_log("viewer: audio error: microphone: no input device") and
                post_click(*AUDIO_LOOP) and settle() and  # the 60 s are wall time, and a slow run is longer
                play(long) and wait_log("viewer: audio play long.wav on node 0") and settle(20) and switch() and
                post_click(*AUDIO_VOLUME_LOW_END) and wait_log("[info] cvar au.MasterVolume = 0.000000 (Console)") and settle())

    def look() -> bool:
        return post_click(*TAB_AUDIO) and wait_log("viewer: audio tab shown") and settle()

    levels = {}
    for name, drive, frames in (("idle", look, "120"), ("used", use, "600")):
        shot = work / f"audio_{name}.png"
        shot.unlink(missing_ok=True)
        driven = []
        rc, out = run(common + ["--audio", "--cvar", "au.Enable=0", "--frames", frames, "--screenshot", str(shot)],
                      during=lambda drive=drive, driven=driven: driven.append(drive()) or driven[-1])
        if rc != 0 or "validation messages: 0" not in out or driven not in ([True], []):
            print(f"FAIL: {name}: exit {rc}, or validation messages, or the tab did not answer")
            return 1
        levels[name] = pixel(shot, *AUDIO_LEVEL)
        if "microphone OPEN" in out:
            print("FAIL: a microphone was opened")
            return 1
        without = [cvar for _, needs, cvar in AUDIO_SWITCHES if needs not in has and f"cvar {cvar} " in out]
        if without:
            print(f"FAIL: a switch without its code did something: {without}")
            return 1
    print(f"audio: the bar of the sound at {AUDIO_LEVEL}: {levels}")
    if sum(abs(levels["used"][c] - levels["idle"][c]) for c in range(3)) < 60:
        print("FAIL: the tone does not show in the level of its bus")
        return 1
    if (set(recordings.glob("*")) if recordings.is_dir() else set()) != before:
        print("FAIL: a recording was made")
        return 1
    return 0


def check_audio_minimise(base: list[str], work: Path, has: list[str]) -> int:
    """Plan F17: no window, no microphone (see the module docstring)."""
    import time
    import wave
    tone = work / "tone.wav"
    write_tone(tone, 3)
    played: list[float] = []

    def use() -> bool:
        hwnd = find_viewer_window()
        ok = (post_click(*TAB_AUDIO) and wait_log("viewer: audio tab shown") and settle() and
              post_click(*AUDIO_FILE) and settle() and post_chars(os.path.relpath(tone)) and post_key("Enter") and settle() and
              post_click(*AUDIO_RECORD) and wait_log("viewer: microphone OPEN") and settle(10) and
              ("voice" not in has or  # while it records; the file must have no gap
               (post_click(*AUDIO_SWITCHES[2][0]) and wait_log("viewer: microphone processing: speexdsp: noise") and settle(10) and
                post_click(*AUDIO_SWITCHES[3][0]) and wait_log("viewer: microphone processing: speexdsp: noise, gain") and settle(10) and
                post_click(*AUDIO_SWITCHES[2][0]) and wait_log("viewer: microphone processing: speexdsp: gain") and settle(10))) and
              post_click(*AUDIO_PLAY) and wait_log("viewer: audio play tone.wav on node 0"))
        if ok:
            start = time.monotonic()
            _driver.minimise(hwnd, True)
            ok = wait_log("viewer: microphone CLOSED") and wait_log("viewer: audio sound ended")
            played.append(time.monotonic() - start)
            _driver.minimise(hwnd, False)
            ok = settle(10) and ok
        return post_close() and ok

    driven: list[bool] = []
    rc, out = run(base + [str(sample_model("BoxAnimated")), "--size", "800x600", "--user-dir", str(work / "user"),
                          "--no-autodetect"], during=lambda: driven.append(use()) or driven[-1])
    if backend_absent(rc, out):
        print("SKIP: backend not available on this machine (viewer exit 3)")
        return SKIP
    recorded = re.findall(r"viewer: audio recorded (.*) \([\d.]+ s, 0 frames lost\)\n", out)
    seconds = 0.0
    for name in recorded:
        with wave.open(name, "rb") as f:
            seconds = len(f.readframes(f.getnframes())) / f.getsampwidth() / f.getnchannels() / f.getframerate()
        Path(name).unlink()  # the tone of the scripted microphone
    if rc != 0 or "validation messages: 0" not in out or driven != [True]:
        print(f"FAIL: exit {rc}, or validation messages, or the microphone stayed open, or the sound did not go on")
        return 1
    print(f"audio: the sound of 3 s ended {played[0]:.2f} s after it began")
    if played[0] < 2:
        print("FAIL: the minimised window cut the sound")
        return 1
    if len(recorded) != 1 or seconds <= 0 or out.count("viewer: microphone OPEN") != 1:
        print(f"FAIL: not one whole recording: {recorded}, {seconds} s, or the microphone was opened again")
        return 1
    return 0


def check_script_input(base: list[str], work: Path) -> int:
    """Plan F12 Task 9: --script key, click, drag and drop (see the module docstring)."""
    box = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models" / "Box" / "glTF-Binary" / "Box.glb"
    if not box.is_file():
        print(f"FAIL: {box} missing (run scripts/fetch_assets.py)")
        return 1
    drag, typed = "drag:300,300,420,300@20", "r.Shadow.Enable 0"
    noui = ["--cvar", "r.Viewer.ShowUI=0", "--cvar", "r.Background=Color"]  # else the drag turns the background too
    images = {}
    for name, extra, script in (("still", [str(box), *noui], ""), ("drag", [str(box), *noui], f"{drag};"),
                                ("dragfit", [str(box), *noui], f"{drag};key:F@32;"),
                                ("pan", [str(box), *noui], "rightdrag:300,300,420,300@20;"),
                                ("zoom", [str(box), *noui], "wheel:300,300,-3@20;"),
                                ("panels", ["--size", "800x600"], f"key:F1@3;type:{typed}@10;key:Enter@30;"),
                                ("click", ["--size", "800x600"], f"click:{CHECKBOX[0]},{CHECKBOX[1]}@20;"),
                                ("drop", noui, f"drop:{box}@10;")):
        shot = work / f"script_{name}.png"
        shot.unlink(missing_ok=True)
        rc, out = run(base + extra + ["--frames", "60", "--script", f"{script}shot:{shot}@40"])
        if backend_absent(rc, out):
            print("SKIP: backend not available on this machine (viewer exit 3)")
            return SKIP
        if rc != 0 or "validation messages: 0" not in out or not shot.is_file():
            print(f"FAIL: {name}: exit {rc} (or validation messages, or no image)")
            return 1
        if name == "panels" and f"viewer: console: {typed}\n" not in out:
            print(f"FAIL: '{typed}' was not typed into the console")
            return 1
        if name == "drop" and (error := drop_log_error(out, box)):
            print(f"FAIL: {name}: {error}")
            return 1
        images[name] = decode_png(shot.read_bytes())

    def changed(name: str) -> float:  # the part of the pixels that differ from `still`
        (w, h, a), (w2, h2, b) = images["still"], images[name]
        if (w, h) != (w2, h2):
            raise ValueError(f"{name}: {w2}x{h2}, not {w}x{h}")
        return sum(a[i:i + 4] != b[i:i + 4] for i in range(0, w * h * 4, 4)) / (w * h)

    moved, panned, zoomed, fitted = (changed(name) for name in ("drag", "pan", "zoom", "dragfit"))
    shown, probe = pixel(work / "script_panels.png", *UI_PROBE), pixel(work / "script_click.png", *UI_PROBE)
    print(f"script_input: {moved:.1%} of the pixels changed after the drag, {panned:.1%} after "
          f"the right drag, {zoomed:.1%} after the wheel, {fitted:.1%} after the drag and F, "
          f"probe {UI_PROBE} without a click {shown}, after it {probe}")
    if min(moved, panned, zoomed) <= 0.05:
        print("FAIL: a drag or the wheel changed 5 % of the pixels or less")
        return 1
    if fitted != 0:
        print("FAIL: F did not bring the camera back")
        return 1
    if all(abs(shown[c] - BACKGROUND[c]) <= 3 for c in range(3)):
        print("FAIL: without the click the probe is the background: there are no panels")
        return 1
    if any(abs(probe[c] - BACKGROUND[c]) > 3 for c in range(3)):
        print("FAIL: the panels are still drawn: the click did not turn r.Viewer.ShowUI off")
        return 1
    for bad in ("push:1,2@3", "key:Nope@3", "click:1@3", "drag:1,2,3@4", "drop:@3", "click:1,2", "wheel:1,2@3", "rightdrag:1,2@3",
                "type:@3", "type:\u00e7@3"):
        rc, out = run(base + ["--frames", "5", "--script", bad])
        if rc != 2 or f"viewer: unknown --script '{bad}'" not in out:
            print(f"FAIL: --script {bad}: exit {rc}, not 2 with a reason")
            return 1
    return 0


# Plan F9 Task 10, the section "upscaler" of the Frame tab (100 % scaling): its header, the mode and its items FSR1, FSR and DLSS,
# the quality and its item Performance, and the button that is there while DLSS is not checked.
UPS_HEADER = (170, 494)
UPS_MODE, UPS_MODE_FSR1, UPS_MODE_FSR, UPS_MODE_DLSS = (90, 517), (60, 559), (60, 576), (60, 593)
UPS_QUALITY, UPS_QUALITY_PERFORMANCE = (90, 540), (60, 582)
UPS_CHECK_DLSS = (56, 670)
UPS_ROW_LOG = re.compile(r"viewer: upscaler (\w+) \| ([^|\n]+) \| ([^\n]*)\n")


def upscaler_rows(backend: str, sdks: list[str]) -> dict[str, tuple[str, str]]:
    """Plan F9, the status table: name -> state and the start of the text (on this machine: an RTX GPU)."""
    def sdk(name: str, title: str, d3d11: str) -> tuple[str, str]:
        if name.lower() not in sdks:
            return "off", f"built without the {title} SDK"
        return ("off", d3d11) if backend == "d3d11" else ("available", f"{name} ")

    return {"FSR1": ("available", "FSR 1.0.2"),
            "FSR": sdk("FSR", "AMD FSR", "the AMD FSR SDK 2.4 has no D3D11 backend"),
            "DLSS": ("not checked", "") if "dlss" in sdks else ("off", "built without the NVIDIA DLSS SDK"),
            "XeSS": sdk("XeSS", "Intel XeSS", "XeSS on D3D11 needs an Intel Arc GPU"),
            "MetalFX": ("off", "MetalFX exists only on Apple platforms")}


def check_upscaler(base: list[str], work: Path, sdks: list[str], dlss: bool) -> int:
    """Plan F9 Task 10: the upscaler section of the Frame tab (see the module docstring)."""
    def log() -> str:
        return "".join(list(_viewer_log))

    def choose(combo: tuple[int, int], item: tuple[int, int], needle: str) -> bool:
        return post_click(*combo) and settle() and post_click(*item) and wait_log(needle)

    def open_section() -> bool:
        if not (post_click(*TAB_FRAME) and wait_log("viewer: frame tab render") and settle()):
            return False
        if "viewer: upscaler" in log():
            print("FAIL: the closed section asked for the upscalers")
            return False
        return post_click(*UPS_HEADER) and wait_log("viewer: upscaler=None render=1280x800\n")

    def drive_panel() -> bool:
        works = "fsr" in sdks and base[-1] != "d3d11"
        return (open_section() and
                choose(UPS_MODE, UPS_MODE_FSR1, "viewer: upscaler=FSR1 render=854x534\n") and
                choose(UPS_QUALITY, UPS_QUALITY_PERFORMANCE, "viewer: upscaler=FSR1 render=640x400\n") and
                choose(UPS_MODE, UPS_MODE_FSR, "[info] cvar r.Upscaler.Mode = FSR (Console)") and
                wait_until(lambda: re.findall(r"viewer: upscaler=(\S+ \S+)\n", log())[-1] ==
                           ("FSR render=640x400" if works else "None render=1280x800"), "line of the mode FSR"))

    def drive_dlss() -> bool:
        return (open_section() and post_click(*UPS_CHECK_DLSS) and wait_log("viewer: upscaler DLSS | available | DLSS ") and
                choose(UPS_MODE, UPS_MODE_DLSS, "viewer: upscaler=DLSS render=85") and wait_log("viewer: attribution shown: NVIDIA DLSS"))

    driven: list[bool] = []

    def drive() -> bool:
        driven.append((drive_dlss if dlss else drive_panel)())
        return post_close() and driven[-1]  # always: a run without --frames ends only this way

    rc, out = run(base + compare_scene(work)[:1] + ["--size", "1280x800", "--no-autodetect", "--user-dir", str(work / "user"),
                                                    "--config-dir", str(REPO / "Config")], during=drive)
    if backend_absent(rc, out):
        print("SKIP: backend not available on this machine (viewer exit 3)")
        return SKIP
    if rc != 0 or "validation messages: 0" not in out or driven != [True]:
        print(f"FAIL: exit {rc}, or validation messages, or the section did not answer")
        return 1
    rows = UPS_ROW_LOG.findall(out)
    print(f"upscaler: {rows}")
    for name, (state, text) in upscaler_rows(base[-1], sdks).items():
        first = next((r[1:] for r in rows if r[0] == name), ("", ""))
        if first[0] != state or not first[1].startswith(text):
            print(f"FAIL: {name} is first shown as {first}, not as {(state, text)}")
            return 1
    if not dlss and [r for r in rows if r[0] == "DLSS"][1:]:
        print("FAIL: the state of DLSS changed, but nobody asked for it")
        return 1
    return 0


COMPARE_UPSCALER_LOG = re.compile(r"viewer: compare upscaler (\w+): (ON|OFF), render (\d+)x(\d+), ([^\n]+)\n")
COMPARE_UPSCALER_MAX_FLIP = 0.05  # only "the same picture": an SDK does not give the same bytes on two backends


def check_compare_upscaler(viewer: str, mode: str, pair: str, work: Path, sdks: list[str]) -> int:
    """Plan F9 Task 10: --compare with an upscaler (see the module docstring)."""
    shot = work / f"compare_{mode}.png"
    shot.unlink(missing_ok=True)
    rc, out = run([viewer, "--compare", pair, "--compare-out", str(shot), "--frames", "40", "--cvar", f"r.Upscaler.Mode={mode}",
                   "--cvar", "r.HDR.Force=1"] +  # the same path to the output on a side whose upscaler is off
                  compare_scene(work))
    if backend_absent(rc, out):
        print("SKIP: backend not available on this machine (viewer exit 3)")
        return SKIP
    if rc != 0 or "validation messages: 0" not in out or not shot.is_file():
        print(f"FAIL: exit {rc}, or validation messages, or no {shot}")
        return 1
    sides = {m[0]: m[1:] for m in COMPARE_UPSCALER_LOG.findall(out)}  # the last line of each
    print(f"compare {pair} with {mode}: {sides}")
    for backend in pair.split(","):
        state, width, height, text = sides.get(backend, ("", "0", "0", ""))
        off = "" if mode.lower() in sdks else f"built without the {'AMD FSR' if mode == 'FSR' else 'NVIDIA DLSS'} SDK"
        off = off or ("the AMD FSR SDK 2.4 has no D3D11 backend" if (mode, backend) == ("FSR", "d3d11") else "")
        size = (int(width), int(height))
        # The ratio of the quality Quality is 1.5; an SDK rounds its own way.
        right = size == COMPARE_SIZE if off else all(abs(size[i] - COMPARE_SIZE[i] / 1.5) <= 2 for i in (0, 1))
        if state != ("OFF" if off else "ON") or not text.startswith(off or mode) or not right:
            print(f"FAIL: {backend}: {state} at {size}, '{text}'")
            return 1
    parts = halves(shot)
    if parts is None:
        return 1
    for i, rgba in enumerate(parts):
        write_png(work / f"half_{i}.png", *COMPARE_SIZE, rgba)
        centre, corner = pixel(work / f"half_{i}.png", 200, 150), pixel(work / f"half_{i}.png", 395, 295)
        # The HDR path shows the background 0,0,255 darker (docs/scalability.md, "The HDR path").
        if corner[:2] != (0, 0) or corner[2] < 200 or sum(abs(centre[c] - corner[c]) for c in range(3)) < 60:
            print(f"FAIL: half {i}: centre {centre}, corner {corner}: not the model on the background colour")
            return 1
    flip = float(COMPARE_LOG.findall(out)[-1][2])
    if flip > COMPARE_UPSCALER_MAX_FLIP:
        print(f"FAIL: mean FLIP {flip} above {COMPARE_UPSCALER_MAX_FLIP}")
        return 1
    return 0


def check_own_window(base: list[str], work: Path) -> int:
    """Plan F7 Task 3 Step 0: with a second viewer open, the click goes to the viewer this script drives."""
    import threading
    shots = {n: work / f"own_window_{n}.png" for n in ("other", "driven")}
    for shot in shots.values():
        shot.unlink(missing_ok=True)

    def cmd(name: str, frames: str) -> list[str]:
        return base + ["--frames", frames, "--size", "800x600", "--screenshot", str(shots[name])]

    other_cmd = cmd("other", "1500")
    # The other viewer starts first, runs longer (vsync on: 1500 frames, about 25 s) and gets no input.
    other = subprocess.Popen(pinned([other_cmd[0], *(["--marked-input"] if _driver.marked_input else []), *other_cmd[1:]]), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                             encoding="utf-8", errors="replace")
    lines: list[str] = []
    first = threading.Event()

    def reader():
        for line in other.stdout:
            lines.append(line)
            if "first frame presented" in line:
                first.set()
        first.set()

    t = threading.Thread(target=reader, daemon=True)
    t.start()
    first.wait(TIMEOUT_S)
    windows: dict[str, int | None] = {}

    def drive() -> bool:
        windows["other"], windows["driven"] = find_viewer_window(other.pid), find_viewer_window()
        return other.poll() is None and post_click(*CHECKBOX)

    rc, out = run(cmd("driven", "600"), during=drive)
    try:
        other.wait(timeout=TIMEOUT_S)
    except subprocess.TimeoutExpired:
        end_hung(other, lines, f"the other viewer did not exit within {TIMEOUT_S} s")
        return 1
    t.join(5)
    print("--- the other viewer:\n" + "".join(lines), end="")
    if backend_absent(rc, out):
        print("SKIP: backend not available on this machine (viewer exit 3)")
        return SKIP
    if rc != 0 or other.returncode != 0:
        print(f"FAIL: exit {rc}, the other viewer {other.returncode}")
        return 1
    print(f"windows: {windows}")
    if not windows.get("other") or not windows.get("driven") or windows["other"] == windows["driven"]:
        print("FAIL: the two viewers were not told apart")
        return 1
    px = {n: pixel(shot, *UI_PROBE) for n, shot in shots.items()}
    print(f"own_window: probe {UI_PROBE} = {px} (background {BACKGROUND})")
    hidden = {n: all(abs(p[c] - BACKGROUND[c]) <= 3 for c in range(3)) for n, p in px.items()}
    if not hidden["driven"] or hidden["other"]:
        print("FAIL: the click did not turn the panels off in the driven viewer only")
        return 1
    return 0


def check_restart_pending(viewer: str, work: Path) -> int:
    """Plan F5 Task 7: a RequiresRestart cvar set from the console is pending, saved, and applied at the next start."""
    user = work / "user"
    shutil.rmtree(user, ignore_errors=True)
    text = "r.RHI.PreferredBackend d3d11"
    ini = user / "Engine.ini"

    def drive() -> bool:
        if not post_key("F1") or not settle() or not post_chars(text) or not post_key("Enter"):
            return False
        # The console line is waited for, never retyped (a second Enter would run the command twice).
        if not wait_log(f"viewer: console: {text}"):
            return False
        # Scalability tab + Save, reposted until the save is logged and Engine.ini exists (both clicks are idempotent).
        for attempt in range(5):
            for p in (TAB_SCALABILITY, SCAL_SAVE):
                if not post_click(*p) or not settle():
                    return False
            if wait_log("viewer: saved", 2.0) and ini.is_file():
                return True
            print(f"drive: Save not logged after attempt {attempt + 1}: reposting the clicks")
        return False

    rc, out = run([viewer, "--backend", "vulkan", "--size", "800x600", "--frames", "900", "--user-dir", str(user)],
                  during=drive)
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
    ap.add_argument("--backend", required=True, help="compare, compare_window: a pair, <A>,<B>")
    ap.add_argument("--has", choices=["hrtf", "voice"], action="append", default=[],
                    help="audio, audio_minimise: the viewer was built with ENG_AUDIO_HRTF, ENG_AUDIO_VOICE")
    ap.add_argument("--check", required=True, choices=["frames", "resize", "ui", "click", "glb", "dragdrop", "orbit",
                                                       "anim", "dragdrop_anim", "layers", "timeline", "console",
                                                       "scalability", "captable", "restart_pending",
                                                       "material", "own_window", "splats", "interact", "backend_switch",
                                                       "backend_switch_variant", "backend_switch_fail", "backend_switch_async",
                                                       "compare", "compare_window", "post", "script_input", "upscaler", "upscaler_dlss",
                                                       "compare_fsr", "compare_dlss", "audio", "audio_minimise"])
    ap.add_argument("--work", required=True)
    ap.add_argument("--golden", help="the golden CLI (backend_switch*, compare)")
    ap.add_argument("--shader-dir", help="the build's shader library (backend_switch_fail)")
    ap.add_argument("--script-input", action="store_true", help="the input of the check goes into --script (ScriptDriver)")
    ap.add_argument("--sdks", default="", help="the upscaler SDKs of the build, e.g. fsr,dlss,xess (upscaler*, compare_fsr, compare_dlss)")
    a = ap.parse_args(argv)
    global use_script
    use_script = a.script_input or WAYLAND or MACOS
    if (WAYLAND or MACOS) and a.check in NEEDS_WINDOW:
        print(f"SKIP: {NEEDS_WINDOW[a.check]}")
        return SKIP
    work = Path(a.work)
    work.mkdir(parents=True, exist_ok=True)
    base = [a.viewer, "--backend", a.backend]
    if a.backend == "d3d12" and a.check in ("frames", "resize"):
        base.append("--gpu-validation")  # plan F7 D6

    if a.check == "compare":
        return check_compare(a.viewer, a.golden, a.backend, work)
    if a.check == "compare_window":
        return check_compare_window(a.viewer, a.backend, work)
    if a.check == "post":
        return check_post(base, work)
    if a.check == "audio":
        return check_audio(base, work, a.has)
    if a.check == "audio_minimise":
        return check_audio_minimise(base, work, a.has)
    if a.check == "script_input":
        return check_script_input(base, work)
    sdks = [name for name in a.sdks.split(",") if name]
    if a.check in ("upscaler", "upscaler_dlss"):
        return check_upscaler(base, work, sdks, a.check == "upscaler_dlss")
    if a.check in ("compare_fsr", "compare_dlss"):
        return check_compare_upscaler(a.viewer, a.check.split("_")[1].upper(), a.backend, work, sdks)
    if a.check == "backend_switch":
        return check_backend_switch(a.viewer, a.golden, work)
    if a.check == "backend_switch_variant":
        return check_backend_switch_variant(a.viewer, a.golden, work)
    if a.check == "backend_switch_fail":
        return check_backend_switch_fail(a.viewer, a.golden, Path(a.shader_dir), work)
    if a.check == "backend_switch_async":
        return check_backend_switch_async(a.viewer, work)
    if a.check == "console":
        return check_console(base, work)
    if a.check == "scalability":
        return check_scalability(base, work)
    if a.check == "captable":
        return check_captable(base, work)
    if a.check == "material":
        return check_material(base, work)
    if a.check == "splats":
        return check_splats(base, work)
    if a.check == "own_window":
        return check_own_window(base, work)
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
        models = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models"
        helmet = models / "DamagedHelmet" / "glTF-Binary" / "DamagedHelmet.glb"
        game = models / "ABeautifulGame" / "glTF" / "ABeautifulGame.gltf"
        for f in (helmet, game) if a.check == "dragdrop" else (helmet,):
            if not f.is_file():
                print(f"FAIL: {f} missing (run scripts/fetch_assets.py)")
                return 1
        opts = ["--frames", "120" if a.check == "glb" else "300", "--size", "800x600", "--cvar", "r.Background=Color",
                "--cvar", "r.Background.Color=0,0,1"]

        def replace_drop() -> bool:
            return post_drop(game) and wait_log(f"viewer: loading {game.resolve()}") and post_drop(helmet)

        runs = [("glb", [str(helmet)], None)] if a.check == "glb" else \
            [("dragdrop", [], lambda: post_drop(helmet)), ("dragdrop_replace", [], replace_drop)]
        for name, scene, during in runs:
            shot = work / f"{name}.png"
            shot.unlink(missing_ok=True)
            rc, out = run(base + scene + opts + ["--screenshot", str(shot)], during=during)
            if backend_absent(rc, out):
                print("SKIP: backend not available on this machine (viewer exit 3)")
                return SKIP
            if rc != 0:
                print(f"FAIL: exit {rc}")
                return 1
            if "validation messages: 0" not in out:
                print("FAIL: 'validation messages: 0' not in the viewer log")
                return 1
            if a.check == "dragdrop" and (error := drop_log_error(out, helmet, game if "replace" in name else None)):
                print(f"FAIL: {name}: {error}")
                return 1
            centre, corner = pixel(shot, 400, 300), pixel(shot, 790, 590)
            print(f"{name}: centre (400, 300) = {centre}, corner (790, 590) = {corner}")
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
        # A Wayland window does not learn that it is minimised, and nothing can restore it (Window.h).
        minimised = "1x1" if WAYLAND else "0x0"
        height = "720"
        clamped = re.search(r"script: client 1280x(\d+)\n", out) if MACOS else None
        if clamped and int(clamped[1]) < 720:
            # macOS makes no window higher than the work area (Window.h: the OS may clamp the size): the client area is that
            # height or, at most, a title bar less.
            area = re.search(r"viewer: work area \d+x(\d+), scale ([\d.]+)\n", out)
            if not area:
                print("FAIL: no work area in the viewer log")
                return 1
            height, work = clamped[1], int(area[1])
            if not work - TITLE_BAR * float(area[2]) <= int(height) <= work:
                print(f"FAIL: a client height of {height}, with a work area of {work} and scale {area[2]}")
                return 1
        for needle in ("script: client 800x600", "script: client 1x1", f"script: minimised client {minimised}",
                       "script: restored", f"script: client 1280x{height}\n", "validation messages: 0"):
            if needle not in out:
                print(f"FAIL: '{needle.strip()}' not in the viewer log")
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
    # ctest gives a pipe in the ANSI code page: cp1252 has no "ı" of the --work paths (cp1254 of a Turkish Windows does).
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
