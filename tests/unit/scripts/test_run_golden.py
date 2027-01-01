"""Tests for scripts/run_golden.py, phase f02 additions (plan F2 Task 5): cases.json with `backend`,
`compareWith` (another case's output), `probes` ([{x, y, rgba, tol}] and the relational `darkerThan`
probe), a per-case output path (Review Focus 5) and the merge of probe results into results.json.

Run: python -m unittest tests/unit/scripts/test_run_golden.py
"""
from __future__ import annotations

import importlib.util
import json
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


rg = _load("run_golden", REPO / "scripts" / "run_golden.py")
model = _load("f02_pbr_model", REPO / "scripts" / "f02_pbr_model.py")


def png_rgba(w: int, h: int, rgba: bytes, filters=(0,)) -> bytes:
    """Small PNG writer: rows cycle through `filters` (only filter 0 actually encodes; the others are
    written with an all-zero predictor-compatible payload produced by the inverse filter)."""
    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    stride = w * 4
    raw = bytearray()
    prev = bytes(stride)
    for y in range(h):
        line = rgba[y * stride:(y + 1) * stride]
        f = filters[y % len(filters)]
        out = bytearray(stride)
        for i in range(stride):
            a = line[i - 4] if i >= 4 else 0
            b = prev[i]
            c = prev[i - 4] if i >= 4 else 0
            if f == 0:
                pred = 0
            elif f == 1:
                pred = a
            elif f == 2:
                pred = b
            elif f == 3:
                pred = (a + b) // 2
            else:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
            out[i] = (line[i] - pred) & 0xFF
        raw += bytes([f]) + out
        prev = line
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw))) + chunk(b"IEND", b"")


class DecodeTest(unittest.TestCase):
    def test_all_row_filters(self):
        w, h = 7, 5
        px = bytes((x * 31 + y * 17 + c * 5) & 0xFF for y in range(h) for x in range(w) for c in range(4))
        data = png_rgba(w, h, px, filters=(0, 1, 2, 3, 4))
        self.assertEqual(rg.decode_png(data), (w, h, px))


def write_cases(tmp: Path, cases: list[dict]) -> Path:
    p = tmp / "cases.json"
    p.write_text(json.dumps({"phase": "fx", "cases": cases}), encoding="utf-8")
    return p


def render_case(name="tri_vk", **kw) -> dict:
    c = {"name": name, "backend": "vulkan", "scene": "builtin:triangle", "width": 4, "height": 4,
         "ref": "ref.png", "thresholdFlip": 0.01, "thresholdReason": "test"}
    c.update(kw)
    return c


class ManifestTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-rg-"))

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def test_compare_case_needs_known_render_cases(self):
        good = [render_case("a"), render_case("b", backend="d3d11"),
                {"name": "a_vs_b", "test": "a", "compareWith": "b", "thresholdFlip": 0.01, "thresholdReason": "x"}]
        rg.load_manifest(write_cases(self.tmp, good))
        bad = [render_case("a"), {"name": "a_vs_z", "test": "a", "compareWith": "z", "thresholdFlip": 0.01,
                                  "thresholdReason": "x"}]
        with self.assertRaisesRegex(rg.DriverError, "compareWith 'z' is not a render case"):
            rg.load_manifest(write_cases(self.tmp, bad))

    def test_probe_schema(self):
        with self.assertRaisesRegex(rg.DriverError, "probe"):
            rg.load_manifest(write_cases(self.tmp, [render_case(probes=[{"x": 1, "y": 1, "rgba": [1, 2, 3]}])]))
        with self.assertRaisesRegex(rg.DriverError, "probe"):
            rg.load_manifest(write_cases(self.tmp, [render_case(probes=[{"x": 9, "y": 1, "rgba": [1, 2, 3, 4],
                                                                          "tol": 1}])]))
        rg.load_manifest(write_cases(self.tmp, [render_case(probes=[
            {"x": 1, "y": 1, "rgba": [1, 2, 3, 4], "tol": 1},
            {"x": 1, "y": 2, "darkerThan": {"x": 3, "y": 3}, "margin": 5},
            {"x": 1, "y": 2, "channelGreater": [2, 0], "margin": 5}])]))
        with self.assertRaisesRegex(rg.DriverError, "channelGreater"):
            rg.load_manifest(write_cases(self.tmp, [render_case(probes=[
                {"x": 1, "y": 2, "channelGreater": [2, 4], "margin": 5}])]))

    def test_threshold_needs_a_reason(self):
        c = render_case()
        del c["thresholdReason"]
        with self.assertRaisesRegex(rg.DriverError, "thresholdReason"):
            rg.load_manifest(write_cases(self.tmp, [c]))

    def test_reads_cases_json_or_manifest_json(self):
        d = self.tmp / "ph"
        d.mkdir()
        (d / "manifest.json").write_text(json.dumps({"phase": "ph", "cases": []}), encoding="utf-8")
        self.assertEqual(rg.manifest_path(self.tmp, "ph").name, "manifest.json")
        (d / "cases.json").write_text(json.dumps({"phase": "ph", "cases": []}), encoding="utf-8")
        self.assertEqual(rg.manifest_path(self.tmp, "ph").name, "cases.json")


class ProbeTest(unittest.TestCase):
    def setUp(self):
        self.w, self.h = 4, 4
        px = bytearray()
        for y in range(4):
            for x in range(4):
                px += bytes((10 * x, 10 * y, 200, 255))
        self.px = bytes(px)

    def test_absolute_probe_pass_and_fail(self):
        res = rg.check_probes(self.w, self.h, self.px, [
            {"x": 2, "y": 1, "rgba": [21, 9, 200, 255], "tol": 1},
            {"x": 3, "y": 3, "rgba": [30, 30, 190, 255], "tol": 3}])
        self.assertTrue(res[0]["pass"], res[0])
        self.assertEqual(res[0]["got"], [20, 10, 200, 255])
        self.assertFalse(res[1]["pass"], res[1])

    def test_darker_than_probe(self):
        res = rg.check_probes(self.w, self.h, self.px, [
            {"x": 0, "y": 0, "darkerThan": {"x": 3, "y": 3}, "margin": 50},
            {"x": 0, "y": 0, "darkerThan": {"x": 3, "y": 3}, "margin": 61},
            {"x": 3, "y": 3, "darkerThan": {"x": 0, "y": 0}, "margin": 0}])
        self.assertEqual([r["pass"] for r in res], [True, False, False])
        self.assertEqual(res[0]["got"], [0, 0, 200, 255])
        self.assertEqual(res[0]["gotOther"], [30, 30, 200, 255])

    def test_channel_greater_probe(self):
        # pixel (3, 0) = (30, 0, 200, 255): blue - red = 170
        res = rg.check_probes(self.w, self.h, self.px, [
            {"x": 3, "y": 0, "channelGreater": [2, 0], "margin": 170},
            {"x": 3, "y": 0, "channelGreater": [2, 0], "margin": 171},
            {"x": 3, "y": 0, "channelGreater": [0, 2], "margin": 0}])
        self.assertEqual([r["pass"] for r in res], [True, False, False])

    def test_failed_probe_fails_a_passing_case(self):
        results = {"phase": "fx", "cases": [
            {"name": "a", "status": "PASS", "reason": "ok", "detail": ""},
            {"name": "b", "status": "PASS", "reason": "ok", "detail": ""}]}
        extra = {"a": {"backend": "vulkan", "probes": [{"x": 0, "y": 0, "pass": False, "got": [1, 2, 3, 4]}]},
                 "b": {"backendPair": "vulkan vs d3d11"}}
        failed = rg.merge_case_info(results, extra)
        self.assertEqual(failed, 1)
        a, b = results["cases"]
        self.assertEqual((a["status"], a["reason"]), ("FAIL", "probe-failed"))
        self.assertIn("probe (0, 0)", a["detail"])
        self.assertEqual(a["backend"], "vulkan")
        self.assertEqual((b["status"], b["backendPair"]), ("PASS", "vulkan vs d3d11"))

    def test_missing_image_fails_every_probe(self):
        res = rg.check_probes(0, 0, b"", [{"x": 0, "y": 0, "rgba": [0, 0, 0, 255], "tol": 0}])
        self.assertFalse(res[0]["pass"])


class OutPathTest(unittest.TestCase):
    def test_out_override_is_repo_relative(self):
        out_dir = Path("C:/o") if sys.platform == "win32" else Path("/o")
        p = rg.case_output(render_case(out="build/f2/çıktı klasörü/tri.png"), out_dir)
        self.assertEqual(p, (REPO / "build" / "f2" / "çıktı klasörü" / "tri.png").resolve())
        self.assertEqual(rg.case_output(render_case(), out_dir), out_dir / "render" / "tri_vk.png")


class F02CasesTest(unittest.TestCase):
    """tests/golden/f02/cases.json itself (plan F2 Task 5 Step 1)."""

    @classmethod
    def setUpClass(cls):
        cls.path = REPO / "tests" / "golden" / "f02" / "cases.json"
        cls.manifest = rg.load_manifest(cls.path)
        cls.cases = {c["name"]: c for c in cls.manifest["cases"]}

    def test_three_scenes_two_backends_three_cross_compares(self):
        renders = [c for c in self.cases.values() if "compareWith" not in c and "out" not in c]
        pairs = sorted((c["scene"], c["backend"]) for c in renders)
        scenes = ["builtin:pbr-spheres", "builtin:textured-cube", "builtin:triangle"]
        self.assertEqual(pairs, sorted((s, b) for s in scenes for b in ("d3d11", "vulkan")))
        cross = [c for c in self.cases.values() if "compareWith" in c]
        self.assertEqual(len(cross), 3)
        for c in cross:
            self.assertEqual({self.cases[c["test"]]["backend"], self.cases[c["compareWith"]]["backend"]},
                             {"vulkan", "d3d11"})
            self.assertEqual(self.cases[c["test"]]["scene"], self.cases[c["compareWith"]]["scene"])
        # every render case is compared against the committed D3D11 reference of its scene
        for c in renders:
            self.assertEqual(c["ref"], f"../ref/f02/{c['scene'].split(':')[1]}.png", c["name"])

    def test_thresholds(self):
        for c in self.cases.values():
            scene = c.get("scene") or self.cases[c["test"]]["scene"]
            limit = 0.03 if scene == "builtin:pbr-spheres" else 0.01
            self.assertLessEqual(c["thresholdFlip"], limit, c["name"])
            self.assertTrue(c["thresholdReason"].strip(), c["name"])

    def test_every_render_case_has_probes(self):
        for c in self.cases.values():
            if "compareWith" not in c:
                self.assertTrue(c.get("probes"), c["name"])

    def test_pbr_probes_come_from_the_independent_model(self):
        for c in self.cases.values():
            if c.get("scene") == "builtin:pbr-spheres":
                expected = [{k: v for k, v in p.items() if k not in ("kind", "name")}
                            for p in model.probes(c["width"], c["height"])]
                got = [{k: v for k, v in p.items() if k not in ("kind", "name")} for p in c["probes"]]
                self.assertEqual(got, expected, f"{c['name']}: run python scripts/f02_pbr_model.py --probes")
                kinds = {p.get("kind") for p in c["probes"]}
                self.assertEqual(kinds, {"background", "unlit", "reflection", "sun"}, c["name"])

    def test_review_focus_5_case_writes_under_a_non_ascii_spaced_dir(self):
        utf8 = [c for c in self.cases.values() if "out" in c]
        self.assertEqual(len(utf8), 1)
        self.assertTrue(utf8[0]["out"].startswith("build/f2/çıktı klasörü/"), utf8[0]["out"])


class PngChannelsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-rg-"))

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def test_png_channels_reaches_headless(self):
        cmd = rg.headless_command(Path("headless"), render_case(pngChannels=3), Path("o.png"))
        self.assertEqual(cmd[cmd.index("--png-channels") + 1], "3")
        self.assertNotIn("--png-channels", rg.headless_command(Path("headless"), render_case(), Path("o.png")))

    def test_never_passes_no_validation(self):
        # plan F5 Task 5: headless --no-validation is a bench-only diagnostic; a golden run always validates
        case = render_case(bench=5, cvars=["r.Shadow.Cache=1"], gltfCamera=0, time=0.5, sg=["2"],
                           noValidation=True, validation=False)
        cmd = rg.headless_command(Path("headless"), case, Path("o.png"))
        self.assertNotIn("--no-validation", cmd)
        self.assertNotIn("--no-validation", (REPO / "scripts" / "run_golden.py").read_text(encoding="utf-8"))

    def test_png_channels_must_be_3_or_4(self):
        with self.assertRaisesRegex(rg.DriverError, "pngChannels"):
            rg.load_manifest(write_cases(self.tmp, [render_case(pngChannels=2)]))
        rg.load_manifest(write_cases(self.tmp, [render_case(pngChannels=3)]))


