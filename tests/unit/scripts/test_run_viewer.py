"""tests/viewer/run_viewer.py (plan F7 Task 5 Step 0): posted input waits for the viewer's frame counter or log, never for a
fixed time. No viewer runs here: the counter, the window and PostMessageW are replaced."""
import contextlib
import importlib.util
import io
import os
import re
import subprocess
import unittest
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
