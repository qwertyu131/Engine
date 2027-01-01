import sys
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "scripts"))
import ci_annotate_failures as caf  # noqa: E402

XML = """<testsuite>
<testcase name="a.ok" time="1" status="run"><system-out>error: not mine</system-out></testcase>
<testcase name="b.bad" time="2" status="fail"><failure message="Failed"/><system-out>hello
CHECK FAILED: 50% off
bye</system-out></testcase>
<testcase name="c.slow" time="9" status="fail"><failure message="Timeout"/><system-out>last line</system-out></testcase>
</testsuite>"""


class CiAnnotateFailures(unittest.TestCase):
    def test_only_failed_tests_with_decisive_lines(self):
        lines = caf.annotations(caf.failures(ET.fromstring(XML)))
        self.assertEqual(lines, [
            "::error title=2 failed tests::b.bad (Failed 2 s)%0Ac.slow (Timeout 9 s)",
            "::error title=b.bad::Failed 2 s%0ACHECK FAILED: 50%25 off",
            "::error title=c.slow::Timeout 9 s%0Alast line",
        ])

    def test_no_failure_writes_nothing(self):
        self.assertEqual(caf.annotations([]), [])

    def test_the_values_of_a_failed_check_are_kept(self):
        out = "a.cpp:9: ERROR: CHECK( a == b ) is NOT correct!\n  values: CHECK( 1 == 2 )\n  logged: name := Fox\n          k := 3\nnoise"
        self.assertEqual(caf.excerpt(out), out[:-len("\nnoise")])

    def test_the_log_of_the_engine_follows_the_failed_checks(self):
        log = "[error] vulkan validation: wanted by the test\n" * 100
        self.assertEqual(caf.excerpt(log + "a.cpp:9: ERROR: CHECK( a ) is NOT correct!").splitlines()[:2],
                         ["a.cpp:9: ERROR: CHECK( a ) is NOT correct!", "[error] vulkan validation: wanted by the test"])

    def test_the_reason_of_a_metal_assertion_is_kept(self):
        text = caf.excerpt("a\n-[X endEncoding]:7504: failed assertion `End Encoding Validation\nno draw calls\nsecond\n'\nb\nc")
        self.assertEqual(text, "-[X endEncoding]:7504: failed assertion `End Encoding Validation\nno draw calls\nsecond\n'")

    def test_crash_frames_follow_the_decisive_lines(self):
        self.assertEqual(caf.excerpt("[crash]   #0 a.dll+0x1\nnoise\n[crash] first-chance EXCEPTION at 0x1"),
                         "[crash] first-chance EXCEPTION at 0x1\n[crash]   #0 a.dll+0x1")

    def test_a_sanitizer_report_keeps_its_frames(self):
        report = """[doctest] run with error
==7==ERROR: RealtimeSanitizer: unsafe-library-call
Intercepted call to real-time unsafe function `malloc' in real-time context!
    #0 0x55 in malloc (/home/runner/work/Engine/Engine/build/t+0x1) (BuildId: ab)
    #1 0x56 in write /home/runner/work/Engine/Engine/tests/a.cpp:3:4
SUMMARY: noise
"""
        self.assertEqual(caf.excerpt(report + report), """==7==ERROR: RealtimeSanitizer: unsafe-library-call
Intercepted call to real-time unsafe function `malloc' in real-time context!
    #0 0x55 in malloc
    #1 0x56 in write tests/a.cpp:3:4""")

    def test_build_log_gives_distinct_errors_messages_first(self):
        log = "ld: warning: built for newer version\nFAILED: a.o\na.cpp:1:2: error: no type\nnote\na.cpp:1:2: error: no type\nld: undefined reference to `f'"
        self.assertEqual(caf.build_annotations(log), [
            "::error title=build errors::a.cpp:1:2: error: no type%0Ald: undefined reference to `f'%0AFAILED: a.o"])
        self.assertEqual(caf.build_annotations("all fine"), [])

    def test_macos_linker_and_cmake_errors(self):
        log = """Undefined symbols for architecture arm64:
  "_f", referenced from:
      _main in main.o
ld: symbol(s) not found for architecture arm64
CMake Error at a/CMakeLists.txt:7 (message):
  no such variant

  second paragraph
Call Stack (most recent call first):
  CMakeLists.txt:3 (include)
-- Configuring incomplete, errors occurred!"""
        self.assertEqual(caf.build_annotations(log), [
            "::error title=build errors::Undefined symbols for architecture arm64:%0A\"_f\", referenced from:%0A"
            "ld: symbol(s) not found for architecture arm64%0ACMake Error at a/CMakeLists.txt:7 (message):%0A"
            "no such variant%0Asecond paragraph%0ACall Stack (most recent call first):%0ACMakeLists.txt:3 (include)"])

    def test_stays_inside_the_limit_of_github(self):
        lines = caf.annotations([(f"t{i}", "Failed", "error " * 5000) for i in range(30)])
        self.assertEqual(len(lines), 10)
        self.assertIn("t29", lines[0])
        self.assertLess(max(map(len, lines)), 3200)


if __name__ == "__main__":
    unittest.main()
