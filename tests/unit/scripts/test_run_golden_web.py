"""Tests for the web mirrors of scripts/run_golden.py (plan F10 Task 15): `--mirror webgpu|webgl2|gles`, `--runner firefox`.
No browser: the runner tools/webtest/webheadless.mjs --serve is a small Python program here (FAKE_BROWSER), a real process
with the same lines on its pipes. The runner itself is tested by tools/webtest/test_webheadless.mjs.

Run: python -m unittest tests/unit/scripts/test_run_golden_web.py
"""
from __future__ import annotations

import contextlib
import hashlib
import io
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_run_golden as base  # noqa: E402

rg = base.rg
REPO = base.REPO
PHASES = ("f02", "f03", "f04", "f05", "f06", "f06b", "f06n", "f16", "f08")

# argv: <plan.json> <directory of the logs>. The plan is a list, one entry per start of the browser:
#   {"report": {...}} or {"skipped": reason}; "codes": {case: exit code}; "pixels": {case: byte}; "nopng": [case];
#   "crash": case = Firefox ends in it; "die": case = the runner itself ends without an answer
FAKE_BROWSER = r'''
import json, sys
from pathlib import Path
sys.path.insert(0, sys.argv[3])
from test_run_golden import png_rgba
plan, work = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8")), Path(sys.argv[2])
starts = work / "starts.txt"
n = len(starts.read_text().splitlines()) if starts.is_file() else 0
with starts.open("a") as f:
    f.write("start\n")
p = plan[min(n, len(plan) - 1)]
def answer(o):
    print(json.dumps(o), flush=True)
if "skipped" in p:
    answer({"skipped": p["skipped"]})
    sys.exit(77)
answer({"report": p["report"]} if "report" in p else {})
for line in sys.stdin:
    args = json.loads(line)["args"]
    out = Path(args[args.index("--out") + 1])
    with (work / "cases.txt").open("a", encoding="utf-8") as f:
        f.write(json.dumps(args) + "\n")
    if p.get("die") == out.stem:
        sys.exit(1)
    if p.get("crash") == out.stem:
        answer({"code": 1, "stdout": "", "stderr": "", "ended": "Firefox ended during the run (crash)"})
        sys.exit(1)
    if out.stem not in p.get("nopng", []):
        out.write_bytes(png_rgba(4, 4, bytes([p.get("pixels", {}).get(out.stem, 0)]) * 64))
    answer({"code": p.get("codes", {}).get(out.stem, 0), "stdout": f"rendered {out.stem}\n", "stderr": "", "ended": None})
'''

GPU = "ANGLE (NVIDIA, NVIDIA GeForce RTX 3070 Ti (0x00002482) Direct3D11 vs_5_0 ps_5_0, D3D11-32.0.16)"
REPORT = {"firefox": "firefox/162.0.2", "mode": "headless-gpu-process", "backend": "webgpu", "isFallbackAdapter": False,
          "renderer": GPU, "limits": {"maxBindGroups": 4}}


def config(backend: str, **kw) -> dict:
    return {"phase": "f10", "backend": backend, "phases": ["fx"],
            "consistency": {"d3d11": {"thresholdFlip": 0.02, "thresholdReason": "d3d11 bound"}}, "overrides": {}, **kw}