class ExpectedFailTest(unittest.TestCase):
    """Plan F3 Task 6: "expectedFail": "<reason>" marks a case that still fails; its FAIL becomes XFAIL (not a gate
    failure); at most 10 % of the render cases may carry it, otherwise the gate fails."""

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-rg-"))

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def test_expected_fail_needs_a_reason(self):
        with self.assertRaisesRegex(rg.DriverError, "expectedFail"):
            rg.load_manifest(write_cases(self.tmp, [render_case(expectedFail="", set="s")]))
        with self.assertRaisesRegex(rg.DriverError, "expectedFail"):
            rg.load_manifest(write_cases(self.tmp, [render_case(expectedFail=True, set="s")]))
        rg.load_manifest(write_cases(self.tmp, [render_case(expectedFail="KHR_x not drawn", set="s")]))

    def test_expected_fail_needs_a_set(self):
        # plan F4 Task 1: the cap is per case set, so a mark outside a set is a manifest error
        with self.assertRaisesRegex(rg.DriverError, "'expectedFail' needs a 'set'"):
            rg.load_manifest(write_cases(self.tmp, [render_case(expectedFail="KHR_x not drawn")]))
        for bad in ("", 3, "a b"):
            with self.assertRaisesRegex(rg.DriverError, "'set'"):
                rg.load_manifest(write_cases(self.tmp, [render_case(set=bad)]))

    def test_failing_expected_fail_case_is_xfail_and_a_passing_one_is_xpass(self):
        results = {"cases": [{"name": "a", "status": "FAIL", "reason": "over-threshold"},
                             {"name": "b", "status": "FAIL", "reason": "over-threshold"},
                             {"name": "c", "status": "PASS"}]}
        cases = [render_case("a", expectedFail="known: x", set="s"), render_case("b"),
                 render_case("c", expectedFail="y", set="s")]
        failed = rg.apply_expected_fail(results, cases)
        st = {c["name"]: c for c in results["cases"]}
        self.assertEqual(st["a"]["status"], "XFAIL")
        self.assertIn("known: x", st["a"]["detail"])
        self.assertEqual(st["b"]["status"], "FAIL")
        # plan F4 Task 1 carry-over 2: a passing expectedFail case is XPASS and fails the run
        self.assertEqual(st["c"]["status"], "XPASS")
        self.assertIn("passes although marked expectedFail: remove the mark", st["c"]["detail"])
        self.assertEqual(failed, 2)

    def test_headless_failure_is_never_masked(self):
        # plan F4 Task 1 carry-over 1: a non-zero headless exit / missing PNG stays FAIL, also for expectedFail
        results = {"cases": [{"name": "a", "status": "FAIL", "reason": "missing-test"},
                             {"name": "b", "status": "PASS"},
                             {"name": "a_vs_b", "status": "FAIL", "reason": "missing-test"}]}
        cases = [render_case("a", expectedFail="known", set="s"), render_case("b"),
                 {"name": "a_vs_b", "test": "a", "compareWith": "b", "thresholdFlip": 0.01, "thresholdReason": "x",
                  "expectedFail": "known", "set": "s"}]
        rg.apply_headless_status(results, cases, {"a": "headless exited 4", "b": None})
        failed = rg.apply_expected_fail(results, cases)
        st = {c["name"]: c for c in results["cases"]}
        self.assertEqual((st["a"]["status"], st["a"]["reason"]), ("FAIL", "headless-failed"))
        self.assertIn("headless exited 4", st["a"]["detail"])
        self.assertEqual(st["a_vs_b"]["status"], "FAIL")
        self.assertIn("a: headless exited 4", st["a_vs_b"]["detail"])
        self.assertEqual(st["b"]["status"], "PASS")
        self.assertEqual(failed, 2)

    def test_only_an_image_or_probe_fail_becomes_xfail(self):
        # plan F4 Task 1: XFAIL is a whitelist (golden "over-threshold", run_golden "probe-failed"); a missing reference,
        # a size mismatch or any other reason stays FAIL even on an expectedFail case
        reasons = ["over-threshold", "probe-failed", "missing-reference", "missing-test", "size-mismatch", "other"]
        results = {"cases": [{"name": f"c{i}", "status": "FAIL", "reason": r} for i, r in enumerate(reasons)]}
        cases = [render_case(f"c{i}", expectedFail="known", set="s") for i in range(len(reasons))]
        failed = rg.apply_expected_fail(results, cases)
        st = [c["status"] for c in results["cases"]]
        self.assertEqual(st, ["XFAIL", "XFAIL", "FAIL", "FAIL", "FAIL", "FAIL"])
        self.assertEqual(failed, 4)

    def test_expected_fail_cap_is_10_percent_of_the_render_cases_of_each_set(self):
        cases = [render_case(f"c{i}", set="big") for i in range(20)] + [render_case(f"n{i}") for i in range(20)]
        for c in cases[:2]:
            c["expectedFail"] = "r"
        self.assertEqual(rg.expected_fail_caps(cases), [("big", 2, 2, True)])
        cases[2]["expectedFail"] = "r"
        self.assertEqual(rg.expected_fail_caps(cases), [("big", 3, 2, False)])
        # the 20 cases without a set do not raise the cap of "big"; a second set has its own cap
        cases += [render_case(f"o{i}", set="other", expectedFail="r") for i in range(1)]
        self.assertEqual(rg.expected_fail_caps(cases), [("big", 3, 2, False), ("other", 1, 0, False)])

    def test_core_subset_cap_is_17(self):
        # plan F4 Task 1 carry-over 3: 172 core-subset cases -> cap 17; 18 marks fail
        cases = [render_case(f"c{i}", set="core-subset") for i in range(172)] + \
                [render_case(f"t{i}") for i in range(20)]
        for c in cases[:17]:
            c["expectedFail"] = "r"
        self.assertEqual(rg.expected_fail_caps(cases), [("core-subset", 17, 17, True)])
        cases[17]["expectedFail"] = "r"
        self.assertEqual(rg.expected_fail_caps(cases), [("core-subset", 18, 17, False)])


class FakeRun:
    """Stands in for subprocess.run inside run_golden.run (plan F4 Task 1): headless writes a 4 x 4 PNG and exits with
    `exits[case]` (default 0; `nopng` cases write nothing), golden writes results.json with `statuses[case]`
    (default PASS), the report writes report.html."""

    def __init__(self, exits: dict[str, int], statuses: dict[str, str], nopng: set[str] = frozenset()):
        self.exits, self.statuses, self.nopng = exits, statuses, nopng
        self.headless_calls: list[list[str]] = []

    def __call__(self, cmd, **kw):
        import types
        if cmd[0] == "headless":
            self.headless_calls.append(cmd)
            out = Path(cmd[cmd.index("--out") + 1])
            name = out.stem
            if name not in self.nopng:
                out.write_bytes(png_rgba(4, 4, bytes(64)))
            return types.SimpleNamespace(returncode=self.exits.get(name, 0), stdout="", stderr="")
        if cmd[0] == "golden":
            man = json.loads(Path(cmd[cmd.index("--manifest") + 1]).read_text(encoding="utf-8"))
            res = {"phase": man["phase"], "cases": []}
            for c in man["cases"]:
                st = self.statuses.get(c["name"], "PASS")
                res["cases"].append({"name": c["name"], "status": st, "reason": "ok" if st == "PASS" else
                                     "over-threshold", "detail": ""})
            Path(cmd[cmd.index("--out") + 1], "results.json").write_text(json.dumps(res), encoding="utf-8")
            return types.SimpleNamespace(returncode=0 if all(c["status"] == "PASS" for c in res["cases"]) else 1,
                                         stdout="", stderr="")
        out = Path(cmd[cmd.index("--out") + 1])
        out.write_text("<html></html>", encoding="utf-8")
        return types.SimpleNamespace(returncode=0, stdout="", stderr="")


class RunTest(unittest.TestCase):
    """run_golden.run end to end with a fake headless / golden (plan F4 Task 1 carry-overs 1-3)."""

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-rg-"))
        self.golden_dir = self.tmp / "golden"
        (self.golden_dir / "fx").mkdir(parents=True)
        self._orig = (rg.find_exe, rg.subprocess.run, rg.manifest_path)
        rg.find_exe = lambda build_dir, subdir, name, config: Path(name)
        rg.manifest_path = lambda golden_dir, phase: self.golden_dir / "fx" / "cases.json"

    def tearDown(self):
        rg.find_exe, rg.subprocess.run, rg.manifest_path = self._orig
        shutil.rmtree(self.tmp, ignore_errors=True)

    def run_cases(self, cases: list[dict], fake: FakeRun) -> tuple[int, dict]:
        (self.golden_dir / "fx" / "cases.json").write_text(json.dumps({"phase": "fx", "cases": cases}),
                                                           encoding="utf-8")
        rg.subprocess.run = fake
        out = self.tmp / "out"
        import argparse
        import contextlib
        import io
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            rc = rg.run(argparse.Namespace(build_dir=str(self.tmp), phase="fx", config="Debug", out_dir=str(out)))
        res = json.loads((out / "results.json").read_text(encoding="utf-8"))
        return rc, {c["name"]: c for c in res["cases"]}

    def test_expected_fail_case_whose_headless_exits_4_fails_the_run(self):
        cases = [render_case(f"c{i}", set="s") for i in range(10)]
        cases[0]["expectedFail"] = "known"
        rc, st = self.run_cases(cases, FakeRun({"c0": 4}, {"c0": "FAIL"}))
        self.assertEqual(rc, 1)
        self.assertEqual(st["c0"]["status"], "FAIL")
        self.assertIn("headless exited 4", st["c0"]["detail"])

    def test_expected_fail_case_without_png_fails_the_run(self):
        cases = [render_case(f"c{i}", set="s") for i in range(10)]
        cases[0]["expectedFail"] = "known"
        rc, st = self.run_cases(cases, FakeRun({}, {"c0": "FAIL"}, nopng={"c0"}))
        self.assertEqual(rc, 1)
        self.assertEqual(st["c0"]["status"], "FAIL")
        self.assertIn("headless wrote no PNG", st["c0"]["detail"])

    def test_image_fail_of_an_expected_fail_case_is_xfail_and_the_run_passes(self):
        cases = [render_case(f"c{i}", set="s") for i in range(10)]
        cases[0]["expectedFail"] = "known"
        rc, st = self.run_cases(cases, FakeRun({}, {"c0": "FAIL"}))
        self.assertEqual(rc, 0)
        self.assertEqual(st["c0"]["status"], "XFAIL")

    def test_xpass_fails_the_run(self):
        cases = [render_case(f"c{i}", set="s") for i in range(10)]
        cases[0]["expectedFail"] = "known"
        rc, st = self.run_cases(cases, FakeRun({}, {}))
        self.assertEqual(rc, 1)
        self.assertEqual(st["c0"]["status"], "XPASS")

    def test_eighteen_marks_in_a_172_case_set_fail_the_run(self):
        cases = [render_case(f"c{i}", set="core-subset") for i in range(172)]
        for c in cases[:18]:
            c["expectedFail"] = "known"
        rc, _ = self.run_cases(cases, FakeRun({}, {c["name"]: "FAIL" for c in cases[:18]}))
        self.assertEqual(rc, 1)
        del cases[17]["expectedFail"]
        rc, _ = self.run_cases(cases, FakeRun({}, {c["name"]: "FAIL" for c in cases[:17]}))
        self.assertEqual(rc, 0)


class HashFakeRun(FakeRun):
    """FakeRun plus `headless --dump-caps <json>` (plan F5 Task 1): writes a caps JSON with `identity[backend]` =
    (adapterName, apiVersion). Renders are the FakeRun 4 x 4 black PNG unless `pixels[case]` gives other bytes."""

    def __init__(self, exits=None, statuses=None, identity=None, pixels=None):
        super().__init__(exits or {}, statuses or {})
        self.identity = identity or {"vulkan": ("GPU X", "1.4.1"), "d3d11": ("GPU X", "11_1")}
        self.pixels = pixels or {}
        self.dump_calls: list[list[str]] = []

    def __call__(self, cmd, **kw):
        import types
        if cmd[0] == "headless" and "--dump-caps" in cmd:
            self.dump_calls.append(cmd)
            backend = cmd[cmd.index("--backend") + 1]
            name, ver = self.identity[backend]
            Path(cmd[cmd.index("--dump-caps") + 1]).write_text(
                json.dumps({"backend": backend, "adapterName": name, "apiVersion": ver}), encoding="utf-8")
            return types.SimpleNamespace(returncode=0, stdout="", stderr="")
        res = super().__call__(cmd, **kw)
        if cmd[0] == "headless":
            out = Path(cmd[cmd.index("--out") + 1])
            if out.stem in self.pixels:
                out.write_bytes(png_rgba(4, 4, self.pixels[out.stem]))
        return res


BLACK_SHA = None  # sha256 of the FakeRun render, computed in HashBaselineTest.setUpClass


class HashBaselineTest(unittest.TestCase):
    """Plan F5 Task 1: tests/golden/<phase>/render_hashes.txt, the sha256 of every render case at default settings.
    A changed render is FAIL "render changed vs baseline: <old> -> <new>"; a run on another adapter / API version or
    another config prints "hash baseline not compared: ..." and does not compare; --update-hashes rewrites the file."""

    HEADER = "# adapter: GPU X; vulkan 1.4.1; d3d11 11_1; config Debug; commit abc1234"

    @classmethod
    def setUpClass(cls):
        import hashlib
        global BLACK_SHA
        BLACK_SHA = hashlib.sha256(png_rgba(4, 4, bytes(64))).hexdigest()

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-rg-"))
        self.golden_dir = self.tmp / "golden"
        (self.golden_dir / "fx").mkdir(parents=True)
        self._orig = (rg.find_exe, rg.subprocess.run, rg.manifest_path, rg.current_commit)
        rg.find_exe = lambda build_dir, subdir, name, config: Path(name)
        rg.manifest_path = lambda golden_dir, phase: self.golden_dir / "fx" / "cases.json"
        rg.current_commit = lambda: "def5678"

    def tearDown(self):
        rg.find_exe, rg.subprocess.run, rg.manifest_path, rg.current_commit = self._orig
        shutil.rmtree(self.tmp, ignore_errors=True)

    @property
    def hash_file(self) -> Path:
        return self.golden_dir / "fx" / "render_hashes.txt"

    def write_baseline(self, lines: list[str], header: str | None = None):
        self.hash_file.write_text("\n".join([header or self.HEADER] + lines) + "\n", encoding="utf-8")

    def run_cases(self, cases, fake, config="Debug", update=False):
        import argparse
        import contextlib
        import io
        (self.golden_dir / "fx" / "cases.json").write_text(json.dumps({"phase": "fx", "cases": cases}),
                                                           encoding="utf-8")
        rg.subprocess.run = fake
        out = self.tmp / "out"
        so, se = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(se):
            rc = rg.run(argparse.Namespace(build_dir=str(self.tmp), phase="fx", config=config, out_dir=str(out),
                                           update_hashes=update))
        res = json.loads((out / "results.json").read_text(encoding="utf-8"))
        return rc, {c["name"]: c for c in res["cases"]}, so.getvalue() + se.getvalue()

    def test_unchanged_renders_pass(self):
        self.write_baseline([f"{BLACK_SHA}  a", f"{BLACK_SHA}  b"])
        rc, st, log = self.run_cases([render_case("a"), render_case("b")], HashFakeRun())
        self.assertEqual(rc, 0, log)
        self.assertEqual({st["a"]["status"], st["b"]["status"]}, {"PASS"})
        self.assertNotIn("not compared", log)
        self.assertIn("hash baseline: 2 render(s) compared", log)

    def test_changed_png_fails_with_both_hashes(self):
        old = "0" * 64
        self.write_baseline([f"{old}  a", f"{BLACK_SHA}  b"])
        rc, st, log = self.run_cases([render_case("a"), render_case("b")], HashFakeRun())
        self.assertEqual(rc, 1)
        self.assertEqual((st["a"]["status"], st["a"]["reason"]), ("FAIL", "render-changed"))
        self.assertIn(f"render changed vs baseline: {old} -> {BLACK_SHA}", st["a"]["detail"])
        self.assertEqual(st["b"]["status"], "PASS")

    def test_changed_render_of_an_expected_fail_case_stays_fail(self):
        cases = [render_case(f"c{i}", set="s") for i in range(10)]
        cases[0]["expectedFail"] = "known"
        self.write_baseline([f"{'1' * 64}  c0"])
        rc, st, _ = self.run_cases(cases, HashFakeRun(statuses={"c0": "FAIL"}))
        self.assertEqual(rc, 1)
        self.assertEqual(st["c0"]["status"], "FAIL")
        self.assertIn("render changed vs baseline", st["c0"]["detail"])

    def test_adapter_mismatch_prints_the_line_and_does_not_compare(self):
        self.write_baseline([f"{'0' * 64}  a"], header=self.HEADER.replace("GPU X", "GPU Y"))
        rc, st, log = self.run_cases([render_case("a")], HashFakeRun())
        self.assertEqual(rc, 0, log)
        self.assertEqual(st["a"]["status"], "PASS")
        self.assertIn("hash baseline not compared: adapter GPU Y; vulkan 1.4.1; d3d11 11_1 != GPU X; vulkan 1.4.1; "
                      "d3d11 11_1", log)
        # an API version change is an adapter mismatch too
        self.write_baseline([f"{'0' * 64}  a"], header=self.HEADER.replace("11_1", "11_0"))
        rc, _, log = self.run_cases([render_case("a")], HashFakeRun())
        self.assertEqual(rc, 0)
        self.assertIn("hash baseline not compared: adapter", log)

    def test_config_mismatch_prints_the_line_and_does_not_compare(self):
        self.write_baseline([f"{'0' * 64}  a"])
        rc, st, log = self.run_cases([render_case("a")], HashFakeRun(), config="Release")
        self.assertEqual(rc, 0, log)
        self.assertIn("hash baseline not compared: config Debug != Release", log)

    def test_update_hashes_writes_the_sorted_file_with_the_header(self):
        cases = [render_case("zeta"), render_case("alpha", backend="d3d11"),
                 {"name": "alpha_vs_zeta", "test": "alpha", "compareWith": "zeta", "thresholdFlip": 0.01,
                  "thresholdReason": "x"}]
        fake = HashFakeRun(pixels={"zeta": bytes([7]) * 64})
        rc, _, log = self.run_cases(cases, fake, update=True)
        self.assertEqual(rc, 0, log)
        import hashlib
        zeta = hashlib.sha256(png_rgba(4, 4, bytes([7]) * 64)).hexdigest()
        self.assertEqual(self.hash_file.read_text(encoding="utf-8").splitlines(), [
            "# adapter: GPU X; vulkan 1.4.1; d3d11 11_1; config Debug; commit def5678",
            f"{BLACK_SHA}  alpha",
            f"{zeta}  zeta"])
        # one --dump-caps per backend
        self.assertEqual(sorted(c[c.index("--backend") + 1] for c in fake.dump_calls), ["d3d11", "vulkan"])

    def test_no_baseline_file_runs_no_dump_caps(self):
        fake = HashFakeRun()
        rc, _, log = self.run_cases([render_case("a")], fake)
        self.assertEqual(rc, 0, log)
        self.assertEqual(fake.dump_calls, [])
        self.assertIn("hash baseline: none", log)

    def test_parse_header(self):
        h = rg.parse_hash_header(self.HEADER)
        self.assertEqual(h, {"adapter": "GPU X", "vulkan": "1.4.1", "d3d11": "11_1", "config": "Debug",
                             "commit": "abc1234"})
        with self.assertRaises(rg.DriverError):
            rg.parse_hash_header("# nope")

    def test_malformed_baseline_line_is_a_usage_error(self):
        self.write_baseline(["xyz a"])
        with self.assertRaisesRegex(rg.DriverError, "render_hashes.txt:2"):
            rg.read_hashes(self.hash_file)


