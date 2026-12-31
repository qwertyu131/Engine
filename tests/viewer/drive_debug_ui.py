"""Driven hand check of the viewer's debug UI (plan F5 Task 7 Step 3). Not a ctest: it runs the viewer interactively
(no --frames, so the first-run auto-detect and the default Config/ layers are exercised) and ends each run with a
posted WM_CLOSE. The viewer is never killed: a run that does not exit is reported as a HANG.

Usage:
    python tests/viewer/drive_debug_ui.py --viewer <exe> --work <dir> [--backends vulkan,d3d11]

Per backend B (the other backend O), with the K-E reference scene (tests/assets/f05/reference_scene.gltf) at 1280x720,
cwd = <work>/<B> (F12 screenshots land in <work>/<B>/Saved/Screenshots) and --user-dir <work>/<B>/user (emptied first):
    run 1 (interactive, no Engine.ini yet): the first-run auto-detect logs "viewer: autodetect level=" and
          "viewer: saved"; then F1 + `sg 1` + Enter (console), `r.RHI.PreferredBackend O` + Enter (pending), a click on
          the Scalability tab, on the ShadowQuality slider's level-0 end, on "Auto detect", on "Save", F12; a click on
          the Capabilities tab, F12; a click on the Frame tab, F12; WM_CLOSE. Checks: the log lines of every step, the
          run stays on B, Engine.ini holds r.Scalability.AutoDetected=1, sg.ShadowQuality and
          r.RHI.PreferredBackend=O, three screenshots exist.
    run 2 (interactive, no --backend, same user dir): starts on O (r.RHI.PreferredBackend), no auto-detect (the user ini
          exists); WM_CLOSE after 3 s.
Exit 0 = every check passed, 1 = a check failed (printed). Stdlib only, Windows only.
"""
from __future__ import annotations

import argparse
import importlib.util
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
_spec = importlib.util.spec_from_file_location("run_viewer", Path(__file__).with_name("run_viewer.py"))
rv = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(rv)

SCENE = REPO / "tests" / "assets" / "f05" / "reference_scene.gltf"
AUTO_DETECT = (62, 587)  # the Scalability tab's "Auto detect" button (18..106, 578..596)
# An interactive run has the Audio tab too (plan F17 Task 17, only with ENG_AUDIO=ON), so the tabs are narrower than in the runs of
# run_viewer.py. These points are on the tab with and without it.
TAB_CAPABILITIES = (185, 380)
TAB_FRAME = (237, 380)
TIMEOUT_S = 120 * rv.TIMEOUT_SCALE  # ENG_TEST_TIMEOUT_SCALE, as run_viewer.py


def post_close() -> bool:
    import ctypes
    user32 = ctypes.windll.user32
    user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
    hwnd = rv.find_viewer_window()
    if not hwnd:
        return False
    user32.PostMessageW(hwnd, 0x0010, 0, 0)  # WM_CLOSE
    print("close: posted WM_CLOSE", flush=True)
    return True


def run_interactive(cmd: list[str], cwd: Path, drive) -> tuple[int | None, str]:
    """Starts the viewer, waits for its first frame, calls drive(), and waits for the exit (never kills)."""
    cmd = [cmd[0], "--marked-input", *cmd[1:]]  # rv.post_click marks its messages
    print("run:", subprocess.list2cmdline(cmd), flush=True)
    proc = subprocess.Popen(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                            encoding="utf-8", errors="replace")
    rv.drive_viewer(proc.pid)
    lines: list[str] = []
    first = threading.Event()

    def reader():
        for line in proc.stdout:
            lines.append(line)
            if "first frame presented" in line:
                first.set()
        first.set()

    t = threading.Thread(target=reader, daemon=True)
    t.start()
    if not first.wait(TIMEOUT_S) or proc.poll() is not None:
        print("FAIL: the viewer did not present a frame")
    elif not drive(lines):
        print("FAIL: could not drive the running viewer")
        post_close()
    try:
        proc.wait(timeout=TIMEOUT_S)
    except subprocess.TimeoutExpired:
        print(f"HANG: viewer did not exit within {TIMEOUT_S} s (not killed): {subprocess.list2cmdline(cmd)}")
        return None, "".join(lines)
    t.join(5)
    out = "".join(lines)
    sys.stdout.write(out)
    return proc.returncode, out