class WebMirrorFixture(base.MirrorFixture):
    """The fixture of the d3d12 mirror tests with the configurations of f10 and the fake browser."""

    def setUp(self):
        super().setUp()
        (self.golden_dir / "f10").mkdir()
        self.work = self.tmp / "work"
        self.work.mkdir()
        (self.work / "fake.py").write_text(FAKE_BROWSER, encoding="utf-8")
        self._browser_command = rg.browser_command
        rg.browser_command = lambda backend, module: [
            sys.executable, str(self.work / "fake.py"), str(self.work / "plan.json"), str(self.work),
            str(Path(base.__file__).parent)]
        self.web = self.tmp / "web"  # --web-build-dir
        (self.web / "apps" / "headless").mkdir(parents=True)
        (self.web / "apps" / "headless" / "headless.js").write_text("", encoding="utf-8")

    def tearDown(self):
        rg.browser_command = self._browser_command
        super().tearDown()

    def write_web(self, cases: list[dict], cfg: dict) -> None:
        self.write(cases)
        (self.golden_dir / "f10" / f"mirror_{cfg['backend']}.json").write_text(json.dumps(cfg), encoding="utf-8")

    def web_run(self, plan: list[dict], *args: str, fake=None, backend="webgpu") -> tuple[int, dict, str]:
        """One run with the browser starts of `plan`."""
        (self.work / "plan.json").write_text(json.dumps(plan), encoding="utf-8")
        for f in ("starts.txt", "cases.txt"):
            (self.work / f).unlink(missing_ok=True)
        shutil.rmtree(self.tmp / "out", ignore_errors=True)
        self.fake = fake or base.MirrorFakeRun()
        return self.main(self.fake, "--mirror", backend, *([] if "native" in args else ["--web-build-dir", str(self.web)]), *args)

    def starts(self) -> int:
        return len((self.work / "starts.txt").read_text().splitlines())

    def sent(self) -> list[list[str]]:
        f = self.work / "cases.txt"
        return [json.loads(line) for line in f.read_text(encoding="utf-8").splitlines()] if f.is_file() else []


class DerivationTest(WebMirrorFixture):
    def test_the_d3d12_mirror_did_not_change(self):
        # Recorded with run_golden.py of fb7b17a, the final F8 head without the web mirrors: cases, partners, skipped, raised of every phase.
        rg.GOLDEN_DIR = REPO / "tests" / "golden"
        h = hashlib.sha256()
        for phase in PHASES:
            m = rg.load_mirror("d3d12", phase)
            h.update(json.dumps([m.phase, m.cases, m.partners, m.skipped, m.raised], sort_keys=True).encode())
        self.assertEqual(h.hexdigest(), "d5c5e7c68a787d267e635239ce1ca2bdc34d22b94634422465c5cc6590a7601b")

    def test_webgpu_has_the_d3d12_cases_with_the_named_partner(self):
        cases = self.twins("a") + [base.render_case("only.vulkan", backend="vulkan"),
                                   base.render_case("a.d3d11_fl10_0", backend="d3d11", d3d11FeatureLevel="10_0")]
        self.write_web(cases, config("webgpu"))
        m = rg.load_mirror("webgpu", "fx")
        self.assertEqual([c["name"] for c in m.cases], ["a.webgpu", "a.webgpu_vs_d3d11", "only.webgpu"])
        self.assertEqual(sorted(m.partners), ["a.d3d11"])
        self.assertEqual(m.skipped, ["a.d3d11_fl10_0"])

    def test_webgl2_has_the_10_0_cases_only(self):
        cases = self.twins("a") + [
            base.render_case("a.d3d11_fl10_0", backend="d3d11", d3d11FeatureLevel="10_0"),
            base.render_case("b.d3d11-fl10_0.x", backend="d3d11", d3d11FeatureLevel="10_0", sameAs="a.d3d11_fl10_0"),
            base.render_case("c.d3d11_fl10_1", backend="d3d11", d3d11FeatureLevel="10_1")]
        self.write_web(cases, config("webgl2"))
        m = rg.load_mirror("webgl2", "fx")
        by = {c["name"]: c for c in m.cases}
        self.assertEqual(sorted(by), ["a.webgl2_fl10_0", "a.webgl2_fl10_0_vs_d3d11", "b.webgl2-fl10_0.x",
                                      "b.webgl2-fl10_0.x_vs_d3d11"])
        self.assertEqual(by["a.webgl2_fl10_0"]["backend"], "webgl2")
        self.assertNotIn("d3d11FeatureLevel", by["a.webgl2_fl10_0"])
        self.assertEqual(by["b.webgl2-fl10_0.x"]["sameAs"], "a.webgl2_fl10_0")
        self.assertEqual(m.partners["a.d3d11_fl10_0"]["d3d11FeatureLevel"], "10_0")  # the partner is that render
        self.assertEqual(m.skipped, ["a.d3d11", "a.vulkan", "c.d3d11_fl10_1"])

    def test_bad_configurations(self):
        bound = {"thresholdFlip": 0.02, "thresholdReason": "x"}
        for backend, cfg, msg in (
                ("webgpu", {"consistency": {"metal": bound}}, "unknown partner 'metal'"),
                ("webgpu", {"consistency": {"d3d12": bound}}, "unknown partner 'd3d12'"),
                ("webgpu", {"consistency": {}}, "'consistency' needs"),
                ("webgpu", {"consistency": {"d3d11": {"thresholdFlip": 0.02}}}, "'consistency' needs"),
                ("webgl2", {"consistency": {"vulkan": bound}}, "unknown partner 'vulkan'"),
                ("webgl2", {}, "no case to mirror"),  # the phase has no 10_0 case
                ("webgpu", {"backend": "webgl2"}, "expected an object")):
            with self.subTest(backend=backend, cfg=cfg):
                self.write_web(self.twins("a"), config(backend))
                (self.golden_dir / "f10" / f"mirror_{backend}.json").write_text(json.dumps({**config(backend), **cfg}))
                with self.assertRaisesRegex(rg.DriverError, msg):
                    rg.load_mirror(backend, "fx")
        # d3d12 keeps its rule: both partners, no other.
        self.write(self.twins("a"), base.mirror_config(consistency={"d3d11": bound}))
        with self.assertRaisesRegex(rg.DriverError, "'consistency' needs"):
            rg.load_mirror("d3d12", "fx")

    def test_committed_configurations(self):
        rg.GOLDEN_DIR = REPO / "tests" / "golden"
        want = {"webgpu": [4, 96, 59, 13, 117, 55, 37, 25, 32], "gles": [4, 96, 59, 13, 117, 55, 37, None, 32],
                "webgl2": [None, None, 32, 1, 32, 4, None, 2, 20]}
        for backend, counts in want.items():
            cfg = json.loads((rg.GOLDEN_DIR / "f10" / f"mirror_{backend}.json").read_text(encoding="utf-8"))
            # Plan F10 Task 17: the frozen bound. No case needed an override.
            self.assertEqual((cfg["consistency"]["d3d11"]["thresholdFlip"], cfg["overrides"]), (0.005, {}))
            self.assertRegex(cfg["consistency"]["d3d11"]["thresholdReason"], r"largest mean FLIP 0\.00\d+")
            for phase, count in zip(PHASES, counts):
                with self.subTest(backend=backend, phase=phase):
                    if count is None:
                        with self.assertRaisesRegex(rg.DriverError, "is not in 'phases'"):
                            rg.load_mirror(backend, phase)
                        continue
                    m = rg.load_mirror(backend, phase)
                    renders = [c for c in m.cases if "compareWith" not in c]
                    self.assertEqual(len(renders), count)
                    self.assertEqual({c["backend"] for c in renders}, {backend})
                    self.assertEqual({c["backend"] for c in m.partners.values()}, {"d3d11"})
                    self.assertEqual({c.get("d3d11FeatureLevel") for c in m.partners.values()},
                                     {"10_0" if backend == "webgl2" else None})
                    if backend == "webgl2":
                        self.assertEqual(len(m.partners), count)