class KeysFakeRun(HashFakeRun):
    """HashFakeRun whose golden also reports "flipMean" per batch case (`flips[name]`, default 0.0)."""

    def __init__(self, flips=None, **kw):
        super().__init__(**kw)
        self.flips = flips or {}
        self.batch_names: list[str] = []

    def __call__(self, cmd, **kw):
        res = super().__call__(cmd, **kw)
        if cmd[0] == "golden":
            results = Path(cmd[cmd.index("--out") + 1], "results.json")
            data = json.loads(results.read_text(encoding="utf-8"))
            for c in data["cases"]:
                c["flipMean"] = self.flips.get(c["name"], 0.0)
                self.batch_names.append(c["name"])
            results.write_text(json.dumps(data), encoding="utf-8")
        return res


class F5CaseKeysTest(unittest.TestCase):
    """Plan F5 Task 1: "sg", "ini" (headless --sg / --ini), "differsFrom" {case, minMeanFlip} and "sameAs"."""

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-rg-"))
        self.golden_dir = self.tmp / "golden"
        (self.golden_dir / "fx").mkdir(parents=True)
        self._orig = (rg.find_exe, rg.subprocess.run, rg.manifest_path)
        rg.find_exe = lambda build_dir, subdir, name, config: Path(name)
        rg.manifest_path = lambda golden_dir, phase: self.golden_dir / "fx" / "cases.json"

    def tearDown(self):
        rg.find_exe, rg.subprocess.run, rg.manifest_path = self._orig
        shutil.rmtree(self.tmp, ignore_errors=True)

    def argv(self, **kw) -> list[str]:
        c = render_case(**kw)
        rg.load_manifest(write_cases(self.tmp, [c]))
        return rg.headless_command(Path("headless"), c, Path("o.png"))

    def bad(self, cases: list[dict], msg: str):
        with self.assertRaisesRegex(rg.DriverError, msg):
            rg.load_manifest(write_cases(self.tmp, cases))

    def test_sg_entries_become_sg_options_in_order(self):
        cmd = self.argv(sg=["2", "ShadowQuality=0"])
        at = [i for i, a in enumerate(cmd) if a == "--sg"]
        self.assertEqual([cmd[i + 1] for i in at], ["2", "ShadowQuality=0"])
        self.assertNotIn("--sg", self.argv())
        for bad in ("2", [], [2], [""], None):
            self.bad([render_case(sg=bad)], "'sg' must be a non-empty list")

    def test_ini_entries_become_repo_relative_ini_options(self):
        cmd = self.argv(ini=["tests/assets/f05/ini/shadow_low.ini"])
        self.assertEqual(Path(cmd[cmd.index("--ini") + 1]), REPO / "tests" / "assets" / "f05" / "ini" / "shadow_low.ini")
        self.assertNotIn("--ini", self.argv())
        for bad in ("x.ini", [], [3], [""], None):
            self.bad([render_case(ini=bad)], "'ini' must be a non-empty list")

    def test_differs_from_schema(self):
        ok = [render_case("a"), render_case("b", differsFrom={"case": "a", "minMeanFlip": 0.01})]
        rg.load_manifest(write_cases(self.tmp, ok))
        for bad in ("a", {"case": "a"}, {"minMeanFlip": 0.1}, {"case": 3, "minMeanFlip": 0.1},
                    {"case": "a", "minMeanFlip": "0.1"}, {"case": "a", "minMeanFlip": 0},
                    {"case": "a", "minMeanFlip": True}, {"case": "a", "minMeanFlip": float("nan")}):
            self.bad([render_case("a"), render_case("b", differsFrom=bad)], "'differsFrom'")
        self.bad([render_case("a"), render_case("b", differsFrom={"case": "z", "minMeanFlip": 0.1})],
                 "differsFrom 'z' is not a render case")
        self.bad([render_case("b", differsFrom={"case": "b", "minMeanFlip": 0.1})], "differsFrom itself")

    def test_same_as_schema(self):
        rg.load_manifest(write_cases(self.tmp, [render_case("a"), render_case("b", sameAs="a")]))
        for bad in (3, "", None, ["a"]):
            self.bad([render_case("a"), render_case("b", sameAs=bad)], "'sameAs'")
        self.bad([render_case("a"), render_case("b", sameAs="z")], "sameAs 'z' is not a render case")
        self.bad([render_case("b", sameAs="b")], "sameAs itself")

    def test_keys_are_not_compare_case_keys(self):
        self.bad([render_case("a"), render_case("b"),
                  {"name": "c", "test": "a", "compareWith": "b", "thresholdFlip": 0.1, "thresholdReason": "x",
                   "sameAs": "a"}], "render-case key")

    def run_cases(self, cases, fake):
        import argparse
        import contextlib
        import io
        (self.golden_dir / "fx" / "cases.json").write_text(json.dumps({"phase": "fx", "cases": cases}),
                                                           encoding="utf-8")
        rg.subprocess.run = fake
        out = self.tmp / "out"
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            rc = rg.run(argparse.Namespace(build_dir=str(self.tmp), phase="fx", config="Debug", out_dir=str(out)))
        res = json.loads((out / "results.json").read_text(encoding="utf-8"))
        return rc, {c["name"]: c for c in res["cases"]}, so.getvalue()

    def test_same_as_equal_renders_pass_different_fail(self):
        cases = [render_case("a"), render_case("b", sameAs="a"), render_case("c", sameAs="a")]
        rc, st, log = self.run_cases(cases, KeysFakeRun(pixels={"c": bytes([9]) * 64}))
        self.assertEqual(rc, 1, log)
        self.assertEqual(st["b"]["status"], "PASS")
        self.assertEqual((st["c"]["status"], st["c"]["reason"]), ("FAIL", "differs-from"))
        self.assertIn("differs from a", st["c"]["detail"])

    def test_differs_from_needs_the_min_mean_flip(self):
        cases = [render_case("a"), render_case("b", differsFrom={"case": "a", "minMeanFlip": 0.01}),
                 render_case("c", differsFrom={"case": "a", "minMeanFlip": 0.01})]
        fake = KeysFakeRun(flips={"b.differsFrom": 0.05, "c.differsFrom": 0.004})
        rc, st, log = self.run_cases(cases, fake)
        self.assertEqual(rc, 1, log)
        self.assertEqual(st["b"]["status"], "PASS")
        self.assertAlmostEqual(st["b"]["differsFromFlip"], 0.05)
        self.assertEqual((st["c"]["status"], st["c"]["reason"]), ("FAIL", "renders-equal"))
        self.assertIn("renders equal to a", st["c"]["detail"])
        # the helper comparisons went through golden but are not result cases
        self.assertIn("b.differsFrom", fake.batch_names)
        self.assertNotIn("b.differsFrom", st)

    def test_differs_from_fail_is_never_xfail(self):
        cases = [render_case(f"c{i}", set="s") for i in range(10)]
        cases[1]["differsFrom"] = {"case": "c0", "minMeanFlip": 0.5}
        cases[1]["expectedFail"] = "known"
        rc, st, _ = self.run_cases(cases, KeysFakeRun(flips={"c1.differsFrom": 0.1}))
        self.assertEqual(rc, 1)
        self.assertEqual(st["c1"]["status"], "FAIL")


class MirrorFakeRun(KeysFakeRun):
    """KeysFakeRun that also answers `--backend d3d12 --dump-caps`."""

    def __init__(self, **kw):
        kw.setdefault("identity", {"vulkan": ("GPU X", "1.4.1"), "d3d11": ("GPU X", "11_1"), "d3d12": ("GPU X", "12_2")})
        super().__init__(**kw)

    def backends(self) -> list[tuple[str, str]]:
        return [(Path(c[c.index("--out") + 1]).stem, c[c.index("--backend") + 1]) for c in self.headless_calls]


def mirror_config(**kw) -> dict:
    cfg = {"phase": "f07", "backend": "d3d12", "phases": ["fx"],
           "consistency": {"d3d11": {"thresholdFlip": 0.01, "thresholdReason": "d3d11 bound"},
                           "vulkan": {"thresholdFlip": 0.02, "thresholdReason": "vulkan bound"}},
           "overrides": {}}
    cfg.update(kw)
    return cfg


class MirrorFixture(unittest.TestCase):
    """A repository with the phase `fx`, tests/golden/f07/mirror.json and run_golden.main (also for test_run_golden_web.py)."""

    HEADER = HashBaselineTest.HEADER

    def setUp(self):
        import hashlib
        self.black = hashlib.sha256(png_rgba(4, 4, bytes(64))).hexdigest()
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-rg-"))
        self.golden_dir = self.tmp / "tests" / "golden"
        (self.golden_dir / "fx").mkdir(parents=True)
        (self.golden_dir / "f07").mkdir()
        self._orig = (rg.find_exe, rg.subprocess.run, rg.GOLDEN_DIR, rg.current_commit)
        rg.find_exe = lambda build_dir, subdir, name, config: Path(name)
        rg.GOLDEN_DIR = self.golden_dir
        rg.current_commit = lambda: "def5678"

    def tearDown(self):
        rg.find_exe, rg.subprocess.run, rg.GOLDEN_DIR, rg.current_commit = self._orig
        shutil.rmtree(self.tmp, ignore_errors=True)

    def twins(self, stem="a", d3d11=None, vulkan=None, **kw) -> list[dict]:
        return [render_case(f"{stem}.d3d11", backend="d3d11", **{**kw, **(d3d11 or {})}),
                render_case(f"{stem}.vulkan", backend="vulkan", **{**kw, **(vulkan or {})})]

    def write(self, cases: list[dict], config: dict | None = None, hashes: dict[str, str] | None = None) -> None:
        (self.golden_dir / "fx" / "cases.json").write_text(json.dumps({"phase": "fx", "cases": cases}), encoding="utf-8")
        (self.golden_dir / "f07" / "mirror.json").write_text(json.dumps(config or mirror_config()), encoding="utf-8")
        if hashes is None:
            hashes = {c["name"]: self.black for c in cases if "compareWith" not in c}
        (self.golden_dir / "fx" / "render_hashes.txt").write_text(
            "\n".join([self.HEADER] + [f"{h}  {n}" for n, h in sorted(hashes.items())]) + "\n", encoding="utf-8")

    def mirror(self, cases: list[dict], **config) -> "rg.Mirror":
        self.write(cases, mirror_config(**config))
        return rg.load_mirror("d3d12", "fx")

    def main(self, fake, *args: str) -> tuple[int, dict, str]:
        import contextlib
        import io
        rg.subprocess.run = fake
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            rc = rg.main(["--phase", "fx", "--build-dir", str(self.tmp), "--out-dir", str(self.tmp / "out"), *args])
        results = self.tmp / "out" / "results.json"
        res = json.loads(results.read_text(encoding="utf-8")) if results.is_file() else {"cases": []}
        return rc, {c["name"]: c for c in res["cases"]}, so.getvalue()


