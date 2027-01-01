"""tests/viewer/run_viewer.py (plan F7 Task 5 Step 0): posted input waits for the viewer's frame counter or log, never for a
fixed time. No viewer runs here: the counter, the window and PostMessageW are replaced."""
import contextlib
import importlib.util
import io
import os
import re
import subprocess
import sys
import tempfile
import unittest
import unittest.mock
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parents[3]
SOURCE = REPO / "tests" / "viewer" / "run_viewer.py"


def load():
    spec = importlib.util.spec_from_file_location("run_viewer_under_test", SOURCE)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


class WaitTest(unittest.TestCase):
    def setUp(self):
        self.rv = load()

    def quiet(self, fn, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            return fn(*args), out.getvalue()

    def test_wait_frames_returns_after_n_more_frames(self):
        seen = []

        def frames(_hwnd):
            seen.append(100 + len(seen) // 3)  # a frame every third poll
            return seen[-1]

        self.rv.presented_frames = frames
        ok, _ = self.quiet(self.rv.wait_frames, 1, 2)
        self.assertTrue(ok)
        self.assertEqual(seen[-1], 102)

    def test_a_viewer_that_stops_presenting_is_a_failure_with_an_end_time(self):
        self.rv.presented_frames = lambda _hwnd: 7
        ok, log = self.quiet(self.rv.wait_until, lambda: False, "2 more frames (after 7)", 0.05)
        self.assertFalse(ok)
        self.assertIn("wait: no 2 more frames (after 7) within 0.05 s", log)

    def test_wait_log_sees_a_line_that_arrives_later(self):
        self.rv._viewer_log = lines = ["viewer: first frame presented\n"]
        polls = []
        real = self.rv.wait_until

        def counted(reached, *args):
            def step():
                polls.append(1)
                if len(polls) == 3:
                    lines.append("viewer: play\n")
                return reached()
            return real(step, *args)

        self.rv.wait_until = counted
        ok, _ = self.quiet(self.rv.wait_log, "viewer: play", 5.0)
        self.assertTrue(ok)
        self.assertEqual(len(polls), 3)

    def test_only_the_two_poll_loops_sleep(self):
        text = SOURCE.read_text(encoding="utf-8")
        self.assertEqual(re.findall(r"^def (\w+)(?:(?!^def ).)*?time\.sleep", text, re.M | re.S),
                         ["find_viewer_window", "wait_until"])
        self.assertEqual(text.count("time.sleep("), 2)


class HungViewerTest(unittest.TestCase):
    """Plan F10 M1b: a viewer that does not exit is a failure, and it is ended after a dump of its state."""

    def hang(self, code: str) -> str:
        """run() with a child process that never ends; the log. The child has to be gone afterwards."""
        rv, children = load(), []
        rv.pinned = lambda cmd: [sys.executable, "-u", "-c", code]
        rv.TIMEOUT_S = 4  # the start of Python included, on a busy machine
        real = subprocess.Popen

        def popen(*args, **kwargs):
            children.append(real(*args, **kwargs))
            return children[-1]

        out = io.StringIO()
        with unittest.mock.patch.object(rv.subprocess, "Popen", popen), contextlib.redirect_stdout(out):
            result = rv.run(["viewer.exe", "--frames", "1"])
        try:
            self.assertEqual(result, (None, ""))
            self.assertEqual(len(children), 1)
            self.assertIsNotNone(children[0].poll(), "the viewer still runs")
        finally:
            children[0].kill()
            children[0].wait()
        return out.getvalue()

    def test_a_viewer_that_waits_is_ended_after_its_last_log_lines(self):
        log = self.hang("import time\nfor i in range(100): print('line', i)\ntime.sleep(300)")
        self.assertRegex(log, r"HANG: viewer did not exit within 4 s: viewer.exe --marked-input --frames 1")
        self.assertIn("line 99\n", log)
        self.assertNotIn("line 50\n", log)
        self.assertRegex(log, r"HANG: process \d+ used 0\.\d\d s of CPU time in the last \d+\.\d s \(\d+\.\d\d s in all\)")
        self.assertRegex(log, r"HANG: process \d+ ended by this script")

    def test_a_viewer_that_spins_shows_its_cpu_time(self):
        log = self.hang("while True: pass")
        used = float(re.search(r"used (\d+\.\d\d) s of CPU time in the last", log).group(1))
        self.assertGreater(used, 0.0)

    def test_every_hang_of_the_script_ends_its_process(self):
        text = SOURCE.read_text(encoding="utf-8")
        self.assertNotIn("not killed", text)
        self.assertEqual(re.findall(r"except subprocess\.TimeoutExpired:\n +(\w+)\(", text), ["end_hung", "end_hung"])


class MarkedMouseTest(unittest.TestCase):
    """Plan F7 Task 10 Step 0: the viewer takes only marked mouse messages (WindowDesc::markedMouseOnly)."""

    def test_mouse_messages_are_marked_and_follow_an_unmarked_move(self):
        rv, posted = load(), []

        class User32:
            @staticmethod
            def PostMessageW(*message):
                posted.append(message)
                return 1

        self.assertTrue(rv.post_message(User32, 7, 0x0201, 1, 0x20003))  # WM_LBUTTONDOWN
        self.assertTrue(rv.post_message(User32, 7, 0x0100, 0x20, 0))     # WM_KEYDOWN
        stray = (rv.STRAY[1] << 16) | rv.STRAY[0]
        self.assertEqual(posted, [(7, 0x0200, 1, stray), (7, 0x0201, 1 | 1 << 32, 0x20003), (7, 0x0100, 0x20, 0)])

    def test_the_mark_is_the_one_of_the_facade(self):
        text = (REPO / "include" / "engine" / "Window.h").read_text(encoding="utf-8")
        self.assertIn("kMarkedMouse = uint64_t{1} << 32;", text)
        self.assertEqual(load().MOUSE_MARK, 1 << 32)


class ScriptDriverTest(unittest.TestCase):
    """Plan F12 Task 10: with --script-input the input of a check becomes --script actions before the viewer starts."""

    def run_viewer(self, during, log, options=()):
        rv, commands = load(), []
        rv.pinned = lambda cmd: cmd
        rv.use_script = True

        class Viewer:
            pid, returncode = 1, 0

            def __init__(self, cmd, **_kwargs):
                commands.append(cmd)
                self.stdout = io.StringIO(log)

            def wait(self, timeout):
                pass

        out = io.StringIO()
        with mock.patch.object(rv.subprocess, "Popen", Viewer), contextlib.redirect_stdout(out):
            code, _ = rv.run(["viewer", "a.glb", *options], during=lambda: during(rv))
        self.assertIsNone(rv._script)
        if not commands:
            return code, None, out.getvalue()
        return code, commands[0][commands[0].index("--script") + 1], out.getvalue()

    def test_one_action_after_the_other(self):
        code, script, _ = self.run_viewer(lambda rv: (
            rv.post_click(1, 2) and rv.settle() and rv.post_drag(1, 2, 3, 4, True) and rv.post_drag(1, 2, 3, 4, False, right=True)
            and rv.post_drag(1, 2, 1, 2, False, wheel=-6) and rv.post_chars("a b") and rv.post_key("Enter")), "")
        self.assertEqual(code, 0)
        # each action starts after the frames of the one before, and 2 more; settle: 5 more
        self.assertEqual(script, "click:1,2@5;drag:1,2,3,4@15;key:F@26;rightdrag:1,2,3,4@30;wheel:1,2,-6@41;type:a b@45;key:Enter@50")

    def test_the_awaited_lines_are_looked_for_after_the_run(self):
        drop = Path("new.glb")
        code, script, _ = self.run_viewer(lambda rv: rv.post_drop(drop), f"viewer: dropped {drop.resolve()}\n")
        self.assertEqual((code, script), (0, f"drop:{drop.resolve()}@5"))
        code, _, out = self.run_viewer(lambda rv: rv.post_drop(drop) and rv.wait_log("viewer: play"), "viewer: dropped x\n")
        self.assertEqual(code, 1)
        self.assertIn("FAIL: not in the viewer log: ['viewer: play']", out)


    def test_input_past_the_last_frame_is_an_error(self):
        # click: frames 5 to 7, and 2 more until the viewer has handled it
        for frames, code in (("10", 0), ("9", 1)):
            with self.subTest(frames):
                got, script, out = self.run_viewer(lambda rv: rv.post_click(1, 2), "", ["--frames", frames])
                self.assertEqual((got, script is None), (code, code == 1))
                self.assertEqual("FAIL: the script needs 10 frames, the viewer draws 9" in out, code == 1)


class MacTest(unittest.TestCase):
    """Plan F13 Task 9: no program reads or drives the window of another one on macOS without the user's permission."""

    def setUp(self):
        with mock.patch.object(sys, "platform", "darwin"):
            self.rv = load()

    def main(self, check, log="viewer: backend not available: no device\n", exit_code=3, expected=77):
        commands, out = [], io.StringIO()

        class Viewer:
            pid, returncode = 1, exit_code

            def __init__(self, cmd, **_kwargs):
                commands.append(cmd)
                self.stdout = io.StringIO(log)

            def wait(self, timeout):
                pass

        with tempfile.TemporaryDirectory() as work, mock.patch.object(self.rv.subprocess, "Popen", Viewer), \
                contextlib.redirect_stdout(out):
            code = self.rv.main(["--viewer", "viewer", "--backend", "metal", "--check", check, "--work", work])
        self.assertEqual(code, expected, out.getvalue())
        return commands, out.getvalue()

    def test_the_input_is_a_script(self):
        commands, _ = self.main("click")
        self.assertEqual(len(commands), 1)
        x, y = self.rv.CHECKBOX
        self.assertEqual(commands[0][commands[0].index("--script") + 1], f"click:{x},{y}@5")
        self.assertNotIn("--marked-input", commands[0])  # Error{2} of Window::create

    def test_checks_that_need_the_window_say_why_they_are_skipped(self):
        for check in ("own_window", "compare_window"):
            commands, out = self.main(check)
            self.assertEqual(commands, [])
            self.assertRegex(out, r"^SKIP: .*macOS")

    def test_resize_takes_the_height_that_the_screen_leaves(self):
        # AppKit makes no window higher than the screen: 1280x656 on the 1024 x 768 screen of a runner (run 52704691935).
        # The viewer logs the work area; a client area that is higher, or lower by more than a title bar, is wrong.
        log = "".join(f"viewer: frame {n} script: {step}\n" for n, step in (
            (0, "client 800x600"), (12, "client 1x1"), (24, "minimised client 0x0"), (36, "restored, client 1x1"), (48, "client {}")))
        area = "viewer: work area 1024x{}, scale {}\n"
        for size, work, scale, code in (
                ("1280x720", 684, 1, 0), ("1280x656", 684, 1, 0), ("1280x656", 656, 1, 0), ("1280x1", 684, 1, 1), ("1280x721", 684, 1, 1),
                ("800x656", 684, 1, 1), ("1280x685", 684, 1, 1), ("1280x643", 684, 1, 1), ("1280x656", 1040, 1, 1),
                ("1280x640", 696, 2, 0)):
            with self.subTest(size=size, work=work):
                self.main("resize", area.format(work, scale) + log.format(size) + "viewer: validation messages: 0\n", 0, code)
        _, out = self.main("resize", log.format("1280x656") + "viewer: validation messages: 0\n", 0, 1)
        self.assertIn("no work area in the viewer log", out)


class KeyNamesTest(unittest.TestCase):
    def test_script_input_knows_every_key_of_the_facade(self):
        header = (REPO / "include" / "engine" / "Window.h").read_text(encoding="utf-8")
        body = re.sub(r"//.*", "", re.search(r"enum class Key : uint8_t \{(.*?)\};", header, re.S).group(1))
        keys = re.findall(r"\w+", body)
        self.assertIn("F1", keys)
        self.assertEqual(keys.pop(0), "None")
        names = re.findall(r"\bENG_KEY\((\w+)\)[,\s]", (REPO / "apps" / "viewer" / "main.cpp").read_text(encoding="utf-8"))
        self.assertEqual(sorted(n for n in names if n != "name"), sorted(keys))


class X11DriverTest(unittest.TestCase):
    """tests/viewer/drive_x11.py without an X server: which commands it runs."""

    def setUp(self):
        spec = importlib.util.spec_from_file_location("drive_x11_under_test", SOURCE.with_name("drive_x11.py"))
        self.mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(self.mod)
        self.driver, self.commands, self.output = self.mod.X11Driver(), [], ""

        def command(*args):
            self.commands.append(" ".join(str(a) for a in args))
            return True, self.output

        self.driver.command = command

    def test_input_is_real_input_after_the_window_got_the_focus(self):
        for event in (("move", 3, 4), ("down", 3, 4), ("up", 3, 4), ("right down", 3, 4), ("right up", 3, 4), ("wheel", 3, 4, -6),
                      ("wheel", 3, 4, 1), ("key", "Enter", True), ("key", "Enter", False), ("char", "r")):
            self.assertTrue(self.driver.send(7, event, 0))
        self.assertEqual(self.commands, ["xdotool " + c for c in (
            "windowraise 7 windowfocus 7", "mousemove --window 7 3 4", "mousedown 1", "mouseup 1", "mousedown 3", "mouseup 3",
            "click --repeat 6 --delay 20 5", "click --repeat 1 --delay 20 4", "keydown Return", "keyup Return",
            "type --delay 0 -- r")])
        # `xdotool <key or button command> --window` sends an event (XSendEvent) instead of making input (XTEST).
        self.assertEqual([c for c in self.commands if "--window" in c], ["xdotool mousemove --window 7 3 4"])

    def test_every_key_and_button_of_the_win32_driver(self):
        rv = load()
        self.assertEqual(set(self.driver.KEYS), set(rv.Win32Driver.KEYS))
        self.assertEqual(set(self.driver.BUTTONS), set(rv.Win32Driver.POINTER) - {"move"})

    def test_frame_counter(self):
        self.output = "_ENG_VIEWER_FRAMES(CARDINAL) = 42\n"
        self.assertEqual(self.driver.frames(7), 42)
        self.output = "_ENG_VIEWER_FRAMES:  not found.\n"
        self.assertEqual(self.driver.frames(7), 0)

    def test_windows_of_one_process(self):
        self.output = "7\n8\n"
        self.assertEqual(self.driver.windows(123), [7, 8])
        self.assertEqual(self.commands, ["xdotool search --all --onlyvisible --pid 123 --class ^eng$"])


class ExitWaitTest(unittest.TestCase):
    """run() waits 60 s for the viewer to exit, times ENG_TEST_TIMEOUT_SCALE (a loaded machine needs more)."""

    def exit_wait(self, scale):
        """The timeout of the wait for the viewer's exit, with the environment variable set to `scale` (None: unset)."""
        env = {k: v for k, v in os.environ.items() if k != "ENG_TEST_TIMEOUT_SCALE"}
        if scale is not None:
            env["ENG_TEST_TIMEOUT_SCALE"] = scale
        with mock.patch.dict(os.environ, env, clear=True):
            rv = load()
        rv.pinned = lambda cmd: cmd
        rv.drive_viewer = lambda _pid: None
        rv.end_hung = lambda _proc, _lines, what: print(f"HANG: {what}")  # it needs a real process
        waits = []

        class Viewer:
            pid, returncode, stdout = 1, 0, io.StringIO("")

            def __init__(self, *_args, **_kwargs):
                pass

            def wait(self, timeout):
                waits.append(timeout)
                raise subprocess.TimeoutExpired("viewer", timeout)

        out = io.StringIO()
        with mock.patch.object(rv.subprocess, "Popen", Viewer), contextlib.redirect_stdout(out):
            self.assertEqual(rv.run(["viewer"]), (None, ""))
        self.assertIn(f"HANG: viewer did not exit within {waits[0]} s", out.getvalue())
        return waits

    def test_default(self):
        self.assertEqual(self.exit_wait(None), [60])
        self.assertEqual(self.exit_wait("1"), [60])

    def test_scaled(self):
        self.assertEqual(self.exit_wait("3"), [180])


class DropLogTest(unittest.TestCase):
    """drop_log_error (plan F7 Task 7): a dropped file loads in the background."""

    def setUp(self):
        self.rv = load()
        self.new, self.old = Path("new.glb"), Path("old.gltf")
        new, old = self.new.resolve(), self.old.resolve()
        self.good = (f"viewer: dropped {old}\nviewer: loading {old}\nviewer: dropped {new}\n"
                     f"viewer: cancelled loading {old}\nviewer: loading {new}\nviewer: loaded {new} after 12 frames\n")

    def test_complete_log(self):
        self.assertIsNone(self.rv.drop_log_error(self.good, self.new))
        self.assertIsNone(self.rv.drop_log_error(self.good, self.new, self.old))

    def test_what_is_missing_is_named(self):
        for cut, text in (("dropped ", "viewer: dropped"), ("loading ", "viewer: loading"), ("loaded ", "viewer: loaded")):
            log = self.good.replace(f"viewer: {cut}{self.new.resolve()}", "")
            self.assertIn(text, self.rv.drop_log_error(log, self.new))
        self.assertIn("no frame", self.rv.drop_log_error(self.good.replace("after 12", "after 0"), self.new))
        self.assertIn("cancelled", self.rv.drop_log_error(self.good.replace("cancelled", "x"), self.new, self.old))
        self.assertIn("was shown", self.rv.drop_log_error(
            self.good + f"viewer: loaded {self.old.resolve()} after 3 frames\n", self.new, self.old))


if __name__ == "__main__":
    unittest.main()