class FirefoxRunTest(WebMirrorFixture):
    def setUp(self):
        super().setUp()
        self.write_web(self.twins("a") + self.twins("b") + self.twins("c") + self.twins("d"), config("webgpu"))

    def failed(self, st: dict) -> list[str]:
        return sorted(n for n, c in st.items() if c["status"] != "PASS" and "_vs_" not in n)

    def test_cases_render_in_the_browser_and_partners_natively(self):
        rc, st, log = self.web_run([{"report": REPORT}])
        self.assertEqual(rc, 0, log)
        self.assertEqual(sorted(b for _, b in self.fake.backends()), ["d3d11"] * 4)
        self.assertEqual([Path(a[a.index("--out") + 1]).stem for a in self.sent()],
                         ["a.webgpu", "b.webgpu", "c.webgpu", "d.webgpu"])
        args = self.sent()[0]
        self.assertEqual(args[:2], ["--backend", "webgpu"])
        self.assertEqual(args[args.index("--shader-dir") + 1], str(self.tmp / "shaders"))  # of the host build
        self.assertEqual(self.starts(), 1)
        self.assertIn("rendered a.webgpu", log)
        self.assertEqual(sorted(st), sorted(n + s for n in ("a.webgpu", "b.webgpu", "c.webgpu", "d.webgpu")
                                            for s in ("", "_vs_d3d11")))
        res = json.loads((self.tmp / "out" / "results.json").read_text(encoding="utf-8"))
        self.assertEqual(res["browser"], REPORT)
        self.assertIn("firefox/162.0.2, headless-gpu-process", log)

    def test_an_exit_code_fails_its_case_only(self):
        for code in (4, 77):
            with self.subTest(code=code):
                rc, st, log = self.web_run([{"report": REPORT, "codes": {"b.webgpu": code}}])
                self.assertEqual((rc, self.failed(st)), (1, ["b.webgpu"]), log)
                self.assertIn(f"headless exited {code}", st["b.webgpu"]["detail"])
        rc, st, log = self.web_run([{"report": REPORT, "nopng": ["b.webgpu"]}])
        self.assertEqual((rc, self.failed(st)), (1, ["b.webgpu"]), log)
        self.assertEqual(self.starts(), 1)

    def test_a_browser_that_ends_fails_its_case_and_starts_once_more(self):
        for how in ("crash", "die"):
            with self.subTest(how=how):
                rc, st, log = self.web_run([{"report": REPORT, how: "b.webgpu"}, {"report": REPORT}])
                self.assertEqual((rc, self.failed(st)), (1, ["b.webgpu"]), log)
                self.assertEqual(self.starts(), 2)
                self.assertEqual(len(self.sent()), 4)  # the case is not rendered again

    def test_a_second_end_fails_the_rest(self):
        rc, st, log = self.web_run([{"report": REPORT, "crash": "a.webgpu"}, {"report": REPORT, "crash": "c.webgpu"}])
        self.assertEqual((rc, self.failed(st)), (1, ["a.webgpu", "c.webgpu", "d.webgpu"]), log)
        self.assertEqual(self.starts(), 2)
        self.assertIn("ended twice", st["d.webgpu"]["detail"])

    def test_an_end_in_the_last_case_starts_nothing(self):
        rc, st, log = self.web_run([{"report": REPORT, "crash": "d.webgpu"}])
        self.assertEqual((rc, self.failed(st), self.starts()), (1, ["d.webgpu"], 1), log)

    def test_a_report_without_a_hardware_adapter_fails_the_run(self):
        software = "ANGLE (Microsoft, Microsoft Basic Render Driver Direct3D11 vs_5_0 ps_5_0)"
        for report in ({"isFallbackAdapter": True}, {"isFallbackAdapter": None}, {"renderer": None}, {"renderer": software},
                       {"firefox": None}, {"mode": None}, {"backend": "webgl2"}):
            with self.subTest(report=report):
                rc, st, log = self.web_run([{"report": {**REPORT, **report}}])
                self.assertEqual((rc, st, self.sent()), (2, {}, []), log)
                self.assertIn("run_golden: browser report", log)
        rc, st, log = self.web_run([{}])  # no report at all
        self.assertEqual((rc, st, self.sent()), (2, {}, []), log)

    def test_exit_77_is_not_a_pass(self):
        rc, st, log = self.web_run([{"skipped": "no hardware adapter for webgpu"}])
        self.assertEqual((rc, st), (2, {}), log)
        self.assertIn("no hardware adapter for webgpu", log)
        # Also after the restart: the rest of the cases did not run.
        rc, st, log = self.web_run([{"report": REPORT, "crash": "b.webgpu"}, {"skipped": "no hardware adapter"}])
        self.assertEqual((rc, self.failed(st)), (1, ["b.webgpu", "c.webgpu", "d.webgpu"]), log)

    def test_another_adapter_after_the_restart_fails_the_rest(self):
        for second in ({**REPORT, "isFallbackAdapter": True}, {**REPORT, "renderer": "ANGLE (Intel, X)"}):
            rc, st, log = self.web_run([{"report": REPORT, "crash": "b.webgpu"}, {"report": second}])
            self.assertEqual((rc, self.failed(st), len(self.sent())), (1, ["b.webgpu", "c.webgpu", "d.webgpu"], 2), log)

    def test_hash_file_of_a_web_mirror(self):
        rc, _, log = self.web_run([{"report": REPORT}], "--update-hashes")
        self.assertEqual(rc, 0, log)
        f = self.golden_dir / "f10" / "render_hashes.webgpu.fx.txt"
        self.assertEqual(f.read_text(encoding="utf-8").splitlines()[:2],
                         [f"# adapter: {GPU}; webgpu firefox/162.0.2, headless-gpu-process; config Release; commit def5678",
                          f"{self.black}  a.webgpu"])
        rc, _, log = self.web_run([{"report": REPORT}])
        self.assertIn("hash baseline: 4 render(s) compared (render_hashes.webgpu.fx.txt, 4 listed)", log)
        rc, st, log = self.web_run([{"report": REPORT, "pixels": {"c.webgpu": 5}}])
        self.assertEqual((rc, st["c.webgpu"]["reason"]), (1, "render-changed"), log)
        # Another Firefox: the hashes are advice, the bounds decide (plan F10 Task 17).
        rc, st, log = self.web_run([{"report": {**REPORT, "firefox": "firefox/163.0"}, "pixels": {"c.webgpu": 5}}])
        self.assertEqual(rc, 0, log)
        self.assertIn("hash baseline not compared", log)

    def test_hashes_are_not_written_after_the_browser_ended_for_good(self):
        rc, _, log = self.web_run([{"report": REPORT, "crash": "a.webgpu"}, {"skipped": "x"}], "--update-hashes")
        self.assertEqual(rc, 1, log)
        self.assertFalse((self.golden_dir / "f10" / "render_hashes.webgpu.fx.txt").exists())

    def test_the_native_runner_of_webgpu(self):
        fake = base.MirrorFakeRun(identity={"vulkan": ("GPU X", "1.4.1"), "d3d11": ("GPU X", "11_1"), "webgpu": ("GPU X", "D")})
        rc, st, log = self.web_run([], "--runner", "native", fake=fake)
        self.assertEqual(rc, 0, log)
        self.assertEqual(sorted(b for _, b in fake.backends()), ["d3d11"] * 4 + ["webgpu"] * 4)
        self.assertFalse((self.work / "starts.txt").exists())

    def test_the_gles_mirror_asks_for_es_3_2(self):
        # Plan F10 Task 17: a driver without it is a failure, never a mirror of the ES 3.0 (T0) path.
        self.write_web(self.twins("a"), config("gles"))
        calls: list[list[str]] = []

        class Fake(base.MirrorFakeRun):
            def __call__(self, cmd, **kw):
                calls.append(cmd)
                return super().__call__(cmd, **kw)
        fake = Fake(identity={"vulkan": ("GPU X", "1.4.1"), "d3d11": ("GPU X", "11_1"), "gles": ("GPU X", "3.2")})
        rc, _, log = self.web_run([], "--runner", "native", "--update-hashes", fake=fake, backend="gles")
        self.assertEqual(rc, 0, log)
        gles = [c for c in calls if "gles" in c]
        self.assertEqual(len(gles), 2, gles)  # the identity and the case
        for cmd in gles:
            self.assertEqual(cmd[cmd.index("--gles-version") + 1], "320", cmd)
        self.assertFalse(any("--gles-version" in c for c in calls if "gles" not in c))

    def test_option_errors(self):
        for args, msg in ((["--mirror", "d3d12", "--runner", "firefox"], "--runner firefox needs --mirror webgpu or webgl2"),
                          (["--runner", "firefox"], "--runner firefox needs --mirror webgpu or webgl2"),
                          (["--mirror", "gles", "--runner", "firefox"], "--runner firefox needs --mirror webgpu or webgl2"),
                          (["--mirror", "webgl2", "--runner", "native"], "webgl2 runs in Firefox only"),
                          (["--mirror", "webgpu", "--runner", "native", "--update-hashes"], "come from Firefox"),
                          (["--web-build-dir", "x"], "--web-build-dir needs --runner firefox"),
                          (["--mirror", "webgpu", "--web-build-dir", str(self.tmp / "none")], "headless.js")):
            with self.subTest(args=args):
                rc, _, log = self.main(base.MirrorFakeRun(), *args)
                self.assertEqual(rc, 2, log)
                self.assertIn(msg, log)

    def test_the_runner_command(self):
        cmd = self._browser_command("webgl2", Path("h.js"))
        self.assertEqual(cmd[1:], [str(REPO / "tools" / "webtest" / "webheadless.mjs"), "--serve", "--backend", "webgl2",
                                   "--module", "h.js"])


if __name__ == "__main__":
    unittest.main()