class MirrorTest(MirrorFixture):
    """Plan F7 Task 4: `--mirror d3d12` derives the d3d12 cases of a phase from its committed manifest."""

    def test_names_and_source_case(self):
        cases = self.twins("a", vulkan={"cvars": ["r.X=1"]}) + [
            render_case("sg.d3d11.wide", backend="d3d11"), render_case("only.vulkan", backend="vulkan"),
            {"name": "a.vulkan_vs_d3d11", "test": "a.vulkan", "compareWith": "a.d3d11", "thresholdFlip": 0.01,
             "thresholdReason": "x"}]
        m = self.mirror(cases)
        self.assertEqual([c["name"] for c in m.cases if "compareWith" not in c],
                         ["a.d3d12", "sg.d3d12.wide", "only.d3d12"])
        a = m.cases[0]
        self.assertEqual(a["backend"], "d3d12")
        self.assertNotIn("cvars", a)  # the d3d11 twin is the source
        self.assertEqual([(c["name"], c["test"], c["compareWith"], c["thresholdFlip"], c["thresholdReason"])
                          for c in m.cases if "compareWith" in c],
                         [("a.d3d12_vs_d3d11", "a.d3d12", "a.d3d11", 0.01, "d3d11 bound"),
                          ("a.d3d12_vs_vulkan", "a.d3d12", "a.vulkan", 0.02, "vulkan bound"),
                          ("sg.d3d12.wide_vs_d3d11", "sg.d3d12.wide", "sg.d3d11.wide", 0.01, "d3d11 bound"),
                          ("only.d3d12_vs_vulkan", "only.d3d12", "only.vulkan", 0.02, "vulkan bound")])
        self.assertEqual(sorted(m.partners), ["a.d3d11", "a.vulkan", "only.vulkan", "sg.d3d11.wide"])

    def test_a_name_without_a_backend_gets_a_suffix(self):
        m = self.mirror([render_case("sh0", backend="vulkan", differsFrom={"case": "a.vulkan", "minMeanFlip": 0.01}),
                         render_case("copy", backend="vulkan", sameAs="sh0"), *self.twins("a")])
        by = {c["name"]: c for c in m.cases}
        self.assertEqual(by["sh0.d3d12"]["differsFrom"]["case"], "a.d3d12")
        self.assertEqual(by["copy.d3d12"]["sameAs"], "sh0.d3d12")
        self.assertEqual(by["sh0.d3d12_vs_vulkan"]["compareWith"], "sh0")

    def test_threshold_is_the_larger_twin_value(self):
        cases = self.twins("a", d3d11={"thresholdFlip": 0.01, "thresholdReason": "own"},
                           vulkan={"thresholdFlip": 0.03, "thresholdReason": "filtering"})
        cases += self.twins("b", d3d11={"thresholdFlip": 0.04, "thresholdReason": "own"},
                            vulkan={"thresholdFlip": 0.03, "thresholdReason": "filtering"})
        # No threshold = golden's default 0.05, which is larger than 0.03.
        cases += self.twins("c", vulkan={"thresholdFlip": 0.03, "thresholdReason": "filtering"})
        del cases[4]["thresholdFlip"], cases[4]["thresholdReason"]
        m = {c["name"]: c for c in self.mirror(cases).cases}
        self.assertEqual((m["a.d3d12"]["thresholdFlip"], m["a.d3d12"]["thresholdReason"]), (0.03, "filtering"))
        self.assertEqual((m["b.d3d12"]["thresholdFlip"], m["b.d3d12"]["thresholdReason"]), (0.04, "own"))
        self.assertNotIn("thresholdFlip", m["c.d3d12"])

    def test_relations_and_out_are_rewritten(self):
        cases = self.twins("a", d3d11={"out": "build/x/\u00e7 a d3d11.png"}) + [
            render_case("b.d3d11", backend="d3d11", sameAs="a.d3d11"),
            render_case("c.d3d11", backend="d3d11", differsFrom={"case": "a.d3d11", "minMeanFlip": 0.1})]
        m = {c["name"]: c for c in self.mirror(cases).cases}
        self.assertEqual(m["a.d3d12"]["out"], "build/x/\u00e7 a d3d12.png")
        self.assertEqual(m["b.d3d12"]["sameAs"], "a.d3d12")
        self.assertEqual(m["c.d3d12"]["differsFrom"], {"case": "a.d3d12", "minMeanFlip": 0.1})

    def test_feature_level_cases_are_skipped_and_counted(self):
        cases = self.twins("a") + [render_case("a.fl10.d3d11", backend="d3d11", d3d11FeatureLevel="10_0")]
        self.write(cases)
        self.assertEqual(rg.load_mirror("d3d12", "fx").skipped, ["a.fl10.d3d11"])
        rc, st, log = self.main(MirrorFakeRun(), "--mirror", "d3d12")
        self.assertEqual(rc, 0, log)
        self.assertIn("mirror d3d12 of fx: 1 case(s), 2 pair(s); 1 d3d11FeatureLevel case(s) skipped (T0", log)
        self.assertEqual(sorted(st), ["a.d3d12", "a.d3d12_vs_d3d11", "a.d3d12_vs_vulkan"])

    def test_expected_fail_cap_is_per_mirrored_set(self):
        # 9 of 90 renders would be within 10 % in the source; the mirror has 45 renders, so its cap is 4.
        cases = [c for i in range(45) for c in self.twins(f"c{i}", set="s", **({"expectedFail": "known"} if i < 5 else {}))]
        self.write(cases)
        fake = MirrorFakeRun(statuses={f"c{i}.d3d12": "FAIL" for i in range(5)})
        rc, st, log = self.main(fake, "--mirror", "d3d12")
        self.assertEqual(st["c0.d3d12"]["status"], "XFAIL")
        self.assertEqual(rc, 1, log)
        self.assertIn("set s: 5 expected-fail cases exceed the cap of 4", log)

    def test_overrides(self):
        cases = self.twins("a", d3d11={"thresholdFlip": 0.02, "thresholdReason": "r"})
        probe = {"x": 0, "y": 0, "rgba": [0, 0, 0, 0], "tol": 0}
        m = {c["name"]: c for c in self.mirror(cases, overrides={
            "a.d3d12": {"probes": [probe]},
            "a.d3d12_vs_vulkan": {"thresholdFlip": 0.027, "thresholdReason": "driver filtering"}}).cases}
        self.assertEqual(m["a.d3d12"]["probes"], [probe])
        self.assertEqual((m["a.d3d12_vs_vulkan"]["thresholdFlip"], m["a.d3d12_vs_vulkan"]["thresholdReason"]),
                         (0.027, "driver filtering"))
        for bad, msg in (({"nope.d3d12": {"probes": []}}, "override 'nope.d3d12' matches no mirrored case or pair"),
                         ({"a.d3d11": {"probes": []}}, "override 'a.d3d11' matches no"),
                         ({"a.d3d12": {"thresholdFlip": 0.03, "thresholdReason": "x"}}, "above the larger twin value"),
                         ({"a.d3d12_vs_vulkan": {"thresholdFlip": 0.03}}, "needs a 'thresholdReason'"),
                         ({"a.d3d12_vs_vulkan": {"probes": [probe]}}, "'probes' is a render-case key"),
                         ({"a.d3d12": {"cvars": []}}, "unknown key 'cvars'")):
            with self.subTest(bad=bad):
                self.write(cases, mirror_config(overrides=bad))
                rc, _, log = self.main(MirrorFakeRun(), "--mirror", "d3d12")
                self.assertEqual(rc, 2, log)
                self.assertIn(msg, log)

    def raised(self, twins_flip, threshold: float) -> tuple[int, dict, str]:
        """A mirror run with a.d3d12_vs_vulkan (bound 0.02) at 0.021, the pair's bound overridden to `threshold`."""
        self.write(self.twins("a"), mirror_config(overrides={
            "a.d3d12_vs_vulkan": {"thresholdFlip": threshold, "thresholdReason": "driver filtering"}}))
        fake = MirrorFakeRun(flips={"a.d3d12_vs_vulkan": 0.021, "a.d3d12_vs_vulkan.twins": twins_flip})
        rc, st, log = self.main(fake, "--mirror", "d3d12")
        self.assertIn("a.d3d12_vs_vulkan.twins", fake.batch_names)
        self.assertNotIn("a.d3d12_vs_vulkan.twins", st)
        batch = json.loads((self.tmp / "out" / "batch_manifest.json").read_text(encoding="utf-8"))["cases"]
        helper = next(c for c in batch if c["name"].endswith(".twins"))
        self.assertEqual({Path(helper["test"]).stem, Path(helper["ref"]).stem}, {"a.d3d11", "a.vulkan"})
        return rc, st, log

    def test_raised_pair_override_within_the_twins_flip_passes(self):
        rc, st, log = self.raised(0.0215, 0.0235)
        self.assertEqual((rc, st["a.d3d12_vs_vulkan"]["status"]), (0, "PASS"), log)
        self.assertEqual(st["a.d3d12_vs_vulkan"]["twinsFlip"], 0.0215)

    def test_raised_pair_override_needs_twins_over_the_bound(self):
        for flip in (0.02, 0.0, None):
            with self.subTest(flip=flip):
                rc, st, log = self.raised(flip, 0.0215)
                self.assertEqual((rc, st["a.d3d12_vs_vulkan"]["status"], st["a.d3d12_vs_vulkan"]["reason"]),
                                 (1, "FAIL", "override-not-allowed"), log)
                self.assertIn("is unknown" if flip is None else "is not over the bound 0.02", log)
                self.assertEqual(st["a.d3d12_vs_d3d11"]["status"], "PASS")

    def test_raised_pair_override_is_at_most_the_twins_flip_plus_0_002(self):
        rc, st, log = self.raised(0.0215, 0.0236)
        self.assertEqual((rc, st["a.d3d12_vs_vulkan"]["reason"]), (1, "override-not-allowed"), log)
        self.assertIn("0.0236 is above the case's own Vulkan vs D3D11 mean FLIP 0.0215 + 0.002", log)

    def test_raised_pair_override_needs_both_twins(self):
        self.write([render_case("only.vulkan", backend="vulkan")], mirror_config(overrides={
            "only.d3d12_vs_vulkan": {"thresholdFlip": 0.021, "thresholdReason": "x"}}))
        rc, _, log = self.main(MirrorFakeRun(), "--mirror", "d3d12")
        self.assertEqual(rc, 2, log)
        self.assertIn("no Vulkan and D3D11 twins", log)

    def test_override_of_another_phase_is_known(self):
        (self.golden_dir / "fy").mkdir()
        (self.golden_dir / "fy" / "cases.json").write_text(
            json.dumps({"phase": "fy", "cases": self.twins("z")}), encoding="utf-8")
        m = self.mirror(self.twins("a"), phases=["fx", "fy"],
                        overrides={"z.d3d12_vs_d3d11": {"thresholdFlip": 0.011, "thresholdReason": "x"}})
        self.assertEqual({c["name"] for c in m.cases}, {"a.d3d12", "a.d3d12_vs_d3d11", "a.d3d12_vs_vulkan"})

    def test_phase_not_mirrored_and_option_errors(self):
        self.write(self.twins("a"), mirror_config(phases=["f02"]))
        rc, _, log = self.main(MirrorFakeRun(), "--mirror", "d3d12")
        self.assertEqual(rc, 2, log)
        self.assertIn("phase 'fx' is not in 'phases'", log)
        self.write(self.twins("a"))
        for args, msg in ((["--partner-dir", str(self.tmp)], "--partner-dir needs --mirror"),
                          (["--jobs", "0"], "--jobs must be >= 1"),
                          (["--mirror", "d3d12", "--partner-dir", str(self.tmp / "out")], "is the output directory"),
                          (["--mirror", "d3d12", "--partner-dir", str(self.tmp / "none")], "is not a directory")):
            rc, _, log = self.main(MirrorFakeRun(), *args)
            self.assertEqual(rc, 2, log)
            self.assertIn(msg, log)

    def test_partners_are_rendered_without_partner_dir(self):
        # The partner's own "out" belongs to the normal run: this run renders it into its own directory.
        self.write(self.twins("a", d3d11={"out": "build/f7_mirror_test/a d3d11.png"}))
        fake = MirrorFakeRun()
        try:
            rc, st, log = self.main(fake, "--mirror", "d3d12")
        finally:
            shutil.rmtree(REPO / "build" / "f7_mirror_test", ignore_errors=True)
        self.assertEqual(rc, 0, log)
        self.assertEqual(sorted(b for _, b in fake.backends()), ["d3d11", "d3d12", "vulkan"])
        self.assertIn(("a.d3d11", "d3d11"), fake.backends())
        self.assertEqual(st["a.d3d12_vs_d3d11"]["backendPair"], "d3d12 vs d3d11")

    def test_partner_dir_must_hold_the_baseline_renders(self):
        self.write(self.twins("a"))
        partner = self.tmp / "partner"
        (partner / "render").mkdir(parents=True)
        (partner / "render" / "a.d3d11.png").write_bytes(png_rgba(4, 4, bytes(64)))
        (partner / "render" / "a.vulkan.png").write_bytes(png_rgba(4, 4, bytes([3]) * 64))
        fake = MirrorFakeRun()
        rc, st, log = self.main(fake, "--mirror", "d3d12", "--partner-dir", str(partner))
        self.assertEqual(fake.backends(), [("a.d3d12", "d3d12")])
        self.assertEqual(rc, 1, log)
        self.assertEqual(st["a.d3d12"]["status"], "PASS")
        self.assertEqual(st["a.d3d12_vs_d3d11"]["status"], "PASS")
        self.assertEqual((st["a.d3d12_vs_vulkan"]["status"], st["a.d3d12_vs_vulkan"]["reason"]),
                         ("FAIL", "partner-not-baseline"))
        (partner / "render" / "a.vulkan.png").unlink()
        rc, st, log = self.main(MirrorFakeRun(), "--mirror", "d3d12", "--partner-dir", str(partner))
        self.assertEqual((rc, st["a.d3d12_vs_vulkan"]["reason"]), (1, "partner-not-baseline"), log)

    def test_rendered_partner_that_is_not_the_baseline_fails_the_pair(self):
        self.write(self.twins("a"))
        rc, st, log = self.main(MirrorFakeRun(pixels={"a.vulkan": bytes([3]) * 64}), "--mirror", "d3d12")
        self.assertEqual((rc, st["a.d3d12_vs_vulkan"]["reason"]), (1, "partner-not-baseline"), log)
        # On another device the renders differ by nature: said, not failed (as the hash baseline of a normal run).
        other = {"vulkan": ("GPU Y", "1.4.1"), "d3d11": ("GPU Y", "11_1"), "d3d12": ("GPU Y", "12_2")}
        rc, st, log = self.main(MirrorFakeRun(pixels={"a.vulkan": bytes([3]) * 64}, identity=other), "--mirror", "d3d12")
        self.assertEqual(rc, 0, log)
        self.assertIn("partner renders not compared with their baseline: adapter GPU X", log)

    def test_failed_partner_render_fails_only_its_pair(self):
        self.write(self.twins("a"))
        rc, st, log = self.main(MirrorFakeRun(exits={"a.vulkan": 4}), "--mirror", "d3d12")
        self.assertEqual(rc, 1, log)
        self.assertEqual((st["a.d3d12"]["status"], st["a.d3d12_vs_d3d11"]["status"]), ("PASS", "PASS"))
        self.assertIn("a.vulkan: headless exited 4", st["a.d3d12_vs_vulkan"]["detail"])

    def test_hash_file_of_the_mirror(self):
        self.write(self.twins("a"))
        before = (self.golden_dir / "fx" / "render_hashes.txt").read_bytes()
        rc, _, log = self.main(MirrorFakeRun(), "--mirror", "d3d12", "--update-hashes")
        self.assertEqual(rc, 0, log)
        f = self.golden_dir / "f07" / "render_hashes.fx.txt"
        self.assertEqual(f.read_text(encoding="utf-8").splitlines(),
                         ["# adapter: GPU X; d3d12 12_2; config Debug; commit def5678", f"{self.black}  a.d3d12"])
        self.assertEqual((self.golden_dir / "fx" / "render_hashes.txt").read_bytes(), before)
        rc, _, log = self.main(MirrorFakeRun(), "--mirror", "d3d12")
        self.assertEqual(rc, 0, log)
        self.assertIn("hash baseline: 1 render(s) compared (render_hashes.fx.txt, 1 listed)", log)
        rc, st, log = self.main(MirrorFakeRun(pixels={"a.d3d12": bytes([5]) * 64}), "--mirror", "d3d12")
        self.assertEqual((rc, st["a.d3d12"]["reason"]), (1, "render-changed"), log)

    def test_header_formats(self):
        d3d12 = "# adapter: GPU X; d3d12 12_2; config Debug; commit abc1234"
        self.assertEqual(rg.parse_hash_header(d3d12, ("d3d12",)),
                         {"adapter": "GPU X", "d3d12": "12_2", "config": "Debug", "commit": "abc1234"})
        self.assertEqual(rg.parse_hash_header(self.HEADER)["d3d11"], "11_1")
        self.assertEqual(rg.format_hash_header({"adapter": "GPU X", "d3d12": "12_2"}, "Debug", "abc1234", ("d3d12",)), d3d12)
        for line, backends in ((d3d12, rg.HASH_BACKENDS), (self.HEADER, ("d3d12",))):
            with self.assertRaisesRegex(rg.DriverError, "render hash header must be"):
                rg.parse_hash_header(line, backends)

    def test_jobs_4_equals_jobs_1(self):
        import time
        self.write([c for i in range(12) for c in self.twins(f"c{i}")])

        class Slow(MirrorFakeRun):
            def __call__(self, cmd, **kw):
                res = super().__call__(cmd, **kw)
                if cmd[0] == "headless" and "--out" in cmd:
                    name = Path(cmd[cmd.index("--out") + 1]).stem
                    time.sleep(0.02 if "c0." in name else 0.001)  # the first case finishes last
                    res.stdout = f"rendered {name}\n"
                return res

        def run(jobs: str, *args: str):
            rc, _, log = self.main(Slow(exits={"c3.d3d11": 4}), "--jobs", jobs, *args)
            return rc, log, json.loads((self.tmp / "out" / "results.json").read_text(encoding="utf-8"))

        for args in ((), ("--mirror", "d3d12")):
            self.assertEqual(run("1", *args), run("4", *args))

    def test_committed_manifests_give_the_planned_counts(self):
        rg.GOLDEN_DIR = REPO / "tests" / "golden"
        counts, pairs, skipped = [], 0, 0
        for phase in ("f02", "f03", "f04", "f05", "f06", "f06b", "f06n", "f16", "f08", "f09"):
            m = rg.load_mirror("d3d12", phase)
            renders = [c for c in m.cases if "compareWith" not in c]
            counts.append(len(renders))
            pairs += len(m.cases) - len(renders)
            skipped += len(m.skipped)
            for c in renders:
                self.assertEqual(c["backend"], "d3d12")
                self.assertNotIn("d3d11", c["name"] + c.get("out", ""))
        self.assertEqual(counts, [4, 96, 59, 13, 117, 55, 37, 25, 32, 4])
        self.assertEqual(skipped, 65 + 4 + 2 + 20 + 1)
        self.assertEqual(pairs, 7 + 192 + 118 + 18 + 233 + 102 + 74 + 43 + 63 + 8)  # every vulkan / d3d11 render case with a mirror


