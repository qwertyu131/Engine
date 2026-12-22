"""scripts/run_medium.py (plan F6b Task 3 Step 0): argument handling, the child's environment and its exit code."""
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[3] / "scripts" / "run_medium.py"
sys.path.insert(0, str(SCRIPT.parent))

# Prints what the runner promises about the child: environment, working directory, integrity level.
REPORT = r"""
import ctypes, json, os, sys
from ctypes import wintypes as w
a = ctypes.WinDLL("advapi32"); k = ctypes.WinDLL("kernel32")
k.GetCurrentProcess.restype = w.HANDLE
a.OpenProcessToken.argtypes = [w.HANDLE, w.DWORD, ctypes.POINTER(w.HANDLE)]
a.GetTokenInformation.argtypes = [w.HANDLE, ctypes.c_int, w.LPVOID, w.DWORD, ctypes.POINTER(w.DWORD)]
a.GetSidSubAuthority.argtypes = [w.LPVOID, w.DWORD]; a.GetSidSubAuthority.restype = ctypes.POINTER(w.DWORD)
t = w.HANDLE(); n = w.DWORD(); buf = ctypes.create_string_buffer(256)
assert a.OpenProcessToken(k.GetCurrentProcess(), 8, ctypes.byref(t))
assert a.GetTokenInformation(t, 25, buf, 256, ctypes.byref(n))
layers = os.environ["VK_IMPLICIT_LAYER_PATH"]
print(json.dumps({"layers": layers, "entries": os.listdir(layers), "temp": os.environ["TEMP"], "tmp": os.environ["TMP"],
                  "cwd": os.getcwd(), "integrity": a.GetSidSubAuthority(ctypes.cast(buf, ctypes.POINTER(w.LPVOID))[0], 0)[0]}))
"""


def runner(*args, **kw):
    return subprocess.run([sys.executable, str(SCRIPT), *args], capture_output=True, text=True, timeout=60, **kw)


def child(code):
    return ["--", sys.executable, "-c", code]


class Arguments(unittest.TestCase):
    def test_options_end_at_the_first_double_dash(self):
        import run_medium
        args, command = run_medium.parse(["--log", "a.txt", "--", "tool", "--cwd", "x", "--", "y"])
        self.assertEqual((args.log, args.cwd, args.temp), ("a.txt", None, None))
        self.assertEqual(command, ["tool", "--cwd", "x", "--", "y"])

    def test_usage_errors(self):
        for argv in ([], ["--"], ["tool"], ["--log", "a.txt"], ["--unknown", "--", "tool"], ["--log", "--", "tool"],
                     ["--cwd", str(SCRIPT / "missing"), "--", "tool"]):
            with self.subTest(argv=argv):
                r = runner(*argv)
                self.assertEqual(r.returncode, 2, r.stderr)
                self.assertIn("usage: run_medium.py", r.stderr)

    def test_program_path(self):
        import run_medium
        self.assertEqual(run_medium.resolve("ctest"), "ctest")
        self.assertEqual(run_medium.resolve("build/x/tool.exe"), os.path.join(os.getcwd(), "build", "x", "tool.exe"))

    def test_exit_status_is_signed(self):
        import run_medium
        self.assertEqual([run_medium.exit_status(c) for c in (0, 77, 0xC0000005)], [0, 77, 0xC0000005 - (1 << 32)])


@unittest.skipUnless(sys.platform == "win32", "Windows only")
class Child(unittest.TestCase):
    def test_exit_code_is_passed_on(self):
        for code in (0, 1, 7, 77):
            with self.subTest(code=code):
                self.assertEqual(runner(*child(f"import sys; sys.exit({code})")).returncode, code)
        crash = runner(*child("import os; os._exit(0xC0000005 - (1 << 32))"))
        self.assertEqual(crash.returncode & 0xFFFFFFFF, 0xC0000005)

    def test_output_without_log(self):
        r = runner(*child("import sys; print('to stdout'); print('to stderr', file=sys.stderr)"))
        self.assertEqual((r.returncode, r.stdout.strip(), r.stderr.strip()), (0, "to stdout", "to stderr"))

    def test_log_cwd_temp_and_environment(self):
        with tempfile.TemporaryDirectory(prefix="run medium ") as d:
            log, temp = Path(d) / "log.txt", Path(d) / "own temp"
            r = runner("--log", str(log), "--cwd", d, "--temp", str(temp), *child(REPORT))
            self.assertEqual((r.returncode, r.stdout), (0, ""), log.read_text())
            first = json.loads(log.read_text())
            self.assertEqual(first["entries"], [])
            self.assertEqual((first["temp"], first["tmp"]), (str(temp), str(temp)))
            self.assertTrue(temp.is_dir())
            self.assertTrue(os.path.samefile(first["cwd"], d))
            self.assertLessEqual(first["integrity"], 0x2000)
            self.assertFalse(Path(first["layers"]).exists())  # removed with the run
            second = json.loads(runner(*child(REPORT)).stdout)
            self.assertNotEqual(first["layers"], second["layers"])  # one directory per run

    def test_a_command_that_does_not_start(self):
        r = runner("--", "no_such_program_f06b.exe")
        self.assertEqual(r.returncode, 2)
        self.assertIn("no_such_program_f06b.exe", r.stderr)


if __name__ == "__main__":
    unittest.main()
