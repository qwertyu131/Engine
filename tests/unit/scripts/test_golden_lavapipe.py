"""Tests for scripts/ci/golden_lavapipe.py (plan F12 Task 8): which cases a job runs, when it fails, and the annotations that
carry the results out of GitHub Actions without a login.

Run: python -m unittest tests/unit/scripts/test_golden_lavapipe.py
"""
from __future__ import annotations

import base64
import contextlib
import importlib.util
import io
import json
import re
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("golden_lavapipe", REPO / "scripts" / "ci" / "golden_lavapipe.py")
gl = importlib.util.module_from_spec(spec)
sys.modules["golden_lavapipe"] = gl
spec.loader.exec_module(gl)
RULES = json.loads((REPO / "tests" / "golden" / "f12" / "lavapipe.json").read_text(encoding="utf-8"))


def gray_pixels(png: bytes) -> tuple[int, int, bytes]:
    """The pixels of a gray PNG of run_golden.encode_png()."""
    w, h = struct.unpack(">II", png[16:24])
    raw = zlib.decompress(png[41:41 + struct.unpack(">I", png[33:37])[0]])
    return w, h, b"".join(raw[y * (w + 1) + 1:(y + 1) * (w + 1)] for y in range(h))


class SelectionTest(unittest.TestCase):
    def test_the_smoke_set_has_12_vulkan_cases_with_a_reference(self):
        plan = gl.smoke_plan(RULES)
        self.assertEqual(sum(len(names) for names in plan.values()), 12)
        for phase, names in plan.items():
            by_name = {c["name"]: c for c in gl.backend_cases(phase, "vulkan")}
            for name in names:
                self.assertIn("ref", by_name[name])

    def test_parts_cover_a_phase_once(self):
        everything = [c["name"] for c in gl.backend_cases("f03", "vulkan")]
        parts = [gl.phase_part("f03", f"{k}/3") for k in (1, 2, 3)]
        self.assertEqual(sorted(sum(parts, [])), sorted(everything))
        self.assertEqual(gl.phase_part("f03", "1/1"), everything)
        for phase in ("f06", "f08", "f16"):  # a case and the case its rule needs are in the same part
            cases = {c["name"]: c for c in gl.backend_cases(phase, "vulkan")}
            parts = [gl.phase_part(phase, f"{k}/2") for k in (1, 2)]
            self.assertEqual(sorted(sum(parts, [])), sorted(cases))
            for part in parts:
                for name in part:
                    self.assertLessEqual(gl.needs(cases[name]), set(part))
        for bad in ("0/2", "3/2", "x", "1/0"):
            with self.assertRaises(ValueError):
                gl.phase_part("f03", bad)


class RulesTest(unittest.TestCase):
    """Plan F12, "Task 8 accepted": no wider threshold for rounding."""

    def test_only_proven_larger_differences_have_a_wider_threshold(self):
        wider = {k: o for k, o in RULES["overrides"].items() if "thresholdFlip" in o}
        ignored = {k: o for k, o in RULES["overrides"].items() if o.get("ignoreOneStep")}
        self.assertEqual((len(wider), len(ignored), len(RULES["overrides"])), (5, 59, 64))
        for key, o in wider.items():
            self.assertIn("anisotropic filtering", o["thresholdReason"], key)
            self.assertIn("golden_anisotropy.py", o["thresholdReason"], key)
        self.assertEqual({k for k in ignored if not k.startswith("f06b:")},
                         {"f02:triangle.vulkan", "f08:splat.glass.on.vulkan", "f08:splat.glass.cpu.vulkan",
                          "f08:bloom.q1.EmissiveStrengthTest.vulkan", "f08:bloom.q3.EmissiveStrengthTest.vulkan",
                          "f08:sg.0.vulkan", "f08:sg.1.vulkan", "f08:sg.2.vulkan", "f08:sg.3.vulkan", "f08:sg.4.vulkan"})
        gl.run_golden.load_adapter_overrides(gl.RULES["vulkan"])

    def test_the_effects_scenes_do_not_use_the_filter_of_the_nvidia_driver(self):
        """Plan F12 Task 11a-2: sg.1 to sg.4 are compared with their common references. Task 12: sg.0 is rendered without the
        filter, on both adapters."""
        other = {k: o["ref"] for k, o in RULES["overrides"].items() if "ref" in o}
        self.assertEqual(other, {"f08:sg.0.vulkan": "../f12/anisotropy/sg.0.vulkan.a1.png",
                                 **{f"f08:sg.{n}.vulkan": f"../ref/f08/sg.{n}.png" for n in range(1, 5)}})
        cases = {c["name"]: c for c in gl.backend_cases("f08", "vulkan")}
        for n in range(5):
            self.assertEqual(cases[f"sg.{n}.vulkan"]["ref"], f"../ref/f08/sg.{n}.vulkan.png")
        self.assertEqual({k: o["cvars"] for k, o in RULES["overrides"].items() if "cvars" in o},
                         {"f08:sg.0.vulkan": ["r.Texture.MaxAnisotropy=1"]})