class InteractCaseKeysTest(unittest.TestCase):
    """Plan F16 Task 6: "interact" (headless --interact), "hashOnly", and "sameAs" without a "ref"."""

    setUp, tearDown, bad = F5CaseKeysTest.setUp, F5CaseKeysTest.tearDown, F5CaseKeysTest.bad

    @staticmethod
    def no_ref(name: str, **kw) -> dict:
        c = render_case(name, **kw)
        del c["ref"]
        return c

    def run_cases(self, cases, baseline: dict[str, str] | None = None):
        import argparse
        import contextlib
        import io
        fx = self.golden_dir / "fx"
        (fx / "cases.json").write_text(json.dumps({"phase": "fx", "cases": cases}), encoding="utf-8")
        if baseline is not None:
            (fx / "render_hashes.txt").write_text(
                "\n".join([HashBaselineTest.HEADER] + [f"{sha}  {n}" for n, sha in baseline.items()]) + "\n", encoding="utf-8")
        rg.subprocess.run = KeysFakeRun()
        out = self.tmp / "out"
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            rc = rg.run(argparse.Namespace(build_dir=str(self.tmp), phase="fx", config="Debug", out_dir=str(out)))
        res = json.loads((out / "results.json").read_text(encoding="utf-8"))
        batch = json.loads((out / "batch_manifest.json").read_text(encoding="utf-8"))
        return rc, {c["name"]: c for c in res["cases"]}, {c["name"]: c for c in batch["cases"]}, so.getvalue()

    def test_interact_becomes_a_repo_relative_option(self):
        c = render_case(interact="tests/assets/f16/click.json")
        rg.load_manifest(write_cases(self.tmp, [c]))
        cmd = rg.headless_command(Path("headless"), c, Path("o.png"))
        self.assertEqual(Path(cmd[cmd.index("--interact") + 1]), REPO / "tests" / "assets" / "f16" / "click.json")
        self.assertNotIn("--interact", rg.headless_command(Path("headless"), render_case(), Path("o.png")))
        for bad in ("", 3, None, ["a.json"]):
            self.bad([render_case(interact=bad)], "'interact' must be a script path")
        for key, value in (("animations", "all"), ("layers", ["anim=0"]), ("time", 1.0), ("bench", 3), ("frames", 2)):
            self.bad([render_case(interact="a.json", **{key: value})], f"'interact' and '{key}' are exclusive")

    def test_frames_and_time_step(self):
        c = render_case(frames=3, timeStep=0.0166667)
        rg.load_manifest(write_cases(self.tmp, [c]))
        cmd = rg.headless_command(Path("headless"), c, Path("o.png"))
        self.assertEqual(cmd[cmd.index("--frames") + 1], "3")
        self.assertEqual(cmd[cmd.index("--time-step") + 1], "0.0166667")
        plain = rg.headless_command(Path("headless"), render_case(), Path("o.png"))
        self.assertNotIn("--frames", plain)
        self.assertNotIn("--time-step", plain)
        for bad in (0, -1, 1.5, True, "3", None):
            self.bad([render_case(frames=bad)], "'frames' must be a positive integer")
        for bad in (True, "1", None, float("inf")):
            self.bad([render_case(frames=2, timeStep=bad)], "'timeStep' must be a finite number")
        self.bad([render_case(timeStep=0.1)], "'timeStep' needs 'frames'")
        self.bad([render_case(frames=2, bench=2)], "'frames' and 'bench' are exclusive")
        self.bad([render_case("a"), render_case("b"),
                  {"name": "c", "test": "a", "compareWith": "b", "thresholdFlip": 0.1, "thresholdReason": "x",
                   "frames": 2}], "render-case key")

    def test_ref_is_needed_without_hash_only_and_same_as(self):
        self.bad([self.no_ref("a")], "'ref' must be a string")
        self.bad([render_case("a", hashOnly=False)], "'hashOnly' must be true")
        self.bad([render_case("a", hashOnly=True)], "'hashOnly' and 'ref' are exclusive")
        self.bad([render_case("a"), self.no_ref("b", hashOnly=True, sameAs="a")], "'hashOnly' and 'sameAs' are exclusive")
        self.bad([render_case("a"), render_case("b"),
                  {"name": "c", "test": "a", "compareWith": "b", "thresholdFlip": 0.1, "thresholdReason": "x",
                   "hashOnly": True}], "render-case key")

    def test_the_reference_is_the_other_render_or_the_render_itself(self):
        import hashlib
        black = hashlib.sha256(png_rgba(4, 4, bytes(64))).hexdigest()
        cases = [self.no_ref("a", hashOnly=True), self.no_ref("b", sameAs="a")]
        rc, st, batch, log = self.run_cases(cases, {"a": black, "b": black})
        self.assertEqual(rc, 0, log)
        self.assertEqual({c["status"] for c in st.values()}, {"PASS"})
        self.assertEqual({Path(c["ref"]).name for c in batch.values()}, {"a.png"})

    def test_a_hash_only_case_needs_a_line_in_the_compared_baseline(self):
        cases = [self.no_ref("a", hashOnly=True)]
        rc, st, _, log = self.run_cases(cases, {})
        self.assertEqual(rc, 1, log)
        self.assertEqual((st["a"]["status"], st["a"]["reason"]), ("FAIL", "no-hash"))


class FilterFakeRun(KeysFakeRun):
    """KeysFakeRun whose golden applies the batch's thresholdFlip to `flips` (as the real one does)."""

    def __call__(self, cmd, **kw):
        res = super().__call__(cmd, **kw)
        if cmd[0] == "golden":
            limits = {c["name"]: c.get("thresholdFlip", 0.05) for c in
                      json.loads(Path(cmd[cmd.index("--manifest") + 1]).read_text(encoding="utf-8"))["cases"]}
            results = Path(cmd[cmd.index("--out") + 1], "results.json")
            data = json.loads(results.read_text(encoding="utf-8"))
            for c in data["cases"]:
                if c["flipMean"] > limits[c["name"]]:
                    c.update(status="FAIL", reason="over-threshold")
                    res.returncode = 1
            results.write_text(json.dumps(data), encoding="utf-8")
        return res


class FilterBase(unittest.TestCase):
    """Runs run_golden.main() on a phase "fx" of its own."""

    LAVAPIPE = {"vulkan": ("llvmpipe (LLVM 21.1.8, 256 bits)", "1.4.335"), "d3d11": ("llvmpipe", "11_1")}

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-rg-"))
        self.golden_dir = self.tmp / "tests" / "golden"
        (self.golden_dir / "fx").mkdir(parents=True)
        self._orig = (rg.find_exe, rg.subprocess.run, rg.GOLDEN_DIR, rg.current_commit)
        rg.find_exe = lambda build_dir, subdir, name, config: Path(name)
        rg.GOLDEN_DIR = self.golden_dir
        rg.current_commit = lambda: "def5678"

    def tearDown(self):
        rg.find_exe, rg.subprocess.run, rg.GOLDEN_DIR, rg.current_commit = self._orig
        shutil.rmtree(self.tmp, ignore_errors=True)

    PAIR = [render_case("a.vulkan"), render_case("a.d3d11", backend="d3d11"),
            {"name": "a.vulkan_vs_d3d11", "test": "a.vulkan", "compareWith": "a.d3d11", "thresholdFlip": 0.01,
             "thresholdReason": "x"}]

    def write_hashes(self, names: list[str]) -> None:
        import hashlib
        black = hashlib.sha256(png_rgba(4, 4, bytes(64))).hexdigest()
        (self.golden_dir / "fx" / "render_hashes.txt").write_text(
            "\n".join([HashBaselineTest.HEADER] + [f"{black}  {n}" for n in sorted(names)]) + "\n", encoding="utf-8")

    def overrides(self, overrides: dict, **kw) -> str:
        path = self.tmp / "lavapipe.json"
        path.write_text(json.dumps({"comment": "test", "adapter": "llvmpipe*", "smoke": [], "overrides": overrides, **kw}),
                        encoding="utf-8")
        return str(path)

    def main(self, cases: list[dict], fake, *args: str) -> tuple[int, dict, str]:
        import contextlib
        import io
        (self.golden_dir / "fx" / "cases.json").write_text(json.dumps({"phase": "fx", "cases": cases}), encoding="utf-8")
        rg.subprocess.run = fake
        so = io.StringIO()
        with contextlib.redirect_stdout(so), contextlib.redirect_stderr(so):
            rc = rg.main(["--phase", "fx", "--build-dir", str(self.tmp), "--out-dir", str(self.tmp / "out"), *args])
        results = self.tmp / "out" / "results.json"
        res = json.loads(results.read_text(encoding="utf-8")) if results.is_file() else {"cases": []}
        results.unlink(missing_ok=True)
        return rc, res, so.getvalue()

    def names(self, res: dict) -> list[str]:
        return [c["name"] for c in res["cases"]]


