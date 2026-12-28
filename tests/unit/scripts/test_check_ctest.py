import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "scripts"))
import check_ctest  # noqa: E402


class CheckCtest(unittest.TestCase):
    def check(self, cases, names=None):
        """Exit code and output for {test name: junit status}, with the test names of the other machine."""
        with tempfile.TemporaryDirectory() as d:
            junit, other = Path(d, "junit.xml"), Path(d, "names.json")
            junit.write_text("<testsuite>" + "".join(
                f'<testcase name="{n}" status="{s}"/>' for n, s in cases.items()) + "</testsuite>", encoding="utf-8")
            args = [str(junit)]
            if names is not None:
                other.write_text(json.dumps({"kind": "ctestInfo", "tests": [{"name": n} for n in names]}), encoding="utf-8")
                args += ["--names", str(other)]
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                return check_ctest.main(args), out.getvalue()

    def test_every_test_ran(self):
        self.assertEqual(self.check({"a": "run", "b": "run"}), (0, "::notice title=ctest::2 tests, all passed%0Aa%0Ab\n"))

    def test_a_skipped_disabled_or_failed_test_is_an_error(self):
        code, out = self.check({"a": "run", "b": "notrun", "c": "disabled", "d": "fail"})
        self.assertEqual(code, 1)
        self.assertEqual(out, "::error title=ctest::3 of 4 tests did not pass: b (notrun), c (disabled), d (fail)\n")

    def test_no_test_at_all_is_an_error(self):
        self.assertEqual(self.check({}), (1, "::error title=ctest::no test ran\n"))

    def test_names_are_compared(self):
        self.assertEqual(self.check({"a": "run", "m": "run"}, ["a"])[0], 0)
        code, out = self.check({"a": "run", "m": "run"}, ["a", "z", "y"])
        self.assertEqual(code, 1)
        self.assertIn("::error title=ctest names::missing here: y, z\n", out)
        self.assertIn("only here: m", out)

    def test_an_empty_name_list_is_an_error(self):
        self.assertEqual(self.check({"a": "run"}, [])[0], 1)


if __name__ == "__main__":
    unittest.main()
