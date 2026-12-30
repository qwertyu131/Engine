"""Tests for scripts/build_metallib.py (plan F13 Task 4b; xcrun faked).

Run: python -m unittest tests/unit/scripts/test_build_metallib.py
The real compiler runs in the jobs of .github/workflows/metal.yml.
"""
from __future__ import annotations

import importlib.util
import io
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load(name: str):
    spec = importlib.util.spec_from_file_location(name, REPO / "scripts" / f"{name}.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


bm = _load("build_metallib")


class FakeXcrun:
    """`metal` writes the source's name into the .air file, `metallib` puts "lib:" before that."""

    def __init__(self, fail: dict[str, str] | None = None, missing: bool = False, warn: str = "") -> None:
        self.fail = fail or {}  # source file name -> "metal" or "metallib"
        self.missing = missing
        self.warn = warn
        self.calls: list[list[str]] = []
        self.airs: list[Path] = []

    def __call__(self, cmd: list[str]) -> tuple[int, str]:
        if self.missing:
            raise FileNotFoundError(cmd[0])
        self.calls.append(cmd)
        out = Path(cmd[cmd.index("-o") + 1])
        if cmd[3] == "metal":
            src = Path(cmd[cmd.index("-c") + 1])
            self.airs.append(out)
            if self.fail.get(src.name) == "metal":
                out.write_text("half", encoding="utf-8")
                return 1, f"{src}:3:1: error: unknown type name 'bogus'\n"
            out.write_text(src.name, encoding="utf-8")
            return 0, self.warn
        name = Path(cmd[4]).read_text(encoding="utf-8")
        if self.fail.get(name) == "metallib":
            out.write_text("half", encoding="utf-8")
            return 1, "error: cannot link\n"
        out.write_text("lib:" + name, encoding="utf-8")
        return 0, ""


class BuildMetallibTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name) / "ç lib"
        # The same file name in two directories, as in the layout <shader>/msl/<key>/ of compile_shaders.py.
        self.sources = [self.dir / "tri" / "msl" / k / f"tri.{e}.msl.metal" for k in ("a", "b") for e in ("PSMain", "VSMain")]
        for s in self.sources:
            s.parent.mkdir(parents=True, exist_ok=True)
            s.write_text("// msl\n", encoding="utf-8")
            s.with_suffix(".refl.json").write_text("{}", encoding="utf-8")

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def run_main(self, argv: list[str], runner) -> tuple[int, str, str]:
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            rc = bm.main(["--in", str(self.dir), *argv], runner=runner)
        return rc, out.getvalue(), err.getvalue()

    def libs(self) -> list[Path]:
        return sorted(self.dir.rglob("*.metallib"))

    def test_two_commands_per_file_for_each_sdk(self) -> None:
        for sdk, min_flag in (("macosx", "-mmacosx-version-min=13.0"), ("iphoneos", "-mios-version-min=16.0"),
                              ("iphonesimulator", "-mios-simulator-version-min=16.0")):
            with self.subTest(sdk=sdk):
                fake = FakeXcrun()
                rc, out, err = self.run_main(["--sdk", sdk, "--jobs", "1"], fake)
                self.assertEqual((rc, err), (0, ""))
                self.assertEqual(len(fake.calls), 8)
                for i, src in enumerate(sorted(self.sources)):
                    compile_cmd, link_cmd = fake.calls[2 * i], fake.calls[2 * i + 1]
                    air = compile_cmd[-1]
                    self.assertEqual(compile_cmd, ["xcrun", "-sdk", sdk, "metal", "-std=metal3.0", min_flag,
                                                   "-fno-fast-math", "-c", str(src), "-o", air])
                    self.assertEqual(link_cmd, ["xcrun", "-sdk", sdk, "metallib", air, "-o",
                                                str(src.with_suffix(".metallib"))])
                self.assertEqual(out.splitlines()[-1], f"{sdk}: PASS 4 FAIL 0")

    def test_options_reach_the_command_line(self) -> None:
        fake = FakeXcrun()
        rc, _, _ = self.run_main(["--sdk", "macosx", "--std", "metal3.1", "--min-os", "13.3", "--xcrun", "/x/xcrun"], fake)
        self.assertEqual(rc, 0)
        first = next(c for c in fake.calls if c[3] == "metal")
        self.assertEqual(first[0], "/x/xcrun")
        self.assertIn("-std=metal3.1", first)
        self.assertIn("-mmacosx-version-min=13.3", first)

    def test_library_next_to_each_text_and_no_air_file_left(self) -> None:
        fake = FakeXcrun()
        rc, _, _ = self.run_main(["--sdk", "macosx", "--jobs", "4"], fake)
        self.assertEqual(rc, 0)
        self.assertEqual(self.libs(), sorted(s.with_suffix(".metallib") for s in self.sources))
        for lib in self.libs():
            self.assertEqual(lib.read_text(encoding="utf-8"), "lib:" + lib.with_suffix(".metal").name)
        self.assertEqual(len(set(fake.airs)), 4)
        self.assertFalse([a for a in fake.airs if a.exists() or a.parent.exists()])
        self.assertFalse(list(self.dir.rglob("*.air")))

    def test_every_failed_file_is_listed_and_exit_1(self) -> None:
        bad = self.dir / "bad" / "msl" / "k"
        bad.mkdir(parents=True)
        for name in ("bad.CSMain.msl.metal", "link.CSMain.msl.metal"):
            (bad / name).write_text("// msl\n", encoding="utf-8")
            (bad / name).with_suffix(".metallib").write_text("of an earlier run", encoding="utf-8")
        fake = FakeXcrun(fail={"bad.CSMain.msl.metal": "metal", "link.CSMain.msl.metal": "metallib"})
        rc, out, err = self.run_main(["--sdk", "iphoneos"], fake)
        self.assertEqual(rc, 1)
        self.assertIn("FAIL iphoneos bad/msl/k/bad.CSMain.msl.metal (metal, exit 1):", err)
        self.assertIn("unknown type name 'bogus'", err)
        self.assertIn("FAIL iphoneos bad/msl/k/link.CSMain.msl.metal (metallib, exit 1):", err)
        self.assertIn("error: cannot link", err)
        self.assertEqual(out.splitlines()[-1], "iphoneos: PASS 4 FAIL 2")
        # A failed file has no library, not even that of an earlier run: pack_shaders.py then names it as missing.
        self.assertEqual(self.libs(), sorted(s.with_suffix(".metallib") for s in self.sources))
        self.assertFalse([a for a in fake.airs if a.exists()])

    def test_compiler_warnings_are_shown(self) -> None:
        rc, out, _ = self.run_main(["--sdk", "macosx"], FakeXcrun(warn="x.metal:1:1: warning: unused variable 'a'\n"))
        self.assertEqual(rc, 0)
        self.assertEqual(out.count("warning: unused variable 'a'"), 4)

    def test_no_xcrun_is_exit_2(self) -> None:
        rc, _, err = self.run_main(["--sdk", "macosx"], FakeXcrun(missing=True))
        self.assertEqual(rc, 2)
        self.assertIn("build_metallib: tool not found: xcrun", err)
        self.assertEqual(self.libs(), [])

    def test_no_metal_files_is_exit_2(self) -> None:
        for s in self.sources:
            s.unlink()
        rc, _, err = self.run_main(["--sdk", "macosx"], FakeXcrun())
        self.assertEqual(rc, 2)
        self.assertIn("no .metal files in", err)

    def test_usage_errors(self) -> None:
        self.assertEqual(self.run_main(["--sdk", "watchos"], FakeXcrun())[0], 2)
        self.assertEqual(self.run_main([], FakeXcrun())[0], 2)
        self.assertEqual(self.run_main(["--sdk", "macosx", "--jobs", "0"], FakeXcrun())[0], 2)


if __name__ == "__main__":
    unittest.main()