class FilterTest(FilterBase):
    """Plan F12 Task 8: --backends, --only and --adapter-overrides (the committed goldens on lavapipe)."""

    def test_backends_filter_lists_what_was_not_run(self):
        fake = FilterFakeRun()
        rc, res, log = self.main(self.PAIR, fake, "--backends", "vulkan")
        self.assertEqual(rc, 0, log)
        self.assertEqual(self.names(res), ["a.vulkan"])
        self.assertEqual((res["notRun"], res["notRunCases"]), (2, ["a.d3d11", "a.vulkan_vs_d3d11"]))
        self.assertIn("run_golden: notRun: 2 (a.d3d11, a.vulkan_vs_d3d11)", log)
        self.assertEqual(len(fake.headless_calls), 1)
        rc, res, _ = self.main(self.PAIR, FilterFakeRun(), "--backends", "vulkan,d3d11")
        self.assertEqual((rc, self.names(res), res["notRun"]), (0, ["a.vulkan", "a.d3d11", "a.vulkan_vs_d3d11"], 0))
        rc, res, log = self.main(self.PAIR[1:2], FilterFakeRun(), "--backends", "vulkan")
        self.assertEqual((rc, res["cases"]), (2, []))
        self.assertIn("no case left", log)
        rc, _, log = self.main(self.PAIR, FilterFakeRun(), "--backends", "vulcan")
        self.assertEqual(rc, 2)
        self.assertIn("vulcan", log)

    def test_only_filter(self):
        cases = [render_case(n) for n in ("a.vulkan", "b.vulkan", "c.vulkan")] + self.PAIR[1:]
        rc, res, log = self.main(cases, FilterFakeRun(), "--only", "a.v*", "--only", "c.vulkan")
        self.assertEqual((rc, self.names(res)), (0, ["a.vulkan", "c.vulkan"]), log)
        self.assertEqual(res["notRunCases"], ["b.vulkan", "a.d3d11", "a.vulkan_vs_d3d11"])
        rc, _, log = self.main(cases, FilterFakeRun(), "--only", "a.*", "--only", "zz*")  # a typo is never a smaller run
        self.assertEqual(rc, 2)
        self.assertIn("--only 'zz*' matches no render case", log)

    def test_a_filtered_case_keeps_the_case_its_rule_needs(self):
        cases = [render_case("a"), render_case("b", differsFrom={"case": "a", "minMeanFlip": 0.1})]
        rc, _, log = self.main(cases, FilterFakeRun(), "--only", "b")
        self.assertEqual(rc, 2)
        self.assertIn("case 'b': its differsFrom case 'a' is not in this run", log)

    def test_the_cap_does_not_depend_on_only(self):
        cases = [render_case(f"c{i}", set="s") for i in range(10)]
        cases[0]["expectedFail"] = "known"
        rc, res, log = self.main(cases, FilterFakeRun(flips={"c0": 0.5}), "--only", "c0")
        self.assertEqual((rc, res["cases"][0]["status"]), (0, "XFAIL"), log)

    def test_filters_and_a_new_baseline_or_a_mirror_exclude_each_other(self):
        for option in (["--backends", "vulkan"], ["--only", "a.*"], ["--adapter-overrides", self.overrides({})]):
            for other in (["--update-hashes"], ["--mirror", "d3d12"]):
                rc, _, log = self.main(self.PAIR, FilterFakeRun(), *option, *other)
                self.assertEqual(rc, 2, log)
                self.assertIn(f"exclude {other[0]}", log)
        self.assertFalse((self.golden_dir / "fx" / "render_hashes.txt").exists())

    def test_a_filtered_run_on_the_baseline_adapter_compares_its_hashes(self):
        self.write_hashes(["a.vulkan", "a.d3d11"])
        rc, _, log = self.main(self.PAIR, FilterFakeRun(), "--backends", "vulkan")
        self.assertEqual(rc, 0, log)
        self.assertIn("hash baseline: 1 render(s) compared (render_hashes.txt, 2 listed)", log)

    def override(self, **kw) -> dict:
        return {"fx:a.vulkan": {"thresholdFlip": 0.032, "measuredFlip": 0.03, "thresholdReason": "cause", **kw}}

    def test_override_raises_the_threshold_on_its_adapter(self):
        fake = FilterFakeRun(flips={"a.vulkan": 0.03}, identity=self.LAVAPIPE)
        rc, res, log = self.main(self.PAIR, fake, "--backends", "vulkan", "--adapter-overrides",
                                 self.overrides(self.override()))
        self.assertEqual((rc, res["cases"][0]["status"]), (0, "PASS"), log)
        self.assertEqual(res["cases"][0]["thresholdReason"], "cause")
        self.assertIn("adapter overrides: 1 used on llvmpipe (LLVM 21.1.8, 256 bits): a.vulkan", log)

    def test_override_ignored_on_other_adapter(self):
        rc, res, log = self.main(self.PAIR, FilterFakeRun(flips={"a.vulkan": 0.03}), "--adapter-overrides",
                                 self.overrides(self.override()))
        self.assertEqual(rc, 1, log)
        self.assertEqual({c["name"]: c["status"] for c in res["cases"]}["a.vulkan"], "FAIL")
        self.assertIn("adapter overrides not used: GPU X is not llvmpipe*", log)

    def test_override_without_reason_is_an_error(self):
        bad = [({"thresholdReason": None}, "thresholdReason"), ({"thresholdReason": " "}, "thresholdReason"),
               ({"measuredFlip": None}, "measuredFlip"), ({"thresholdFlip": 0.0321}, "measuredFlip"),
               ({"thresholdFlip": 0.011, "measuredFlip": 0.009}, "not over"), ({"probes": []}, "probes")]
        for change, message in bad:
            entry = {k: v for k, v in self.override(**change)["fx:a.vulkan"].items() if v is not None}
            for identity in (None, self.LAVAPIPE):  # the file is checked on every adapter
                rc, _, log = self.main(self.PAIR, FilterFakeRun(identity=identity), "--adapter-overrides",
                                       self.overrides({"fx:a.vulkan": entry}))
                self.assertEqual(rc, 2, (change, log))
                self.assertIn(message, log)
        for name in ("fx:nope", "a.vulkan", "fx:a.vulkan_vs_d3d11", "nope:a.vulkan"):
            for kw in ({"overrides": {name: self.override()["fx:a.vulkan"]}}, {"overrides": {}, "smoke": [name]}):
                rc, _, log = self.main(self.PAIR, FilterFakeRun(), "--adapter-overrides", self.overrides(**kw))
                self.assertEqual(rc, 2, log)
                self.assertIn(name.partition(":")[0], log)

    def test_hash_only_case_without_a_compared_baseline_is_rendered_not_compared(self):
        only = {k: v for k, v in render_case("h", hashOnly=True).items()
                if k not in ("ref", "thresholdFlip", "thresholdReason")}
        ruled = {**only, "name": "r", "differsFrom": {"case": "h", "minMeanFlip": 0.1}}
        self.write_hashes(["h", "r"])
        fake = FilterFakeRun(flips={"r.differsFrom": 0.5}, identity=self.LAVAPIPE)
        rc, res, log = self.main([only, ruled], fake, "--backends", "vulkan")
        self.assertEqual(rc, 0, log)
        h, r = res["cases"]
        self.assertEqual((h["status"], h["reason"], h["detail"]), ("RENDERED", "no-comparison", "rendered, not compared"))
        self.assertEqual(r["status"], "PASS")
        self.assertIn("run_golden: rendered, not compared: 1 (h)", log)
        rc, res, log = self.main([only, ruled], FilterFakeRun(exits={"h": 4}, identity=self.LAVAPIPE), "--backends", "vulkan")
        self.assertEqual((rc, res["cases"][0]["status"]), (1, "FAIL"), log)
        # the committed adapter compares the hash, as before
        rc, res, log = self.main([only, ruled], FilterFakeRun(flips={"r.differsFrom": 0.5}), "--backends", "vulkan")
        self.assertEqual((rc, res["cases"][0]["status"]), (0, "PASS"), log)

    def test_hash_header_unchanged_without_new_options(self):
        self.write_hashes(["a.vulkan", "a.d3d11"])
        case = {"status": "PASS", "reason": "ok", "detail": "", "flipMean": 0.0}
        expected = {"phase": "fx", "cases": [
            {"name": "a.vulkan", **case, "backend": "vulkan", "scene": "builtin:triangle", "thresholdReason": "test"},
            {"name": "a.d3d11", **case, "backend": "d3d11", "scene": "builtin:triangle", "thresholdReason": "test"},
            {"name": "a.vulkan_vs_d3d11", **case, "backendPair": "vulkan vs d3d11", "scene": "builtin:triangle",
             "compare": "a.vulkan vs a.d3d11", "thresholdReason": "x"}]}
        rc, res, log = self.main(self.PAIR, KeysFakeRun())
        self.assertEqual((rc, res), (0, expected), log)
        self.assertIn("hash baseline: 2 render(s) compared (render_hashes.txt, 2 listed)", log)
        rc, res, log = self.main(self.PAIR, KeysFakeRun(identity=self.LAVAPIPE))
        self.assertEqual((rc, res), (0, expected), log)
        self.assertIn("hash baseline not compared: adapter GPU X; vulkan 1.4.1; d3d11 11_1 != ", log)
        self.assertNotIn("notRun", log)


class MetalTest(FilterBase):
    """Plan F13 Task 8: --backends metal, the Vulkan cases of a phase on Metal, against the committed references only."""

    METAL = {"metal": ("Apple Paravirtual device", "Metal, Apple5"), "vulkan": ("GPU X", "1.4.1"), "d3d11": ("GPU X", "11_1")}

    def fake(self, **kw):
        return FilterFakeRun(identity=self.METAL, **kw)

    def test_every_vulkan_case_becomes_a_metal_case(self):
        self.write_hashes(["a.vulkan", "a.d3d11"])
        cases = [*self.PAIR, render_case("plain", cvars=["r.X=1"], differsFrom={"case": "a.vulkan", "minMeanFlip": 0.1}),
                 render_case("t0.d3d11_fl10_0", backend="d3d11")]
        fake = self.fake(flips={"plain.metal.differsFrom": 0.5})
        rc, res, log = self.main(cases, fake, "--backends", "metal")
        self.assertEqual((rc, self.names(res)), (0, ["a.metal", "plain.metal"]), log)
        self.assertEqual([c["backend"] for c in res["cases"]], ["metal", "metal"])
        self.assertEqual((res["notRun"], res["notRunCases"]), (0, []))
        self.assertEqual([c[c.index("--backend") + 1] for c in fake.headless_calls], ["metal", "metal"])
        self.assertIn("r.X=1", fake.headless_calls[1])
        self.assertNotIn("hash baseline", log)  # no hashes for Metal, and those of the phase are of another backend
        rc, res, log = self.main(cases, self.fake(flips={"a.metal": 0.02}), "--backends", "metal", "--only", "a.metal")
        self.assertEqual((rc, res["cases"][0]["status"], res["notRunCases"]), (1, "FAIL", ["plain.metal"]), log)

    def test_metal_runs_alone_and_without_hashes(self):
        for option, message in ((["--backends", "metal,vulkan"], "metal"), (["--backends", "metal", "--update-hashes"], "exclude")):
            rc, _, log = self.main(self.PAIR, self.fake(), *option)
            self.assertEqual(rc, 2, log)
            self.assertIn(message, log)

    def test_an_own_vulkan_reference_is_not_the_reference_of_metal(self):
        d3d11 = render_case("s.d3d11", backend="d3d11", ref="s.png", thresholdReason="common")
        own = render_case("s.vulkan", ref="s.vulkan.png", thresholdReason="own")
        alone = render_case("q.vulkan", ref="q.vulkan.png")
        cases, sources = rg.metal_cases([own, d3d11, alone])
        self.assertEqual([(c["name"], c["ref"], c["thresholdReason"]) for c in cases],
                         [("s.metal", "s.png", "common"), ("q.metal", "q.vulkan.png", "test")])
        self.assertEqual(sources, {"s.metal": "s.vulkan", "q.metal": "q.vulkan"})

    def test_overrides_and_smoke_name_metal_cases(self):
        override = {"thresholdFlip": 0.032, "measuredFlip": 0.03, "thresholdReason": "cause"}
        path = self.overrides({"fx:a.metal": override}, adapter="Apple Paravirtual device", smoke=["fx:a.metal"])
        rc, res, log = self.main(self.PAIR, self.fake(flips={"a.metal": 0.03}), "--backends", "metal", "--adapter-overrides", path)
        self.assertEqual((rc, res["cases"][0]["status"]), (0, "PASS"), log)
        self.assertIn("metal: adapter overrides: 1 used on Apple Paravirtual device: a.metal", log)

    def test_hash_only_is_rendered_not_compared(self):
        only = {k: v for k, v in render_case("h", hashOnly=True).items() if k not in ("ref", "thresholdFlip", "thresholdReason")}
        rc, res, log = self.main([only], self.fake(), "--backends", "metal")
        self.assertEqual((rc, res["cases"][0]["status"]), (0, "RENDERED"), log)

    def test_the_vulkan_renders_of_a_partner_dir_are_a_report(self):
        partner = self.tmp / "partner"
        (partner / "render").mkdir(parents=True)
        cases = [render_case("a.vulkan"), render_case("b.vulkan")]
        (partner / "render" / "a.vulkan.png").write_bytes(png_rgba(4, 4, bytes(64)))
        rc, res, log = self.main(cases, self.fake(flips={"a.metal.partner": 0.5}), "--backends", "metal", "--partner-dir", str(partner))
        self.assertEqual((rc, self.names(res)), (0, ["a.metal", "b.metal"]), log)
        self.assertEqual([c.get("flipVsVulkan") for c in res["cases"]], [0.5, None])
        self.assertIn("run_golden: report only: a.metal against the vulkan render of --partner-dir: mean FLIP 0.50000", log)
        rc, _, log = self.main(cases, self.fake(), "--backends", "vulkan", "--partner-dir", str(partner))
        self.assertEqual(rc, 2, log)

    def test_the_committed_phases(self):
        rg.GOLDEN_DIR = REPO / "tests" / "golden"
        listed = json.loads((rg.GOLDEN_DIR / "f13" / "cases.json").read_text(encoding="utf-8"))
        self.assertEqual({p.parent.name for p in rg.GOLDEN_DIR.glob("*/cases.json")} - {"f13"}, set(listed["phases"]))
        for phase, count in listed["phases"].items():
            cases, _ = rg.metal_cases(rg.load_manifest(rg.manifest_path(rg.GOLDEN_DIR, phase))["cases"])
            rg.check_cases(cases)
            self.assertEqual(len(cases), count, phase)
            for c in cases:
                self.assertNotIn("vulkan", c["name"])
                self.assertEqual("vulkan" in c.get("ref", ""), c["name"] == "TransmissionTest.q0.metal", c["name"])


class PixelFakeRun(HashFakeRun):
    """HashFakeRun whose golden reads the two images of a batch case, as the real one does: "flipMean" is the mean over the
    pixels of the largest channel difference / 255. A missing image and different channel counts fail, too."""

    def __call__(self, cmd, **kw):
        res = super().__call__(cmd, **kw)
        if cmd[0] == "golden":
            manifest = Path(cmd[cmd.index("--manifest") + 1])
            batch = {c["name"]: c for c in json.loads(manifest.read_text(encoding="utf-8"))["cases"]}
            results = Path(cmd[cmd.index("--out") + 1], "results.json")
            data = json.loads(results.read_text(encoding="utf-8"))
            for c in data["cases"]:
                b = batch[c["name"]]
                files = [manifest.parent / b[k] for k in ("test", "ref")]
                c.update(flipMean=None, thresholdFlip=b.get("thresholdFlip", 0.05), test=b["test"], ref=b["ref"])
                if not all(f.is_file() for f in files):
                    c.update(status="FAIL", reason="missing-test")
                elif files[0].read_bytes()[25] != files[1].read_bytes()[25]:
                    c.update(status="FAIL", reason="size-mismatch", detail="channel mismatch")
                else:
                    (w, h, a), (_, _, r) = (rg.decode_png(f.read_bytes()) for f in files)
                    c["flipMean"] = sum(max(abs(a[p + k] - r[p + k]) for k in range(4)) for p in range(0, len(a), 4)) / 255 / (w * h)
                    if c["flipMean"] > c["thresholdFlip"]:
                        c.update(status="FAIL", reason="over-threshold", detail="flipMean over threshold")
                res.returncode |= c["status"] == "FAIL"
            results.write_text(json.dumps(data), encoding="utf-8")
        return res


