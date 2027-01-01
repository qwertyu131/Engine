"""scripts/android_run.py with a fake adb: paths, exit codes, time limit (plan F11 Task 4). No device."""
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "scripts"))
import android_run as ar  # noqa: E402


class FakeAdb:
    def __init__(self, devices="emulator-5554\tdevice", code=0, output="", hang=False):
        self.devices, self.code, self.output, self.hang, self.calls = devices, code, output, hang, []

    def __call__(self, cmd, **kw):
        self.calls.append(cmd[1:])
        if cmd[1] == "devices":
            return SimpleNamespace(returncode=0, stdout=f"List of devices attached\n{self.devices}\n", stderr="")
        if cmd[3] == "shell" and "2>&1" in cmd[4]:
            if self.hang:
                raise subprocess.TimeoutExpired(cmd, kw["timeout"], output=b"last line\n")
            return SimpleNamespace(returncode=self.code, stdout=self.output, stderr="")
        return SimpleNamespace(returncode=0, stdout="", stderr="")

    def program_line(self):
        return next(c[3] for c in self.calls if c[2:3] == ["shell"] and "2>&1" in c[3])


class AndroidRunTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory(dir=REPO / "tests", prefix="çalışma dizini ")
        self.addCleanup(self.dir.cleanup)
        self.exe = Path(self.dir.name) / "prog"
        self.exe.write_bytes(b"x")

    def test_exit_code_and_output_come_back(self):
        adb = FakeAdb(code=4, output="validation error\n")
        self.assertEqual(ar.Device("adb", run=adb).run(self.exe, []), (4, "validation error\n"))

    def test_repository_paths_are_mapped_and_quoted(self):
        adb = FakeAdb()
        ar.Device("adb", run=adb).run(self.exe, ["--scene", str(self.exe), "--cvar", "a=1 2", "builtin:triangle"])
        name = Path(self.dir.name).name
        line = adb.program_line()
        self.assertIn(f"'/data/local/tmp/eng/repo/tests/{name}/prog' --scene '/data/local/tmp/eng/repo/tests/{name}/prog'", line)
        self.assertIn("--cvar 'a=1 2' builtin:triangle", line)

    def test_the_folder_of_an_output_may_have_a_space(self):
        adb = FakeAdb()
        ar.Device("adb", run=adb).run(self.exe, [], pull=[Path(self.dir.name) / "a.png"])
        there = ar.device_path(Path(self.dir.name))
        self.assertIn(["-s", "emulator-5554", "shell", f"mkdir -p '{there}' && rm -f '{there}/a.png'"], adb.calls)

    def test_a_directory_is_pushed_into_its_parent(self):
        adb = FakeAdb()
        ar.Device("adb", run=adb).push(REPO / "tests" / "golden" / "fixtures")
        self.assertIn(["-s", "emulator-5554", "push", "--sync", str(REPO / "tests" / "golden" / "fixtures"),
                       "/data/local/tmp/eng/repo/tests/golden/"], adb.calls)

    def test_a_scratch_directory_goes_there_and_back(self):
        adb = FakeAdb()
        work = Path(self.dir.name) / "work"
        ar.Device("adb", run=adb).run(self.exe, [str(work / "a.png")], sync=work)
        there = ar.device_path(work)
        moves = [c[2:] for c in adb.calls if c[2:3] in (["push"], ["pull"])]
        self.assertEqual(moves[1:], [["push", f"{work}/.", there], ["pull", f"{there}/.", str(work)]])
        self.assertIn(["-s", "emulator-5554", "shell", f"rm -rf '{there}' && mkdir -p '{there}'"], adb.calls)

    def test_it_starts_in_the_current_directory(self):
        adb = FakeAdb()
        before = os.getcwd()
        self.addCleanup(os.chdir, before)
        os.chdir(REPO / "tests")
        ar.Device("adb", run=adb).run(self.exe, [])
        self.assertTrue(adb.program_line().startswith(f"mkdir -p {ar.ROOT}/repo/tests && cd {ar.ROOT}/repo/tests && "))

    def test_time_limit_keeps_the_last_output(self):
        code, out = ar.Device("adb", run=FakeAdb(hang=True)).run(self.exe, [], timeout=5)
        self.assertEqual(code, 124)
        self.assertIn("last line\nandroid_run: no end after 5 s", out)

    def test_no_device_and_two_devices(self):
        for devices, code, text in (("", 3, "none listed"), ("emulator-5554\toffline", 3, "offline"),
                                    ("a\tdevice\nb\tdevice", 2, "a, b")):
            with self.subTest(devices), self.assertRaises(ar.RunError) as e:
                ar.Device("adb", run=FakeAdb(devices=devices))
            self.assertEqual(e.exception.code, code)
            self.assertIn(text, str(e.exception))

    def test_a_path_outside_the_repository_is_refused(self):
        with self.assertRaises(ar.RunError) as e:
            ar.device_path("/etc/hosts")
        self.assertEqual(e.exception.code, 2)


if __name__ == "__main__":
    unittest.main()
