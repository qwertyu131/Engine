"""scripts/ci/check_junit.py (plan F12 Task 2): a CI test step passes only with enough tests and no unlisted skip."""
import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "scripts" / "ci"))
import check_junit  # noqa: E402

# The shapes that ctest --output-junit writes: attributes and child elements as in the junit.xml of Actions run 52102834413
# (run, fail and notrun; that run had no disabled test).
RUN = '<testcase name="unit.a" classname="unit.a" time="1" status="run"><properties/><system-out>ok</system-out></testcase>'
FAILED = ('<testcase name="unit.f" classname="unit.f" time="1" status="fail"><failure message="Failed"/><properties/>'
          '<system-out>no</system-out></testcase>')
SKIPPED = ('<testcase name="unit.x" classname="unit.x" time="0" status="notrun"><skipped message="SKIP_RETURN_CODE=77"/>'
           '<properties/><system-out>SKIP</system-out></testcase>')
DISABLED = ('<testcase name="unit.d" classname="unit.d" time="0" status="disabled"><skipped message="Disabled"/><properties/>'
            '<system-out/></testcase>')


class CheckJunit(unittest.TestCase):
    def check(self, cases, *args):
        """(exit code, stdout, stderr) for a file with these test cases."""
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "junit.xml"
            path.write_text(f"<testsuite>{''.join(cases)}</testsuite>", encoding="utf-8")
            return self.run_main(str(path), *args)

    def run_main(self, *args):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            try:
                code = check_junit.main(list(args))
            except SystemExit as e:  # argparse
                code = e.code
        return code, out.getvalue(), err.getvalue()

    def test_all_passed(self):
        code, out, _ = self.check([RUN, RUN], "--min-tests", "2")
        self.assertEqual(code, 0)
        self.assertIn("2 run, 0 failed, 0 skipped", out)

    def test_failed_test_fails(self):
        code, out, _ = self.check([RUN, FAILED], "--min-tests", "1")
        self.assertEqual(code, 1)
        self.assertIn("failed: unit.f: Failed", out)

    def test_skipped_test_fails(self):
        for case, name in ((SKIPPED, "unit.x"), (DISABLED, "unit.d")):
            code, out, _ = self.check([RUN, case], "--min-tests", "1")
            self.assertEqual(code, 1)
            self.assertIn(f"skipped: {name}", out)

    def test_status_without_a_skipped_element_is_a_skip(self):
        code, _, _ = self.check([RUN, '<testcase name="unit.n" status="notrun"/>'], "--min-tests", "1")
        self.assertEqual(code, 1)

    def test_too_few_tests_fails(self):
        code, out, _ = self.check([RUN], "--min-tests", "2")
        self.assertEqual(code, 1)
        self.assertIn("1 tests ran, expected at least 2", out)

    def test_allowed_skip_prints_reason(self):
        code, out, _ = self.check([RUN, SKIPPED], "--min-tests", "1", "--allow-skip", "unit.x=needs a GPU")
        self.assertEqual(code, 0)
        self.assertIn("allowed skip: unit.x: needs a GPU", out)

    def test_allowed_skip_does_not_count_as_run(self):
        code, _, _ = self.check([RUN, SKIPPED], "--min-tests", "2", "--allow-skip", "unit.x=needs a GPU")
        self.assertEqual(code, 1)

    def test_allow_skip_does_not_excuse_a_failure(self):
        code, _, _ = self.check([RUN, FAILED], "--min-tests", "1", "--allow-skip", "unit.f=flaky")
        self.assertEqual(code, 1)

    def test_unused_allow_skip_is_printed(self):
        code, out, _ = self.check([RUN, SKIPPED], "--min-tests", "1", "--allow-skip", "unit.x=needs a GPU",
                                  "--allow-skip", "unit.a=it runs now", "--allow-skip", "unit.gone=renamed")
        self.assertEqual(code, 0)
        self.assertEqual([line for line in out.splitlines() if line.startswith("unused")],
                         ["unused --allow-skip: unit.a: no skipped test has this name",
                          "unused --allow-skip: unit.gone: no skipped test has this name"])

    def test_allow_skip_needs_a_reason(self):
        for value in ("unit.x", "unit.x=", "=why"):
            self.assertEqual(self.check([SKIPPED], "--min-tests", "0", "--allow-skip", value)[0], 2)

    def test_unreadable_file_is_exit_2(self):
        self.assertEqual(self.run_main("does-not-exist.xml", "--min-tests", "1")[0], 2)
        self.assertEqual(self.check(["<broken"], "--min-tests", "0")[0], 2)


if __name__ == "__main__":
    unittest.main()