class IgnoreOneStepTest(FilterBase):
    """Plan F12, "Task 8 accepted": an override with "ignoreOneStep" compares the mean FLIP without the one-step differences
    with the threshold that the case has everywhere."""

    REF = bytes([100, 100, 100, 255]) * 16
    RULE = {"ignoreOneStep": True, "measuredFlip": 0.003, "thresholdReason": "a tie"}

    def one(self, test: bytes, rule: dict | None = None, threshold=0.002, **kw) -> tuple[int, dict, str]:
        """A run of one 4 x 4 case whose reference is REF; one step on every pixel is 1 / 255 = 0.0039."""
        (self.golden_dir / "fx" / "ref.png").write_bytes(png_rgba(4, 4, self.REF))
        fake = PixelFakeRun(**{"pixels": {"a.vulkan": test}, "identity": self.LAVAPIPE, **kw})
        rc, res, log = self.main([render_case("a.vulkan", thresholdFlip=threshold)], fake, "--adapter-overrides",
                                 self.overrides({"fx:a.vulkan": rule or self.RULE}))
        return rc, (res["cases"] or [{}])[0], log

    def change(self, pixels: int, *steps: int) -> bytes:
        return bytes(v + (steps[i % 4] if i < pixels * 4 else 0) for i, v in enumerate(self.REF))

    def test_one_step_everywhere_passes_and_its_share_and_the_raw_flip_are_printed(self):
        rc, case, log = self.one(self.change(12, 1, -1, 1, 0))
        self.assertEqual((rc, case["status"], case["reason"], case["thresholdFlip"]), (0, "PASS", "ok", 0.002), log)
        self.assertAlmostEqual(case["flipMean"], 0.75 / 255)  # the raw value
        self.assertEqual((case["flipWithoutOneStep"], case["oneStepShare"], case["thresholdReason"]), (0.0, 0.75, "a tie"))
        self.assertTrue(case["test"].endswith("render/a.vulkan.png"))  # the report shows the render
        line = "one-step differences ignored: 75.00 % of the pixels; mean FLIP 0.00294 with them, 0.00000 without, threshold 0.002"
        self.assertEqual(case["detail"], line)
        self.assertIn(f"run_golden: case 'a.vulkan': {line}", log)

    def test_two_steps_over_the_own_threshold_fail(self):
        for steps in ((2, 0, 0, 0), (1, 1, -2, 0), (0, 0, 0, -2)):
            rc, case, log = self.one(self.change(8, *steps))
            self.assertEqual((rc, case["status"], case["reason"]), (1, "FAIL", "over-threshold"), log)
            self.assertAlmostEqual(case["flipWithoutOneStep"], 1 / 255)
        rc, case, log = self.one(self.change(2, 2, 0, 0, 0))  # below the threshold, as on every adapter
        self.assertEqual((rc, case["status"]), (0, "PASS"), log)

    def test_one_step_hides_no_larger_difference(self):
        test = bytearray(self.change(16, 0, 1, 0, 0))
        test[0:4] = bytes([140, 101, 100, 255])
        rc, case, log = self.one(bytes(test))
        self.assertEqual((rc, case["reason"], case["oneStepShare"]), (1, "over-threshold", 15 / 16), log)
        self.assertAlmostEqual(case["flipWithoutOneStep"], 40 / 255 / 16)

    def test_another_adapter_does_not_ignore_a_step(self):
        rc, case, log = self.one(self.change(16, 1, 0, 0, 0), identity=None)
        self.assertEqual((rc, case["status"]), (1, "FAIL"), log)
        self.assertNotIn("flipWithoutOneStep", case)
        self.assertNotIn("one-step", log)

    def test_a_failure_that_is_no_difference_stays(self):
        rc, case, log = self.one(self.REF, exits={"a.vulkan": 4})
        self.assertEqual((rc, case["status"]), (1, "FAIL"), log)
        self.assertIn("headless exited 4", case["detail"])

    def test_the_helper_leaves_no_case_and_no_old_file(self):
        self.one(self.change(16, 1, 0, 0, 0))
        out = self.tmp / "out"
        (out / "a.vulkan.withoutOneStep.diff.png").write_bytes(b"old")
        self.assertTrue((out / "render" / "a.vulkan.withoutOneStep.png").is_file())
        rc, res, log = self.main([render_case("a.vulkan")], FilterFakeRun(), "--only", "a.vulkan")
        self.assertEqual((rc, self.names(res)), (0, ["a.vulkan"]), log)
        self.assertEqual([p.name for p in out.rglob("*withoutOneStep*")], [])

    def test_the_rule_and_a_wider_threshold_exclude_each_other(self):
        bad = [({"thresholdFlip": 0.004}, "'ignoreOneStep' and 'thresholdFlip' exclude each other"),
               ({"ignoreOneStep": False}, "'ignoreOneStep' must be true"), ({"ignoreOneStep": 1}, "'ignoreOneStep' must be true"),
               ({"thresholdReason": " "}, "thresholdReason"), ({"measuredFlip": None}, "measuredFlip"),
               ({"measuredFlip": 0.002}, "not over")]
        for change, message in bad:
            for identity in (None, self.LAVAPIPE):
                rc, _, log = self.one(self.REF, {**self.RULE, **change}, identity=identity)
                self.assertEqual(rc, 2, (change, log))
                self.assertIn(message, log)


class OverrideReferenceTest(FilterBase):
    """Plan F12 Task 11a-2: a rule with "ref" compares a case with another reference on the adapter of the rule."""

    BLACK, WHITE = bytes([0, 0, 0, 255]) * 16, bytes([255, 255, 255, 255]) * 16
    RULE = {"ref": "../ref/common.png", "refReason": "own filter", "measuredFlip": 0.02, "thresholdReason": "a cause"}

    def one(self, rule: dict, case: dict | None = None, **kw) -> tuple[int, dict, str]:
        """The case's own reference is black, the common one is white, and so is the render."""
        ref = self.golden_dir / "ref"
        ref.mkdir(exist_ok=True)
        (ref / "common.png").write_bytes(png_rgba(4, 4, self.WHITE))
        (self.golden_dir / "fx" / "ref.png").write_bytes(png_rgba(4, 4, self.BLACK))
        fake = PixelFakeRun(**{"pixels": {"a.vulkan": self.WHITE}, "identity": self.LAVAPIPE, **kw})
        rc, res, log = self.main([case or render_case("a.vulkan", thresholdFlip=0.01)], fake, "--adapter-overrides",
                                 self.overrides({"fx:a.vulkan": rule}))
        return rc, (res["cases"] or [{}])[0], log

    def test_the_reference_of_the_rule_is_used_on_its_adapter_only(self):
        rc, case, log = self.one(self.RULE)
        self.assertEqual((rc, case["status"], case["flipMean"], case["thresholdFlip"]), (0, "PASS", 0.0, 0.01), log)
        self.assertEqual((Path(case["ref"]).name, case["refReason"]), ("common.png", "own filter"))
        self.assertIn("run_golden: case 'a.vulkan': compared with ../ref/common.png instead of ref.png: own filter", log)
        rc, case, log = self.one(self.RULE, identity=None)
        self.assertEqual((rc, case["status"], Path(case["ref"]).name), (1, "FAIL", "ref.png"), log)
        self.assertNotIn("refReason", case)
        self.assertNotIn("compared with", log)

    def test_the_reference_alone_changes_no_threshold_and_ignores_no_step(self):
        for test in (bytes([252, 255, 255, 255]) * 16, bytes([254, 255, 255, 255]) * 16):
            rc, case, log = self.one(self.RULE, render_case("a.vulkan", thresholdFlip=0.002), pixels={"a.vulkan": test})
            self.assertEqual((rc, case["status"], case["reason"], case["thresholdFlip"]), (1, "FAIL", "over-threshold", 0.002), log)
            self.assertNotIn("flipWithoutOneStep", case)

    def test_the_reference_goes_together_with_the_other_rules(self):
        step = {"a.vulkan": bytes([254, 255, 255, 255]) * 16}
        own = render_case("a.vulkan", thresholdFlip=0.002)
        rc, case, log = self.one({**self.RULE, "ignoreOneStep": True}, own, pixels=step)
        self.assertEqual((rc, case["status"], case["flipWithoutOneStep"], case["oneStepShare"]), (0, "PASS", 0.0, 1.0), log)
        rc, case, log = self.one({**self.RULE, "thresholdFlip": 0.004, "measuredFlip": 0.0039}, own, pixels=step)
        self.assertEqual((rc, case["status"], case["thresholdFlip"]), (0, "PASS", 0.004), log)

    def test_a_reference_without_a_reason_or_a_file_is_an_error(self):
        bad = [({"refReason": None}, "'ref' needs a 'refReason'"), ({"refReason": " "}, "'ref' needs a 'refReason'"),
               ({"ref": None}, "'refReason' needs a 'ref'"), ({"ref": 1}, "'ref' must be a string"),
               ({"ref": "../ref/nope.png"}, "'../ref/nope.png' does not exist"), ({"ref": "../ref"}, "'../ref' does not exist"),
               ({"ref": "ref.png"}, "'ref.png' is the case's own reference"), ({"thresholdReason": None}, "thresholdReason"),
               ({"measuredFlip": None}, "measuredFlip"), ({"measuredFlip": 0.01}, "not over")]
        for change, message in bad:
            rule = {k: v for k, v in {**self.RULE, **change}.items() if v is not None}
            for identity in (None, self.LAVAPIPE):  # the file is checked on every adapter
                rc, _, log = self.one(rule, identity=identity)
                self.assertEqual(rc, 2, (change, log))
                self.assertIn(message, log)
        no_ref = {k: v for k, v in render_case("a.vulkan", hashOnly=True).items()
                  if k not in ("ref", "thresholdFlip", "thresholdReason")}
        rc, _, log = self.one(self.RULE, no_ref)
        self.assertEqual(rc, 2, log)
        self.assertIn("the case has no reference", log)


class OverrideCvarsTest(FilterBase):
    """Plan F12 Task 12: a rule with "cvars" renders a case with these settings on the adapter of the rule and compares it with
    a reference that was rendered with them."""

    WHITE, STEP = bytes([255, 255, 255, 255]) * 16, bytes([254, 255, 255, 255]) * 16
    RULE = {"cvars": ["r.X=1", "r.Y=a"], "cvarsReason": "the filter is the driver's", "ref": "../ref/x1.png",
            "refReason": "rendered with r.X=1", "measuredFlip": 0.02, "thresholdReason": "a cause"}

    def one(self, rule: dict, **kw) -> tuple[int, dict, str]:
        ref = self.golden_dir / "ref"
        ref.mkdir(exist_ok=True)
        (ref / "x1.png").write_bytes(png_rgba(4, 4, self.WHITE))
        (self.golden_dir / "fx" / "ref.png").write_bytes(png_rgba(4, 4, bytes([0, 0, 0, 255]) * 16))
        self.fake = PixelFakeRun(**{"pixels": {"a.vulkan": self.WHITE}, "identity": self.LAVAPIPE, **kw})
        case = render_case("a.vulkan", thresholdFlip=0.002, cvars=["r.X=16"])
        rc, res, log = self.main([case], self.fake, "--adapter-overrides", self.overrides({"fx:a.vulkan": rule}))
        return rc, (res["cases"] or [{}])[0], log

    def rendered_with(self) -> list[str]:
        cmd = self.fake.headless_calls[-1]
        return [cmd[i + 1] for i, word in enumerate(cmd) if word == "--cvar"]

    def test_the_settings_are_used_on_the_adapter_of_the_rule_only(self):
        rc, case, log = self.one(self.RULE)
        self.assertEqual((rc, case["status"], case["thresholdFlip"]), (0, "PASS", 0.002), log)
        self.assertEqual(self.rendered_with(), ["r.X=16", "r.X=1", "r.Y=a"])  # the last value of a cvar wins
        self.assertEqual((case["adapterCvars"], case["cvarsReason"]), (["r.X=1", "r.Y=a"], "the filter is the driver's"))
        self.assertIn("run_golden: case 'a.vulkan': rendered with r.X=1 r.Y=a: the filter is the driver's", log)
        rc, case, log = self.one(self.RULE, identity=None)
        self.assertEqual((rc, case["status"], self.rendered_with()), (1, "FAIL", ["r.X=16"]), log)
        self.assertNotIn("adapterCvars", case)
        self.assertNotIn("rendered with", log)

    def test_the_threshold_stays_and_one_step_counts_without_its_own_rule(self):
        rc, case, log = self.one(self.RULE, pixels={"a.vulkan": self.STEP})
        self.assertEqual((rc, case["status"], case["reason"]), (1, "FAIL", "over-threshold"), log)
        rc, case, log = self.one({**self.RULE, "ignoreOneStep": True}, pixels={"a.vulkan": self.STEP})
        self.assertEqual((rc, case["status"], case["flipWithoutOneStep"]), (0, "PASS", 0.0), log)

    def test_settings_without_a_reason_or_a_reference_are_an_error(self):
        bad = [({"cvarsReason": None}, "'cvars' needs a 'cvarsReason'"), ({"cvarsReason": " "}, "'cvars' needs a 'cvarsReason'"),
               ({"cvars": None}, "'cvarsReason' needs 'cvars'"),
               ({"ref": None, "refReason": None, "ignoreOneStep": True}, "'cvars' needs a 'ref'")]
        bad += [({"cvars": v}, "'cvars' must be a list of '<name>=<value>'") for v in ([], "r.X=1", ["r.X"], [1], ["=1"], ["r.X="])]
        for change, message in bad:
            rule = {k: v for k, v in {**self.RULE, **change}.items() if v is not None}
            for identity in (None, self.LAVAPIPE):  # checked on every adapter
                rc, _, log = self.one(rule, identity=identity)
                self.assertEqual(rc, 2, (change, log))
                self.assertIn(message, log)


