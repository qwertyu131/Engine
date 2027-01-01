"""Tests for scripts/msl_artifacts.py and scripts/check_metal.py (plan F1 Task 5; processes faked).

Run: python -m unittest discover tests
The real freshness check is ctest `shaderc.msl_artifacts_fresh` (needs the built shaderc); the real
`xcrun metal` run is a step of the job `cpu` of metal.yml.
"""
from __future__ import annotations

import importlib.util
import io
import json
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


ma = _load("msl_artifacts")
cm = _load("check_metal")

# Plan F6 Task 4: per deform combination 1 unlit + 4 lit (LAYER x TRANS) define sets (permutations.json "exclusive").
# Plan F8 Task 7: the ones without SKIN also with INST1.
EXPECTED_NAMES = sorted(
    f"pbr.T2_SKIN{s}_MORPH{m}_UNLIT{u}_LAYER{l}_TRANS{x}_INST{i}.{e}.metal"
    for s, i in ((0, 0), (0, 1), (1, 0)) for m in (0, 1) for (u, l, x) in ((1, 0, 0), (0, 0, 0), (0, 1, 0), (0, 0, 1), (0, 1, 1))
    for e in ("VSMain", "PSMain"))


class FakeShaderc:
    """Writes '<key> <entry>' as the MSL text and prints shaderc's PENDING-CI line."""

    def __init__(self) -> None:
        self.calls: list[list[str]] = []

    def __call__(self, cmd: list[str]) -> tuple[int, str, str]:
        self.calls.append(cmd)
        arg = {cmd[i]: cmd[i + 1] for i in range(len(cmd) - 1) if cmd[i].startswith("--")}
        out = Path(arg["--out"])
        out.mkdir(parents=True, exist_ok=True)
        f = out / f"pbr.{arg['--entry']}.{arg['--target']}.metal"
        f.write_text(f"// {out.name} {arg['--entry']}\n", encoding="utf-8")
        return 0, f"shaderc: msl {arg['--entry']} -> {f} [PENDING-CI]\n", ""


