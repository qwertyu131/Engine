"""scripts/check_rhi_cases.py (plan F13 Task 8): a case that vanishes, a new one, a reason without its case."""
import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "scripts"))
import check_rhi_cases  # noqa: E402

RULER = "=" * 79


class CheckRhiCases(unittest.TestCase):
    def run_with(self, names, backend, missing=None, text=None):
        """The script against a test program that prints `names` (or `text`)."""
        with tempfile.TemporaryDirectory() as tmp:
            text = text or "\n".join(["[doctest] listing all test case names", RULER, *names, RULER, "[doctest] unskipped: 2"])
            cases = Path(tmp, "cases.json")
            cases.write_text(json.dumps({"vulkan": ["a", "b", "win32"], "notOnMetal": missing or {"win32": "a window"}}))
            out = io.StringIO()
            real = check_rhi_cases.subprocess.run
            check_rhi_cases.subprocess.run = lambda *a, **k: type("R", (), {"stdout": text.encode()})
            try:
                with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
                    rc = check_rhi_cases.main(["--exe", "x", "--backend", backend, "--cases", str(cases)])
            finally:
                check_rhi_cases.subprocess.run = real
            return rc, out.getvalue()

    def test_equal(self):
        self.assertEqual(self.run_with(["a", "b"], "metal"), (0, "metal: 2 cases as listed\n"))
        self.assertEqual(self.run_with(["a", "b", "win32"], "vulkan")[0], 0)

    def test_a_case_vanished(self):
        self.assertEqual(self.run_with(["a"], "metal"), (1, "metal: missing in the program: b\n"))

    def test_a_new_case(self):
        self.assertEqual(self.run_with(["a", "b", "c", "win32"], "vulkan"), (1, "vulkan: not in the list: c\n"))

    def test_bad_input(self):
        self.assertEqual(self.run_with(["a"], "metal", missing={"gone": "x"})[0], 2)
        self.assertEqual(self.run_with(["a"], "metal", missing={"win32": " "})[0], 2)
        self.assertEqual(self.run_with([], "metal", text="FAIL")[0], 2)


if __name__ == "__main__":
    unittest.main()