class AnimationCaseKeysTest(unittest.TestCase):
    """plan F4 Task 1: "time", "animations", "d3d11FeatureLevel", "set" (validated; passed to headless)."""

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-rg-"))

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def argv(self, **kw) -> list[str]:
        c = render_case(**kw)
        rg.load_manifest(write_cases(self.tmp, [c]))
        return rg.headless_command(Path("headless"), c, Path("o.png"))

    def test_time(self):
        cmd = self.argv(time=0.5)
        self.assertEqual(cmd[cmd.index("--time") + 1], "0.5")
        cmd = self.argv(time=2)
        self.assertEqual(cmd[cmd.index("--time") + 1], "2")
        self.assertNotIn("--time", self.argv())
        for bad in ("0.5", True, None, float("nan"), float("inf")):
            with self.assertRaisesRegex(rg.DriverError, "'time' must be a finite number"):
                rg.load_manifest(write_cases(self.tmp, [render_case(time=bad)]))

    def test_animations(self):
        for word in ("default", "all", "none"):
            cmd = self.argv(animations=word)
            self.assertEqual(cmd[cmd.index("--animations") + 1], word)
        cmd = self.argv(animations=[0, 2, 5])
        self.assertEqual(cmd[cmd.index("--animations") + 1], "0,2,5")
        self.assertNotIn("--animations", self.argv())
        for bad in ("some", [], [-1], [0.5], [True], 3, None):
            with self.assertRaisesRegex(rg.DriverError, "'animations'"):
                rg.load_manifest(write_cases(self.tmp, [render_case(animations=bad)]))

    def test_d3d11_feature_level(self):
        for fl in ("10_0", "10_1", "11_0", "11_1"):
            cmd = self.argv(backend="d3d11", d3d11FeatureLevel=fl)
            self.assertEqual(cmd[cmd.index("--d3d11-feature-level") + 1], fl)
        self.assertNotIn("--d3d11-feature-level", self.argv(backend="d3d11"))
        for bad in ("9_3", "10", 10, None):
            with self.assertRaisesRegex(rg.DriverError, "'d3d11FeatureLevel'"):
                rg.load_manifest(write_cases(self.tmp, [render_case(backend="d3d11", d3d11FeatureLevel=bad)]))
        with self.assertRaisesRegex(rg.DriverError, "'d3d11FeatureLevel' needs backend d3d11"):
            rg.load_manifest(write_cases(self.tmp, [render_case(backend="vulkan", d3d11FeatureLevel="10_0")]))

    def test_gltf_camera(self):
        # Task 5 review: headless --gltf-camera <index> (Renderer::sceneCamera) from a case, so a golden case can probe
        # the render through an asset's own camera.
        cmd = self.argv(gltfCamera=1)
        self.assertEqual(cmd[cmd.index("--gltf-camera") + 1], "1")
        cmd = self.argv(gltfCamera=0)
        self.assertEqual(cmd[cmd.index("--gltf-camera") + 1], "0")
        self.assertNotIn("--gltf-camera", self.argv())
        for bad in (-1, 0.5, "1", True, None):
            with self.assertRaisesRegex(rg.DriverError, "'gltfCamera' must be an integer >= 0"):
                rg.load_manifest(write_cases(self.tmp, [render_case(gltfCamera=bad)]))

    def test_layers(self):
        # plan F4 Task 7: "layers" = headless --layer <spec>, one per entry, bottom first; exclusive with "animations".
        cmd = self.argv(layers=["anim=Walk,time=0.4", "anim=Survey,time=1.0,root=b_Spine01_02"])
        at = [i for i, a in enumerate(cmd) if a == "--layer"]
        self.assertEqual([cmd[i + 1] for i in at], ["anim=Walk,time=0.4", "anim=Survey,time=1.0,root=b_Spine01_02"])
        self.assertNotIn("--layer", self.argv())
        for bad in ([], "anim=0", [""], [1], [None], None):
            with self.assertRaisesRegex(rg.DriverError, "'layers' must be a non-empty list"):
                rg.load_manifest(write_cases(self.tmp, [render_case(layers=bad)]))
        with self.assertRaisesRegex(rg.DriverError, "'layers' and 'animations' are exclusive"):
            rg.load_manifest(write_cases(self.tmp, [render_case(layers=["anim=0"], animations="all")]))

    def test_variant(self):
        # plan F6 Task 1: "variant" = headless --variant <name|index> (the option itself arrives in F6 Task 8)
        cmd = self.argv(variant="Carmine Candy")
        self.assertEqual(cmd[cmd.index("--variant") + 1], "Carmine Candy")
        cmd = self.argv(variant="0")
        self.assertEqual(cmd[cmd.index("--variant") + 1], "0")
        self.assertNotIn("--variant", self.argv())
        for bad in (0, 1.5, True, None, ["midnight"], ""):
            with self.assertRaisesRegex(rg.DriverError, "'variant' must be a non-empty string"):
                rg.load_manifest(write_cases(self.tmp, [render_case(variant=bad)]))
        with self.assertRaisesRegex(rg.DriverError, "render-case key"):
            rg.load_manifest(write_cases(self.tmp, [render_case("a"), render_case("b"),
                                                    {"name": "c", "test": "a", "compareWith": "b", "thresholdFlip": 0.1,
                                                     "thresholdReason": "x", "variant": "v"}]))

    def test_set_is_not_a_headless_argument(self):
        cmd = self.argv(set="anim")
        self.assertNotIn("anim", cmd)

    def test_f03_core_subset_cases_carry_the_set(self):
        # gen_core_subset.py --cases writes "set": "core-subset" on the 172 subset cases; the F3 Task 5 cases and the
        # lights cases have no set, so the core-subset cap is 17
        m = rg.load_manifest(REPO / "tests" / "golden" / "f03" / "cases.json")
        sets = {}
        for c in m["cases"]:
            sets.setdefault(c.get("set"), []).append(c)
        self.assertEqual(len(sets["core-subset"]), 172)
        self.assertEqual(len(sets[None]), 20)
        self.assertTrue(all(c["name"].count(".") == 1 or c["name"].startswith("lights.") for c in sets[None]))
        caps = {s: (n, cap) for s, n, cap, ok in rg.expected_fail_caps(m["cases"])}
        self.assertEqual(caps["core-subset"], (6, 17))


class ScenePathTest(unittest.TestCase):
    def test_file_scene_is_repo_relative_builtin_unchanged(self):
        self.assertEqual(rg.scene_arg({"scene": "builtin:triangle"}), "builtin:triangle")
        self.assertEqual(rg.scene_arg({"scene": "tests/assets/x y.glb"}), str(REPO / "tests" / "assets" / "x y.glb"))


class F03ReferenceCasesTest(unittest.TestCase):
    """tests/golden/f03/cases.json, the plan F3 Task 5 reference-mode cases (spec K-B)."""

    ASSETS = ["DamagedHelmet", "MetalRoughSpheres", "NormalTangentTest", "AlphaBlendModeTest", "TextureCoordinateTest"]

    @classmethod
    def setUpClass(cls):
        cls.path = REPO / "tests" / "golden" / "f03" / "cases.json"
        cls.manifest = rg.load_manifest(cls.path)
        cls.cases = {c["name"]: c for c in cls.manifest["cases"]}
        cls.settings = json.loads((REPO / "tests" / "golden" / "ref" / "sample-viewer" / "settings.json").read_text(
            encoding="utf-8"))

    def test_five_assets_on_vulkan_and_d3d11_at_512_in_reference_mode(self):
        for asset in self.ASSETS:
            for backend in ("vulkan", "d3d11"):
                c = self.cases.get(f"{asset}.{backend}")
                self.assertIsNotNone(c, f"{asset}.{backend}")
                self.assertEqual(c["backend"], backend)
                self.assertEqual((c["width"], c["height"]), (512, 512))
                self.assertIn("r.ReferenceMode=1", c.get("cvars", []))
                self.assertEqual(c.get("pngChannels"), 3)  # the references are RGB (refgen, canvas alpha: false)
                self.assertEqual(c["ref"], f"../ref/sample-viewer/{asset}.png")

    def test_scene_is_the_file_refgen_rendered(self):
        models = {m["name"]: m for m in self.settings["models"]}
        for asset in self.ASSETS:
            m = models[asset]
            for backend in ("vulkan", "d3d11"):
                c = self.cases[f"{asset}.{backend}"]
                self.assertEqual(c["scene"], f"tests/assets/glTF-Sample-Assets/Models/{asset}/{m['variant']}/{m['file']}")

    def test_thresholds_at_most_0_05_unless_reasoned_never_above_0_10(self):
        for c in self.cases.values():
            if c["name"].split(".")[0] not in self.ASSETS:
                continue
            thr = c.get("thresholdFlip", 0.05)
            self.assertLessEqual(thr, 0.10, c["name"])
            self.assertTrue(c.get("thresholdReason", "").strip(), c["name"])

    def test_references_are_the_committed_pngs(self):
        import hashlib
        models = {m["name"]: m for m in self.settings["models"]}
        for asset in self.ASSETS:
            png = REPO / "tests" / "golden" / "ref" / "sample-viewer" / f"{asset}.png"
            self.assertEqual(hashlib.sha256(png.read_bytes()).hexdigest(), models[asset]["pngSha256"], asset)


class LightsTest(unittest.TestCase):
    """Plan F3 Task 7: ratio probes, manifest "include" (tests/golden/f03/lights_cases.json runs under --phase f03)."""

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-rg-"))

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def test_darker_than_ratio_probe(self):
        # (0, 0) = (0, 0, 200) sum 200; (3, 3) = (30, 30, 200) sum 260: 200 <= 0.8 * 260 = 208, not <= 0.7 * 260
        px = bytearray()
        for y in range(4):
            for x in range(4):
                px += bytes((10 * x, 10 * y, 200, 255))
        res = rg.check_probes(4, 4, bytes(px), [
            {"x": 0, "y": 0, "darkerThan": {"x": 3, "y": 3}, "ratio": 0.8},
            {"x": 0, "y": 0, "darkerThan": {"x": 3, "y": 3}, "ratio": 0.7}])
        self.assertEqual([r["pass"] for r in res], [True, False])

    def test_ratio_probe_schema(self):
        rg.load_manifest(write_cases(self.tmp, [render_case(probes=[
            {"x": 1, "y": 2, "darkerThan": {"x": 3, "y": 3}, "ratio": 0.6}])]))
        for bad in (0.0, 1.5, "x"):
            with self.assertRaisesRegex(rg.DriverError, "ratio"):
                rg.load_manifest(write_cases(self.tmp, [render_case(probes=[
                    {"x": 1, "y": 2, "darkerThan": {"x": 3, "y": 3}, "ratio": bad}])]))

    def test_include_merges_cases_with_refs_relative_to_the_included_file(self):
        sub = self.tmp / "more"
        sub.mkdir()
        (sub / "extra.json").write_text(json.dumps({"phase": "fx", "cases": [render_case("b", ref="r/b.png")]}),
                                        encoding="utf-8")
        p = self.tmp / "cases.json"
        p.write_text(json.dumps({"phase": "fx", "include": ["more/extra.json"], "cases": [render_case("a")]}),
                     encoding="utf-8")
        m = rg.load_manifest(p)
        self.assertEqual([c["name"] for c in m["cases"]], ["a", "b"])
        self.assertEqual((p.parent / m["cases"][1]["ref"]).resolve(), (sub / "r" / "b.png").resolve())
        # duplicate names across files are refused
        (sub / "extra.json").write_text(json.dumps({"phase": "fx", "cases": [render_case("a")]}), encoding="utf-8")
        with self.assertRaisesRegex(rg.DriverError, "duplicate case name"):
            rg.load_manifest(p)
        # a missing include is an error
        p.write_text(json.dumps({"phase": "fx", "include": ["nope.json"], "cases": []}), encoding="utf-8")
        with self.assertRaisesRegex(rg.DriverError, "nope.json"):
            rg.load_manifest(p)

    def test_f03_includes_the_lights_cases(self):
        m = rg.load_manifest(REPO / "tests" / "golden" / "f03" / "cases.json")
        names = {c["name"] for c in m["cases"]}
        for b in ("vulkan", "d3d11"):
            self.assertIn(f"lights.LightsPunctualLamp.punctual.{b}", names)
            self.assertIn(f"lights.DirectionalLight.punctual.{b}", names)
            for kind in ("directional", "spot", "point"):
                self.assertIn(f"lights.{kind}.shadow.{b}", names)
        for c in m["cases"]:
            if c["name"].startswith("lights.") and ".punctual." in c["name"]:
                self.assertIn("r.ReferenceMode=1", c["cvars"])
                self.assertIn("r.ReferenceMode.Punctual=1", c["cvars"])
                self.assertTrue(c["ref"].startswith("../ref/sample-viewer-punctual/"), c["ref"])
            if ".shadow." in c["name"] and "compareWith" not in c:
                ratio = [p for p in c["probes"] if "ratio" in p]
                self.assertTrue(ratio and all(p["ratio"] <= 0.6 for p in ratio), c["name"])  # >= 40 % darker


class PbrModelTest(unittest.TestCase):
    def test_unlit_colours_are_tonemap_identities(self):
        for c in model.UNLIT_COLORS:
            self.assertEqual(min(c), 0.0)
            self.assertLess(max(c), 0.76)
            self.assertEqual(model.pbr_neutral(list(c)), tuple(c))

    def test_sun_reflection_at_both_dielectric_centres(self):
        for row in (0, model.GRID_ROWS - 1):
            self.assertLess(model.angle_to_sun_deg(model.centre_reflection(0, row)), model.SUN_RADIUS_DEG - 4.0)

    def test_sun_is_off_every_axis(self):
        for a in range(3):
            self.assertGreater(abs(model.SUN_DIR[a]), 0.03)

    def test_background_is_asymmetric(self):
        p = {q["name"]: tuple(q["rgba"]) for q in model.probes(256, 256) if q["kind"] == "background"}
        self.assertNotEqual(p["background top-left"], p["background top-right"])      # X mirror
        self.assertNotEqual(p["background top-left"], p["background bottom-left"])    # Y flip


class ViewerLoadsRunGoldenTest(unittest.TestCase):
    def test_run_viewer_loads_in_its_own_process(self):
        # run_viewer.py loads run_golden.py by path. A dataclass there needs its module in sys.modules; in this process
        # another test has already put it there.
        proc = subprocess.run([sys.executable, str(REPO / "tests" / "viewer" / "run_viewer.py"), "--help"],
                              capture_output=True, text=True, encoding="utf-8", errors="replace")
        self.assertEqual(proc.returncode, 0, proc.stderr)


if __name__ == "__main__":
    unittest.main()
