"""Tests for scripts/upscaler_check.py (plan F9 Task 9). A fake headless writes small images and the lines that the renderer logs
for r.Upscaler.Mode; a fake golden takes the mean difference of two images for their FLIP value. No GPU and no SDK.

Run: python -m unittest tests/unit/scripts/test_upscaler_check.py
"""
from __future__ import annotations

import contextlib
import io
import json
import struct
import subprocess
import sys
import tempfile
import types
import unittest
import zlib
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "scripts"))
import run_golden as rg  # noqa: E402
import upscaler_check as uc  # noqa: E402

W, H = 8, 8
USED = "[info] r.Upscaler.Mode: FSR 3.1.6 is used\n"
OFF = "the AMD FSR SDK 2.4 has no D3D11 backend"


def png(value: int, w: int = W, h: int = H, holes: int = 0) -> bytes:
    """A grey RGB image; the first `holes` pixels are black."""
    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    px = bytes(3 * holes) + bytes([value]) * (3 * (w * h - holes))
    raw = b"".join(b"\0" + px[y * w * 3:(y + 1) * w * 3] for y in range(h))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def levels(quarters: list[int]) -> bytes:
    """A grey image of four pairs of columns, each with its own level."""
    rows = b"".join(bytes([0]) + b"".join(bytes([v]) * (3 * W // 4) for v in quarters) for _ in range(H))
    good = png(0)
    start, end = good.index(b"IDAT") - 4, good.index(b"IEND") - 4
    body = zlib.compress(rows)
    return good[:start] + struct.pack(">I", len(body)) + b"IDAT" + body + struct.pack(">I", zlib.crc32(b"IDAT" + body)) + good[end:]


def cvars(cmd: list[str]) -> dict[str, str]:
    """What the renderer ends with: the last value of a cvar wins."""
    return dict(cmd[i + 1].split("=", 1) for i, a in enumerate(cmd) if a == "--cvar")


def option(cmd: list[str], name: str) -> str | None:
    return cmd[cmd.index(name) + 1] if name in cmd else None


class Fake:
    """Stands in for subprocess.run. `up`, `base`, `ref`: the image of each kind of render, or a list that is used up call by
    call; `log`, `exit`: of the renders with an upscaler; `exits`: of the other kinds; everything else (the report) runs."""

    def __init__(self, up=png(110), base=png(120), ref=png(100), log=USED, code=0, exits=None):
        self.images = {"up": up, "base": base, "ref": ref}
        self.log, self.code, self.exits = log, code, exits or {}
        self.calls: list[tuple[str, list[str]]] = []
        self._run = subprocess.run

    def of(self, kind: str) -> list[list[str]]:
        return [cmd for k, cmd in self.calls if k == kind]

    def __call__(self, cmd, **kw):
        if cmd[0] == "headless":
            cv = cvars(cmd)
            kind = "up" if cv["r.Upscaler.Mode"] != "None" else "ref" if cv["r.ScreenPercentage"] == "200" else "base"
            image = self.images[kind]
            if isinstance(image, list):
                image = image.pop(0)
            if image is not None:
                Path(option(cmd, "--out")).write_bytes(image)
            self.calls.append((kind, cmd))
            code = self.code if kind == "up" else self.exits.get(kind, 0)
            log = self.log(cmd) if callable(self.log) else self.log
            return types.SimpleNamespace(returncode=code, stdout="", stderr=log if kind == "up" else "")
        if cmd[0] == "golden":
            manifest = json.loads(Path(option(cmd, "--manifest")).read_text(encoding="utf-8"))
            cases = []
            for c in manifest["cases"]:
                (wa, ha, a), (wb, hb, b) = rg.read_rgba(Path(c["test"])), rg.read_rgba(Path(c["ref"]))
                r = {**c, "flipMean": None, "status": "FAIL", "detail": "", "psnr": None, "diff": None,
                     "reason": "missing-test" if not a else "missing-reference" if not b else "size-mismatch"}
                if a and b and (wa, ha) == (wb, hb):
                    r["flipMean"] = sum(abs(x - y) for x, y in zip(a, b)) / 255 / (wa * ha * 3)
                    ok = r["flipMean"] <= c["thresholdFlip"]
                    r["status"], r["reason"] = ("PASS", "ok") if ok else ("FAIL", "over-threshold")
                cases.append(r)
            out = Path(option(cmd, "--out")) / "results.json"
            out.write_text(json.dumps({"phase": manifest["phase"], "cases": cases}), encoding="utf-8")
            return types.SimpleNamespace(returncode=int(any(c["status"] == "FAIL" for c in cases)), stdout="", stderr="")
        return self._run(cmd, **kw)


class UpscalerCheckTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="eng-uc-")
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        self.doc = {"width": W, "height": H, "frames": 64, "timeStep": 1 / 60, "cvars": ["r.Bloom.Quality=0"],
                    "scenes": {"box": {"scene": "tests/box.gltf", "qualities": ["Quality"]}},
                    "modes": {"FSR": {"backends": ["d3d12"], "reviewed": {}}}}

    def check(self, fake: Fake, *args: str) -> int:
        path = self.tmp / "cases.json"
        path.write_text(json.dumps(self.doc), encoding="utf-8")
        self.fake, out, err = fake, io.StringIO(), io.StringIO()
        argv = ["--build-dir", str(self.tmp), "--cases", str(path), "--out", str(self.tmp / "out"),
                *([] if "--mode" in args else ["--mode", "FSR"]), *args]
        with mock.patch.object(rg, "find_exe", lambda build, sub, name, config: Path(name)), \
                mock.patch("subprocess.run", fake), contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = uc.main(argv)
        self.text = out.getvalue() + err.getvalue()
        return code

    def results(self) -> dict[str, dict]:
        doc = json.loads((self.tmp / "out" / "results.json").read_text(encoding="utf-8"))
        return {c["name"]: c for c in doc["cases"]}

    # --- the renders ---------------------------------------------------------------------------------------------------------

    def test_a_good_image_passes_with_a_report(self):
        self.assertEqual(self.check(Fake()), 0, self.text)
        r = self.results()
        self.assertEqual({n: c["status"] for n, c in r.items()}, {"box.Quality.d3d12": "PASS", "box.Quality.d3d12.base": "PASS"})
        self.assertEqual(r["box.Quality.d3d12"]["provider"], "FSR 3.1.6")
        page = (self.tmp / "out" / "report.html").read_text(encoding="utf-8")
        self.assertIn("box.Quality.d3d12", page)
        self.assertIn("FSR 3.1.6", page)

    def test_the_three_kinds_of_render(self):
        self.doc["scenes"]["box"].update(gltfCamera=0, cvars=["r.Lighting.Punctual=0"])
        self.assertEqual(self.check(Fake()), 0, self.text)
        ref, base, up = (cvars(self.fake.of(k)[0]) for k in ("ref", "base", "up"))
        self.assertEqual((ref["r.ScreenPercentage"], ref["r.TAA.Enable"], ref["r.Upscaler.Mode"]), ("200", "0", "None"))
        self.assertEqual((base["r.ScreenPercentage"], base["r.TAA.Enable"], base["r.Upscaler.Mode"]), ("67", "1", "None"))
        self.assertEqual((up["r.Upscaler.Mode"], up["r.Upscaler.Quality"]), ("FSR", "Quality"))
        for _, cmd in self.fake.calls:  # the same frame of the same view, so that the images can be compared
            self.assertEqual((option(cmd, "--frames"), option(cmd, "--time-step")), ("64", repr(1 / 60)))
            self.assertEqual((option(cmd, "--gltf-camera"), option(cmd, "--backend")), ("0", "d3d12"))
            self.assertEqual((cvars(cmd)["r.Bloom.Quality"], cvars(cmd)["r.Lighting.Punctual"]), ("0", "0"))
            self.assertNotIn("--no-validation", cmd)

    def test_the_shaders_of_an_sdk_are_not_instrumented(self):  # plan F9, Global Constraints: the debug layer stays on
        self.doc["modes"]["FSR"]["backends"] = ["d3d12", "vulkan"]
        self.assertEqual(self.check(Fake()), 0, self.text)
        self.assertEqual({(kind, option(cmd, "--backend")) for kind, cmd in self.fake.calls if "--no-gpu-validation" in cmd},
                         {("up", "d3d12")})

    def test_the_base_has_the_ratio_of_the_quality(self):
        self.doc["scenes"]["box"]["qualities"] = list(uc.RATIOS)
        self.assertEqual(self.check(Fake()), 0, self.text)
        self.assertEqual([cvars(c)["r.ScreenPercentage"] for c in self.fake.of("base")], ["33", "50", "59", "67", "77", "100"])
        self.assertEqual(len(self.fake.of("ref")), 1)  # one for all qualities

    # --- the rules for the image ---------------------------------------------------------------------------------------------

    def test_over_the_limit_is_1(self):
        self.assertEqual(self.check(Fake(up=png(150), base=png(250))), 1)  # 0.196, over the cap of 0.15
        self.assertEqual(self.results()["box.Quality.d3d12"]["reason"], "over-threshold")

    def test_the_limit_is_one_and_a_half_times_the_reviewed_value(self):
        for reviewed, limit, code in ((0.03, 0.045, 0), (0.02, 0.03, 1), (0.14, 0.15, 0)):  # the image has 0.039
            with self.subTest(reviewed=reviewed):
                self.doc["modes"]["FSR"]["reviewed"] = {"box.Quality": reviewed}
                self.assertEqual(self.check(Fake()), code, self.text)
                self.assertAlmostEqual(self.results()["box.Quality.d3d12"]["thresholdFlip"], limit)

    def test_without_a_reviewed_value_the_cap_counts_and_the_run_says_so(self):
        self.assertEqual(self.check(Fake()), 0)
        self.assertEqual(self.results()["box.Quality.d3d12"]["thresholdFlip"], 0.15)
        self.assertIn("no reviewed value", self.text)

    def test_worse_than_the_base_is_1(self):
        self.assertEqual(self.check(Fake(up=png(110), base=png(109))), 1)  # 10 > 1.1 * 9
        self.assertEqual(self.results()["box.Quality.d3d12"]["reason"], "worse-than-base")
        self.assertEqual(self.check(Fake(up=png(111), base=png(110))), 0, self.text)  # 11 = 1.1 * 10

    def test_a_difference_of_one_level_is_not_worse_than_the_base(self):
        # FSR loses a part of a level in smooth areas; FLIP adds that up over the whole image.
        some = [100, 100, 100, 104]  # the base: a quarter of the pixels is wrong by 4 levels, 1.0 on average
        up = [99, 99, 99, 103]   # by 1 everywhere, by 3 where the base is wrong by 4: 1.5 on average
        self.assertEqual(self.check(Fake(up=levels(up), base=levels(some))), 0, self.text)
        case = self.results()["box.Quality.d3d12"]
        self.assertIn("without the differences of one level", case["detail"])
        self.assertGreater(case["flipMean"], 1.1 * self.results()["box.Quality.d3d12.base"]["flipMean"])
        # Two levels everywhere can be seen in a smooth area, and an object worse than that of the base stays worse.
        for bad in ([98, 98, 98, 103], [99, 99, 99, 105]):
            with self.subTest(up=bad):
                self.assertEqual(self.check(Fake(up=levels(bad), base=levels(some))), 1, self.text)
                self.assertEqual(self.results()["box.Quality.d3d12"]["reason"], "worse-than-base")
        self.assertEqual(self.check(Fake(up=png(102), base=png(101))), 1)  # nothing is left of the base

    def test_one_level_counts_for_the_limit(self):
        self.doc["modes"]["FSR"]["reviewed"] = {"box.Quality": 0.001}
        self.assertEqual(self.check(Fake(up=png(101), base=png(120))), 1)  # 1 / 255 > 0.0015
        self.assertEqual(self.results()["box.Quality.d3d12"]["reason"], "over-threshold")

    def test_a_written_cause_lets_a_case_be_worse_than_the_base(self):
        self.doc["modes"]["FSR"]["worseThanBase"] = {"box.Quality": "the SDK is soft at 1.0x"}
        self.assertEqual(self.check(Fake(up=png(110), base=png(103))), 0, self.text)
        self.assertIn("the SDK is soft at 1.0x", self.results()["box.Quality.d3d12"]["detail"])
        self.assertEqual(self.check(Fake(up=png(150), base=png(103))), 1)  # the limit stays

    def test_a_black_image_is_1(self):
        self.assertEqual(self.check(Fake(up=png(0), ref=png(3), base=png(0))), 1)  # near a dark reference: the limits hold
        self.assertEqual(self.results()["box.Quality.d3d12"]["reason"], "black")

    def test_black_holes_are_1(self):  # a pixel that is not finite comes out black
        self.assertEqual(self.check(Fake(up=png(100, holes=1), base=png(120))), 1)
        case = self.results()["box.Quality.d3d12"]
        self.assertEqual(case["reason"], "black-pixels")
        self.assertIn("1 of 64", case["detail"])
        both = png(100, holes=1)  # black in the reference too
        self.assertEqual(self.check(Fake(up=both, ref=both)), 0, self.text)

    def test_an_image_of_another_size_is_1(self):
        self.assertEqual(self.check(Fake(up=png(100, 4, 4))), 1)
        self.assertEqual(self.results()["box.Quality.d3d12"]["reason"], "size-mismatch")

    # --- which upscaler ran --------------------------------------------------------------------------------------------------

    def test_an_unavailable_mode_is_2_with_the_reason(self):
        self.doc["scenes"]["ball"] = {"scene": "tests/ball.gltf", "qualities": ["Quality", "Performance"]}
        self.assertEqual(self.check(Fake(log=f"[warn] r.Upscaler.Mode: {OFF}\n")), 2)
        self.assertIn(OFF, self.text)
        self.assertEqual(len(self.fake.calls), 1)  # nothing else is rendered on that backend

    def test_an_unavailable_backend_does_not_hide_the_other(self):
        self.doc["modes"]["FSR"]["backends"] = ["vulkan", "d3d12"]
        fake = Fake(log=lambda cmd: USED if option(cmd, "--backend") == "d3d12" else f"[warn] r.Upscaler.Mode: {OFF}\n")
        self.assertEqual(self.check(fake), 2)
        self.assertEqual(self.results()["box.Quality.d3d12"]["status"], "PASS")
        self.assertEqual(self.results()["box.Quality.vulkan"]["reason"], "unavailable")
        self.assertEqual(self.results()["box.Quality.vulkan"]["detail"], OFF)

    def test_an_upscaler_that_nobody_named_is_2(self):  # the image could be that of TAA
        for log in ("", "[info] r.Upscaler.Mode: XeSS 2.0.2 DP4a is used\n", "r.Upscaler.Mode: FSR 3.1.6 is used\n"):
            with self.subTest(log=log):
                self.assertEqual(self.check(Fake(log=log)), 2)
                self.assertIn("did not say that FSR was used", self.text)

    def test_an_upscaler_that_fails_later_is_1(self):  # the frames after that are those of TAA
        self.assertEqual(self.check(Fake(log=USED + "[warn] r.Upscaler.Mode: FSR failed: the dispatch: runtime error\n")), 1)
        case = self.results()["box.Quality.d3d12"]
        self.assertEqual((case["status"], case["reason"]), ("FAIL", "upscaler-failed"))
        self.assertIn("runtime error", case["detail"])

    # --- headless ------------------------------------------------------------------------------------------------------------

    def test_a_validation_error_is_1_in_every_render(self):
        self.assertEqual(self.check(Fake(code=4)), 1)
        self.assertIn("headless exited 4", self.results()["box.Quality.d3d12"]["detail"])
        for kind in ("ref", "base"):
            with self.subTest(kind=kind):
                self.assertEqual(self.check(Fake(exits={kind: 4})), 1)
                self.assertIn("headless exited 4", self.text)

    def test_a_refused_command_or_backend_is_2(self):
        for code in (2, 3):
            self.assertEqual(self.check(Fake(code=code, log="headless: unknown cvar\n")), 2)
            self.assertIn("headless: unknown cvar", self.text)

    def test_no_image_is_1(self):
        self.assertEqual(self.check(Fake(up=None)), 1)
        self.assertEqual(self.check(Fake(ref=None)), 1)
        self.assertEqual(self.check(Fake(base=None)), 1)

    def test_no_image_of_the_second_run_is_1(self):
        self.assertEqual(self.check(Fake(up=[png(110), None])), 1, self.text)
        r = self.results()["box.Quality.d3d12"]
        self.assertIn("headless wrote no PNG", r["detail"])
        self.assertIsNone(r["equalBytes"])

    def test_a_failed_reference_is_not_a_failure_of_the_upscaler(self):
        self.assertEqual(self.check(Fake(exits={"ref": 4})), 1)
        self.assertEqual(self.results()["box.Quality.d3d12"]["reason"], "headless")

    def test_old_outputs_do_not_count(self):
        self.assertEqual(self.check(Fake()), 0)
        self.assertEqual(self.check(Fake(up=None)), 1)

    # --- two runs ------------------------------------------------------------------------------------------------------------

    def test_equal_bytes_are_information_only(self):
        self.assertEqual(self.check(Fake()), 0)
        self.assertIs(self.results()["box.Quality.d3d12"]["equalBytes"], True)
        self.assertEqual(self.check(Fake(up=[png(110), png(111)])), 0, self.text)
        case = self.results()["box.Quality.d3d12"]
        self.assertIs(case["equalBytes"], False)
        self.assertIn("two runs differ", case["detail"])

    def test_one_run(self):  # each start of DLSS makes NVIDIA's driver contact NVIDIA
        self.assertEqual(self.check(Fake(), "--no-repeat"), 0)
        self.assertEqual(len(self.fake.of("up")), 1)
        self.assertIsNone(self.results()["box.Quality.d3d12"]["equalBytes"])

    # --- the command line and the cases --------------------------------------------------------------------------------------

    def test_the_backend_option(self):
        self.doc["modes"]["FSR"]["backends"] = ["vulkan", "d3d12"]
        self.assertEqual(self.check(Fake(), "--backend", "d3d12"), 0)
        self.assertEqual({option(c, "--backend") for _, c in self.fake.calls}, {"d3d12"})
        self.assertEqual(self.check(Fake(), "--backend", "d3d11"), 2)
        self.assertIn("no cases of FSR on d3d11", self.text)
        self.assertEqual(self.fake.calls, [])

    def test_a_mode_without_cases_is_2(self):
        self.assertEqual(self.check(Fake(), "--mode", "DLSS"), 2)
        self.assertIn("no cases of DLSS", self.text)

    def test_bad_cases_are_2(self):
        good = json.dumps(self.doc)
        for change in (lambda d: d["scenes"]["box"].update(qualities=["Best"]), lambda d: d["scenes"]["box"].pop("scene"),
                       lambda d: d["scenes"]["box"].update(gltfcamera=0), lambda d: d["modes"].update(FSR1={"backends": ["d3d12"]}),
                       lambda d: d["modes"]["FSR"].update(backends=["metal"]), lambda d: d.pop("frames"),
                       lambda d: d["modes"]["FSR"].update(reviewed={"box.Best": 0.1}),
                       lambda d: d["modes"]["FSR"].update(reviewed={"box.Quality": 0}),
                       lambda d: d["modes"]["FSR"].update(worseThanBase={"box.Best": "soft"}),
                       lambda d: d["modes"]["FSR"].update(worseThanBase={"box.Quality": ""})):
            self.doc = json.loads(good)
            change(self.doc)
            with self.subTest(doc=self.doc):
                self.assertEqual(self.check(Fake()), 2)
                self.assertEqual(self.fake.calls, [])

    def test_the_committed_cases(self):
        doc = uc.load_cases(uc.CASES)
        for name, s in doc["scenes"].items():
            self.assertLessEqual({"Quality", "Performance"}, set(s["qualities"]), name)
        extra = [n for n, s in doc["scenes"].items() if {"Native", "UltraPerformance"} <= set(s["qualities"])]
        self.assertEqual(len(extra), 1)
        self.assertIn("r.Bloom.Quality=0", doc["cvars"])
        # The status table of the plan: FSR and XeSS have no D3D11 path here.
        self.assertEqual({m: sorted(d["backends"]) for m, d in doc["modes"].items()},
                         {"FSR": ["d3d12", "vulkan"], "DLSS": ["d3d11", "d3d12", "vulkan"], "XeSS": ["d3d12", "vulkan"]})
        self.assertEqual(set(doc["scenes"]), {"DamagedHelmet", "Sponza", "reference", "AlphaBlendModeTest", "fox-x10", "camera-path"})
        tracked = [s["scene"] for s in doc["scenes"].values() if "glTF-Sample-Assets" not in s["scene"]]
        self.assertTrue(all((REPO / t).is_file() for t in tracked), tracked)


if __name__ == "__main__":
    unittest.main()
