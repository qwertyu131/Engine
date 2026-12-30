"""tests/viewer/run_viewer.py (plan F7 Task 5 Step 0): posted input waits for the viewer's frame counter or log, never for a
fixed time. No viewer runs here: the counter, the window and PostMessageW are replaced."""
import contextlib
import importlib.util
import io
import re
import subprocess
import sys
import unittest
import unittest.mock
from pathlib import Path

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