class MetalTest(unittest.TestCase):
    """Plan F13 Task 8: --backend metal."""

    def test_the_smoke_set_is_that_of_lavapipe(self):
        rules = json.loads(gl.RULES["metal"].read_text(encoding="utf-8"))
        gl.run_golden.load_adapter_overrides(gl.RULES["metal"])
        self.assertEqual(rules["adapter"], "Apple Paravirtual device")
        sources = [f"{key.partition(':')[0]}:{gl.run_golden.metal_cases(self.manifest(key))[1][key.partition(':')[2]]}"
                   for key in rules["smoke"]]
        self.assertEqual(sources, RULES["smoke"])

    @staticmethod
    def manifest(key: str) -> list[dict]:
        phase = key.partition(":")[0]
        return gl.run_golden.load_manifest(gl.run_golden.manifest_path(gl.run_golden.GOLDEN_DIR, phase))["cases"]

    def test_parts_have_metal_cases(self):
        parts = [gl.phase_part("f08", f"{k}/2", "metal") for k in (1, 2)]
        self.assertEqual(sorted(sum(parts, [])), sorted(c["name"] for c in gl.backend_cases("f08", "metal")))

    def test_an_override_with_larger_differences_names_its_measured_cause(self):
        """Plan F13 Task 10b: ignoreOneStep hides only one-step differences, so the other pixels need a cause."""
        overrides = json.loads(gl.RULES["metal"].read_text(encoding="utf-8"))["overrides"]
        larger = {}
        for case, o in overrides.items():
            if o.get("ignoreOneStep") and (m := re.search(r"(\d+) of \d+ pixels differ by more than 2", o["thresholdReason"])):
                if int(m[1]):
                    larger[case] = o["thresholdReason"]
        self.assertTrue(larger)
        self.assertEqual([c for c, reason in larger.items() if not re.search(r"Cause: .*run \d{11}", reason)], [])


class VerdictTest(unittest.TestCase):
    CAPS = {"adapterName": "llvmpipe (LLVM 21)"}

    def problems(self, statuses: dict[str, str], names=("a", "b"), caps=None, smoke=True) -> list[str]:
        results = {"cases": [{"name": n, "status": s, "flipMean": 0.0} for n, s in statuses.items()]}
        return gl.problems("fx", list(names), results, caps or self.CAPS, "llvmpipe*", smoke)

    def test_all_pass(self):
        self.assertEqual(self.problems({"a": "PASS", "b": "PASS"}), [])

    def test_a_case_that_did_not_run_is_a_problem(self):
        self.assertIn("b", self.problems({"a": "PASS"})[0])
        self.assertTrue(self.problems({}))

    def test_another_adapter_is_a_problem(self):
        found = self.problems({"a": "PASS", "b": "PASS"}, caps={"adapterName": "NVIDIA"})
        self.assertIn("NVIDIA", found[0])

    def test_smoke_cases_must_pass_and_the_full_set_may_have_xfail_and_rendered(self):
        for status in ("XFAIL", "RENDERED"):
            self.assertTrue(self.problems({"a": "PASS", "b": status}))
            self.assertEqual(self.problems({"a": "PASS", "b": status}, smoke=False), [])
        for status in ("FAIL", "XPASS"):
            self.assertTrue(self.problems({"a": "PASS", "b": status}, smoke=False))