class MslArtifactsTest(unittest.TestCase):
    def run_main(self, argv: list[str], runner) -> tuple[int, str]:
        err = io.StringIO()
        with redirect_stdout(io.StringIO()), redirect_stderr(err):
            rc = ma.main(argv, runner=runner)
        return rc, err.getvalue()

    def test_writes_the_60_msl_permutations_then_check_passes(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            fake_exe = Path(d) / "shaderc.exe"
            fake_exe.write_bytes(b"")
            dest = Path(d) / "msl"
            fake = FakeShaderc()
            rc, _ = self.run_main(["--shaderc", str(fake_exe), "--dest", str(dest)], fake)
            self.assertEqual(rc, 0)
            self.assertEqual(sorted(p.name for p in dest.glob("*.metal")), EXPECTED_NAMES)
            self.assertTrue(all(c[c.index("--target") + 1] == "msl" for c in fake.calls))
            self.assertEqual(len(fake.calls), 60)
            rc, err = self.run_main(["--shaderc", str(fake_exe), "--dest", str(dest), "--check"], FakeShaderc())
            self.assertEqual(rc, 0, err)

    def test_check_reports_different_missing_and_stale_files(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            fake_exe = Path(d) / "shaderc.exe"
            fake_exe.write_bytes(b"")
            dest = Path(d) / "msl"
            self.run_main(["--shaderc", str(fake_exe), "--dest", str(dest)], FakeShaderc())
            (dest / EXPECTED_NAMES[0]).write_text("// edited\n", encoding="utf-8")
            (dest / EXPECTED_NAMES[1]).unlink()
            (dest / "pbr.T9_OLD.PSMain.metal").write_text("// stale\n", encoding="utf-8")
            rc, err = self.run_main(["--shaderc", str(fake_exe), "--dest", str(dest), "--check"], FakeShaderc())
            self.assertEqual(rc, 1)
            self.assertIn(f"differs from fresh shaderc output: {EXPECTED_NAMES[0]}", err)
            self.assertIn(f"missing in {dest}: {EXPECTED_NAMES[1]}", err)
            self.assertIn("not produced by shaderc (stale): pbr.T9_OLD.PSMain.metal", err)

    def test_shaderc_missing_is_exit_2(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            rc, err = self.run_main(["--shaderc", str(Path(d) / "nope.exe"), "--check"], FakeShaderc())
        self.assertEqual(rc, 2)
        self.assertIn("tool not found: shaderc", err)

    def test_committed_artifacts_are_the_60_permutations(self) -> None:
        self.assertEqual(sorted(p.name for p in ma.DEFAULT_DEST.glob("*.metal")), EXPECTED_NAMES)


class FakeXcrun:
    def __init__(self, fail: set[tuple[str, str]] | None = None, missing: bool = False) -> None:
        self.fail = fail or set()  # (file name, sdk)
        self.missing = missing
        self.calls: list[list[str]] = []

    def __call__(self, cmd: list[str]) -> tuple[int, str]:
        if self.missing:
            raise FileNotFoundError(cmd[0])
        self.calls.append(cmd)
        sdk, src = cmd[cmd.index("-sdk") + 1], Path(cmd[cmd.index("-c") + 1])
        if (src.name, sdk) in self.fail:
            return 1, f"{src}:3:1: error: unknown type name 'bogus'\n"
        Path(cmd[cmd.index("-o") + 1]).write_bytes(b"air")
        return 0, ""


class CheckMetalTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name) / "msl"
        self.dir.mkdir()
        for n in ("a.metal", "b.metal"):
            (self.dir / n).write_text("// msl\n", encoding="utf-8")

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def run_main(self, argv: list[str], runner) -> tuple[int, str, str]:
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            rc = cm.main(argv, runner=runner)
        return rc, out.getvalue(), err.getvalue()

    def test_every_file_compiles_for_macosx_and_iphoneos(self) -> None:
        fake = FakeXcrun()
        results = Path(self.tmp.name) / "results.json"
        rc, out, _ = self.run_main(["--dir", str(self.dir), "--out", str(results)], fake)
        self.assertEqual(rc, 0)
        self.assertEqual(len(fake.calls), 4)
        sdks = sorted((Path(c[c.index("-c") + 1]).name, c[c.index("-sdk") + 1]) for c in fake.calls)
        self.assertEqual(sdks, [("a.metal", "iphoneos"), ("a.metal", "macosx"),
                                ("b.metal", "iphoneos"), ("b.metal", "macosx")])
        for c in fake.calls:
            self.assertEqual(c[0], "xcrun")
            self.assertEqual(c[c.index("-sdk") + 2], "metal")
            self.assertIn("-std=metal3.0", c)
        summary = json.loads(results.read_text(encoding="utf-8"))
        self.assertEqual((summary["passed"], summary["failed"]), (4, 0))
        self.assertIn("PASS macosx a.metal", out)

    def test_compile_error_is_exit_1_with_the_metal_output(self) -> None:
        rc, _, err = self.run_main(["--dir", str(self.dir)], FakeXcrun(fail={("b.metal", "iphoneos")}))
        self.assertEqual(rc, 1)
        self.assertIn("FAIL iphoneos b.metal", err)
        self.assertIn("unknown type name 'bogus'", err)

    def test_no_metal_files_is_exit_2(self) -> None:
        empty = Path(self.tmp.name) / "empty"
        empty.mkdir()
        rc, _, err = self.run_main(["--dir", str(empty)], FakeXcrun())
        self.assertEqual(rc, 2)
        self.assertIn("no .metal files", err)

    def test_xcrun_missing_is_exit_2(self) -> None:
        rc, _, err = self.run_main(["--dir", str(self.dir)], FakeXcrun(missing=True))
        self.assertEqual(rc, 2)
        self.assertIn("tool not found: xcrun", err)


class LimitsTest(unittest.TestCase):
    """check_metal.py --limits (plan F13 Task 4): direct binding holds 31 buffers, of which 27..30 stay for vertex
    buffers, 31 textures and 16 samplers. No Apple tool is needed."""

    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.lib = Path(self.tmp.name) / "msl ç"

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def shader(self, *resources: tuple[str, str, int, int], text: str | None = None, name: str = "a", listed: bool = True) -> None:
        """One output of compile_shaders.py --library; resources = (name, kind, mslIndex, arraySize)."""
        out = self.lib / name / "msl" / "default"
        out.mkdir(parents=True, exist_ok=True)
        arg = {"cbuffer": "buffer", "storage_ro": "buffer", "storage_rw": "buffer"}
        (out / f"{name}.PSMain.msl.metal").write_text(
            text if text is not None else "".join(f"{n} [[{arg.get(k, k)}({i})]]\n" for n, k, i, _ in resources),
            encoding="utf-8")
        (out / f"{name}.PSMain.msl.refl.json").write_text(json.dumps({"resources": [
            {"name": n, "kind": k, "arraySize": c, "targetBinding": {"mslIndex": i}} for n, k, i, c in resources]}),
            encoding="utf-8")
        summary = self.lib / "summary.json"
        items = json.loads(summary.read_text(encoding="utf-8"))["items"] if summary.exists() else []
        item = {"target": "msl", "status": "pendingCi", "output": f"{name}/msl/default/{name}.PSMain.msl.metal"}
        if listed and item not in items:
            items.append(item)
        summary.write_text(json.dumps({"items": items}), encoding="utf-8")

    def limits(self) -> tuple[int, str, str]:
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            rc = cm.main(["--limits", str(self.lib)], runner=FakeXcrun(missing=True))
        return rc, out.getvalue(), err.getvalue()

    def test_the_highest_allowed_indices_pass(self) -> None:
        self.shader(("frame", "cbuffer", 0, 1), ("bones", "storage_ro", 26, 1), ("maps", "texture", 27, 4),
                    ("s", "sampler", 15, 1))
        self.shader(name="b")
        rc, out, err = self.limits()
        self.assertEqual(rc, 0, err)
        self.assertIn("check_metal: limits of 2 files: highest buffer 26 of 26 (a.PSMain default), texture 30 of 30 "
                      "(a.PSMain default), sampler 15 of 15 (a.PSMain default); 0 over a limit or not recorded", out)

    def test_an_index_over_a_limit_is_exit_1(self) -> None:
        for kind, index, count, want in (("cbuffer", 27, 1, "buffer index 27 > 26"), ("storage_rw", 27, 1, "buffer index 27 > 26"),
                                         ("texture", 28, 4, "texture index 31 > 30"), ("sampler", 16, 1, "sampler index 16 > 15")):
            with self.subTest(kind=kind):
                self.shader(("r", kind, index, count))
                rc, _, err = self.limits()
                self.assertEqual(rc, 1)
                self.assertIn(f"a.PSMain default: {want} (r)", err)

    def test_the_text_and_the_reflection_name_the_same_arguments(self) -> None:
        # SPIRV-Cross can add buffers of its own (buffer sizes, swizzles). The backend would not bind them.
        self.shader(("r", "cbuffer", 0, 1), text="a [[buffer(0)]], constant uint* spvBufferSizeConstants [[buffer(25)]]")
        rc, _, err = self.limits()
        self.assertEqual(rc, 1)
        self.assertIn("a.PSMain default: buffer(25) is in the text only", err)
        self.shader(("r", "cbuffer", 0, 1), ("t", "texture", 1, 1), text="a [[buffer(0)]]")
        rc, _, err = self.limits()
        self.assertEqual(rc, 1)
        self.assertIn("a.PSMain default: texture(1) is in the reflection only", err)
        # RWTexture: storage_rw in the reflection, a texture argument in MSL.
        self.shader(("dst", "storage_rw", 0, 1), text="texture2d<float, access::write> dst [[texture(0)]]")
        self.assertEqual(self.limits()[0], 0)

    def test_a_buffer_and_an_rwtexture_with_the_same_index(self) -> None:
        # Buffers and textures count separately, so both start at 0.
        text = "p [[buffer(0)]], texture2d<float, access::write> dst [[texture(0)]]"
        self.shader(("dst", "storage_rw", 0, 1), ("p", "cbuffer", 0, 1), text=text)
        self.assertEqual(self.limits()[0], 0, self.limits()[2])
        self.shader(("dst", "storage_rw", 0, 1), ("p", "cbuffer", 0, 1), text="p [[buffer(0)]]")
        rc, _, err = self.limits()
        self.assertEqual(rc, 1)
        self.assertIn("a.PSMain default: texture(0) is in the reflection only", err)

    def test_only_the_files_of_summary_json_count(self) -> None:
        self.shader(("r", "cbuffer", 0, 1))
        self.shader(("old", "cbuffer", 27, 1), name="removed", listed=False)  # of an earlier build
        rc, out, err = self.limits()
        self.assertEqual(rc, 0, err)
        self.assertIn("limits of 1 files", out)
        (self.lib / "summary.json").unlink()
        self.assertEqual(self.limits()[0], 2)

    def test_no_files_or_a_missing_reflection_is_exit_2(self) -> None:
        self.assertEqual(self.limits()[0], 2)
        self.shader(("r", "cbuffer", 0, 1))
        next(self.lib.rglob("*.refl.json")).unlink()
        rc, _, err = self.limits()
        self.assertEqual(rc, 2)
        self.assertIn("a.PSMain.msl.refl.json", err)


if __name__ == "__main__":
    unittest.main()