def check_backend(viewer: str, b: str, other: str, work: Path) -> list[str]:
    fails: list[str] = []
    wd = work / b
    shutil.rmtree(wd, ignore_errors=True)
    user = wd / "user"
    user.mkdir(parents=True)

    def console(text: str) -> bool:
        ok = rv.post_key("F1")
        time.sleep(0.4)
        ok = ok and rv.post_chars(text) and rv.post_key("Enter")
        time.sleep(0.4)
        return ok

    def wait_for(lines: list[str], needle: str, count: int, limit_s: float = 60.0) -> bool:
        end = time.monotonic() + limit_s
        while time.monotonic() < end:
            if "".join(lines).count(needle) >= count:
                return True
            time.sleep(0.2)
        print(f"drive: '{needle}' x{count} not logged within {limit_s} s")
        return False

    def drive1(lines: list[str]) -> bool:
        time.sleep(2.0)
        ok = console("sg 1") and console(f"r.RHI.PreferredBackend {other}")
        # Auto detect blocks the frame loop (its benchmark scene and 40 frames: about 5 s in a Debug build); input
        # posted meanwhile reaches the viewer in one batch, so the next click waits for the button's autodetect line
        # (the second one: the first is the first-run auto-detect).
        for p in (rv.TAB_SCALABILITY, rv.SCAL_SHADOW_LOW_END, AUTO_DETECT, rv.SCAL_SAVE):
            ok = ok and rv.post_click(*p)
            time.sleep(1.0)
            if p == AUTO_DETECT:
                ok = ok and wait_for(lines, "viewer: autodetect level=", 2)
                time.sleep(1.0)
        for tab in (None, TAB_CAPABILITIES, TAB_FRAME):  # one F12 per tab, > 1 s apart (names carry seconds)
            if tab:
                ok = ok and rv.post_click(*tab)
                time.sleep(1.5)
            ok = ok and rv.post_key("F12")
            time.sleep(2.0)
        return post_close() and ok

    rc, out = run_interactive([viewer, "--backend", b, str(SCENE), "--size", "1280x720", "--user-dir", str(user)], wd,
                              drive1)
    if rc != 0 or "validation messages: 0" not in out:
        fails.append(f"{b} run 1: exit {rc} (or validation messages)")
    for needle in ("[info] ini: loaded", "viewer: autodetect level=", "viewer: saved", "viewer: console: sg 1\n",
                   "viewer: console> sg: every group = 1", f"pending: r.RHI.PreferredBackend={other}",
                   "viewer: sg ShadowQuality=0", "viewer: capabilities", f"[info] viewer: backend {b}:",
                   f"(wall clock, {b},"):
        if needle not in out:
            fails.append(f"{b} run 1: '{needle.strip()}' not in the log")
    if out.count("viewer: autodetect level=") < 2:
        fails.append(f"{b} run 1: the Auto detect button did not run (expected the first-run line and the button's)")
    ini = user / "Engine.ini"
    text = ini.read_text(encoding="utf-8") if ini.is_file() else ""
    for needle in ("r.Scalability.AutoDetected=1\n", "sg.ShadowQuality=", f"r.RHI.PreferredBackend={other}\n"):
        if needle not in text:
            fails.append(f"{b}: {ini} lacks '{needle.strip()}'")
    shots = sorted((wd / "Saved" / "Screenshots").glob("*.png")) if (wd / "Saved" / "Screenshots").is_dir() else []
    print(f"{b}: screenshots {[s.name for s in shots]}")
    if len(shots) < 3:
        fails.append(f"{b}: {len(shots)} F12 screenshots, expected 3")
    print(f"{b}: Engine.ini:\n{text}")

    def drive2(lines: list[str]) -> bool:
        time.sleep(3.0)
        return post_close()

    rc, out = run_interactive([viewer, str(SCENE), "--size", "1280x720", "--user-dir", str(user)], wd, drive2)
    if rc == 3 and rv.BACKEND_ABSENT in out:
        print(f"{b} run 2: {other} not available on this machine (skipped)")
        return fails
    if rc != 0 or f"[info] viewer: backend {other}:" not in out:
        fails.append(f"{b} run 2: exit {rc}, or not started on {other} from r.RHI.PreferredBackend")
    if "viewer: autodetect level=" in out:
        fails.append(f"{b} run 2: auto-detect ran again although the user ini exists")
    return fails


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--viewer", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--backends", default="vulkan,d3d11")
    a = ap.parse_args()
    work = Path(a.work).resolve()
    backends = a.backends.split(",")
    fails: list[str] = []
    for b in backends:
        other = "d3d11" if b == "vulkan" else "vulkan"
        fails += check_backend(str(Path(a.viewer).resolve()), b, other, work)
    for f in fails:
        print("FAIL:", f)
    print("drive_debug_ui:", "PASS" if not fails else f"{len(fails)} failure(s)")
    return 0 if not fails else 1


if __name__ == "__main__":
    sys.exit(main())