class AnnotationTest(unittest.TestCase):
    def test_lines_are_split_below_the_limit_of_github(self):
        lines = [f"case {i} " + "x" * 60 for i in range(200)]
        out = gl.annotations("notice", "t", lines)
        self.assertGreater(len(out), 1)
        self.assertTrue(all(len(a.partition("::")[2].partition("::")[2]) <= 4096 for a in out))
        text = "%0A".join(a.split("::", 2)[2] for a in out)
        self.assertEqual(text.split("%0A"), lines)
        self.assertEqual(gl.annotations("notice", "t", ["50 %"]), ["::notice title=t::50 %25"])

    def test_the_flip_without_one_step_differences(self):
        ref, test = bytes([10, 20, 30, 255] * 3), bytes([11, 19, 30, 255, 12, 20, 30, 255, 10, 20, 30, 255])
        self.assertEqual(gl.run_golden.without_one_step(test, ref), (bytes([10, 20, 30, 255, 12, 20, 30, 255, 10, 20, 30, 255]), 1 / 3))
        self.assertEqual(gl.run_golden.decode_png(gl.run_golden.encode_png(3, 1, test, 4)), (3, 1, test))

    def test_difference_text_has_numbers_and_a_small_picture(self):
        w, h = 200, 100
        ref = bytes([100, 100, 100, 255]) * (w * h)
        test = bytearray(ref)
        for y in range(40, 50):
            for x in range(20, 40):
                test[(y * w + x) * 4] = 140
        text, picture = gl.difference(w, h, bytes(test), ref), gl.difference_picture(w, h, bytes(test), ref)
        self.assertIn("200 pixels differ by more than 2, 200 by more than 16, 0 by more than 64", text)
        self.assertIn("largest 40", text)
        self.assertIn("box x 20..39, y 40..49", text)
        self.assertIn("most common: +40 0 0 0 on 100 100 100 255 (200)", text)
        picture = base64.b64decode(picture.rsplit(" ", 1)[1])
        self.assertTrue(picture.startswith(b"\x89PNG"))
        width, height, pixels = gray_pixels(picture)
        self.assertLessEqual(max(width, height), 96)
        self.assertEqual(pixels[0], 128)  # no difference = middle gray
        self.assertLess(len(text), 400)
        noise = bytes((x * 7919 + x // 3) & 255 for x in range(w * h * 4))
        self.assertLess(len(gl.difference_picture(w, h, noise, ref)), 3600)  # a smaller picture instead of a cut one


class MainTest(unittest.TestCase):
    """main() with a fake run_golden.py process."""

    def run_main(self, statuses, rc, *args, extra=None) -> tuple[int, str, list[list[str]]]:
        import types
        calls = []

        def fake(cmd, **kw):
            calls.append(cmd)
            out = Path(cmd[cmd.index("--out-dir") + 1])
            (out / "render").mkdir(parents=True, exist_ok=True)
            names = [cmd[i + 1] for i, a in enumerate(cmd) if a == "--only"]
            for n in names:
                (out / "render" / f"{n}.png").write_bytes(b"x")
            backend = cmd[cmd.index("--backends") + 1]
            adapter = {"vulkan": "llvmpipe (LLVM 21)", "metal": "Apple Paravirtual device"}[backend]
            (out / f"caps_{backend}.json").write_text(json.dumps({"adapterName": adapter}), encoding="utf-8")
            (out / "results.json").write_text(json.dumps({"notRun": 3, "cases": [
                {"name": n, "status": statuses.get(n, "PASS"), "flipMean": 0.001, "thresholdFlip": 0.01, "detail": "why",
                 **(extra or {}).get(n, {})}
                for n in names] + [{"name": "pair", "status": "PASS", "flipMean": 0.0}]}), encoding="utf-8")
            if rc == 2:
                kw["stderr"].write(b"run_golden: the reason\n")
            return types.SimpleNamespace(returncode=rc)

        original, gl.subprocess.run = gl.subprocess.run, fake
        find_exe, gl.run_golden.find_exe = gl.run_golden.find_exe, lambda *a: Path("golden")
        so = io.StringIO()
        try:
            with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(so), \
                    contextlib.redirect_stderr(so):
                code = gl.main(["--build-dir", "b", "--out-dir", tmp, *args])
        finally:
            gl.subprocess.run, gl.run_golden.find_exe = original, find_exe
        return code, so.getvalue(), calls

    def test_smoke(self):
        code, out, calls = self.run_main({}, 0, "--smoke")
        self.assertEqual(code, 0, out)
        self.assertEqual(len(calls), len(gl.smoke_plan(RULES)))
        for c in calls:
            self.assertIn("--backends", c)
            self.assertIn("--adapter-overrides", c)
        self.assertIn("12 of 12 PASS", out)
        self.assertIn("::notice title=golden render hashes::cpu: ", out)

    def test_smoke_on_metal(self):
        code, out, calls = self.run_main({}, 0, "--backend", "metal", "--smoke")
        self.assertEqual(code, 0, out)
        for c in calls:
            self.assertEqual(c[c.index("--backends") + 1], "metal")
            self.assertEqual(c[c.index("--adapter-overrides") + 1], str(gl.RULES["metal"]))
        self.assertIn("12 of 12 PASS", out)

    def test_the_totals_of_every_phase_come_before_the_first_case(self):
        _, out, _ = self.run_main({"triangle.vulkan": "FAIL"}, 1, "--phase", "f02", "--phase", "f05")
        lines = next(line for line in out.splitlines() if line.startswith("::notice title=golden f02 f05 ")).split("%0A")
        self.assertRegex(lines[0], "7 of 8 PASS in ")
        self.assertRegex(lines[1], "^f02: 3 selected .* 1 FAIL")
        self.assertRegex(lines[2], "^f05: 5 selected ")
        self.assertRegex(lines[3], "^FAIL 0.00100 / 0.01 triangle.vulkan")

    def test_a_case_without_its_one_step_differences_has_both_flips_and_the_share(self):
        extra = {"triangle.vulkan": {"flipMean": 0.02634, "flipWithoutOneStep": 0.0, "oneStepShare": 0.7148}}
        _, out, _ = self.run_main({}, 0, "--phase", "f02", extra=extra)
        self.assertIn("%0APASS 0.00000 / 0.01 triangle.vulkan (0.02634 with one step on 71.48 %25 of the pixels)%0A", out)

    def test_a_failure_is_an_error_annotation_and_the_exit_code(self):
        code, out, _ = self.run_main({"DamagedHelmet.vulkan": "FAIL"}, 1, "--smoke")
        self.assertEqual(code, 1)
        self.assertIn("11 of 12 PASS", out)
        self.assertRegex(out, r"::error title=golden f03::run_golden.py exited 1.*DamagedHelmet.vulkan: FAIL.*why")

    def test_a_run_golden_that_fails_without_a_failed_case_fails_the_job(self):
        code, out, _ = self.run_main({}, 2, "--phase", "f02")
        self.assertEqual(code, 1)
        self.assertIn("run_golden.py exited 2: run_golden: the reason", out)

    def test_a_case_that_passes_with_an_override_has_its_numbers_but_no_picture(self):
        self.assertIn("f02:triangle.vulkan", RULES["overrides"])
        original, gl.describe = gl.describe, lambda case, *_: (f"{case['name']}: the numbers", f"{case['name']}: a picture")
        try:
            code, out, _ = self.run_main({}, 0, "--phase", "f02")
            self.assertEqual(code, 0, out)
            self.assertIn("::notice title=golden differences::triangle.vulkan: the numbers\n", out)
            self.assertNotIn("golden picture", out)
            _, out, _ = self.run_main({"triangle.vulkan": "FAIL"}, 1, "--phase", "f02")
            self.assertIn("::warning title=golden picture::triangle.vulkan: ", out)
        finally:
            gl.describe = original


if __name__ == "__main__":
    unittest.main()
