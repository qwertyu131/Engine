"""Tests for scripts/compile_shaders.py (stdlib unittest; the shaderc process is faked).

Run: python -m unittest discover tests   (or: python -m unittest tests/unit/scripts/test_compile_shaders.py)
The real compile of every permutation is the gate command `python scripts/compile_shaders.py --out <dir>`; WebBudgetTest
compiles the pixel stage of the web keys of pbr (needs a built shaderc).
"""
from __future__ import annotations

import importlib.util
import io
import json
import os
import sys
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load_module():
    spec = importlib.util.spec_from_file_location("compile_shaders", REPO / "scripts" / "compile_shaders.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["compile_shaders"] = mod
    spec.loader.exec_module(mod)
    return mod


cs = _load_module()
PERMS = REPO / "shaders" / "pbr" / "permutations.json"
WEB_TARGETS = ("glsl-es300", "glsl-es320", "wgsl")


def pbr_jobs(target: str) -> list:
    return cs.expand_jobs(cs.load_permutations(PERMS), [target])


def job_defines(job) -> list[str]:
    """The --define values of the shaderc command."""
    cmd = cs.command(Path("shaderc"), job.source, job, Path("out"), None)
    return [cmd[i + 1] for i, a in enumerate(cmd) if a == "--define"]


def defines(shader: str, target: str, key: str) -> list[str]:
    assert shader == "pbr"
    return job_defines(next(j for j in pbr_jobs(target) if j.key == key))


def all_defines(shader: str, target: str) -> list[str]:
    assert shader == "pbr"
    return [d for j in pbr_jobs(target) for d in job_defines(j)]


def count(shader: str, target: str) -> int:
    """Permutation keys per stage."""
    assert shader == "pbr"
    return sum(1 for j in pbr_jobs(target) if j.entry == "PSMain")


class FakeShaderc:
    """Stands in for the shaderc process: writes the output file and prints what shaderc prints."""

    def __init__(self, fail: set[tuple[str, str, str]] | None = None) -> None:
        self.fail = fail or set()  # (target, entry, key)
        self.calls: list[list[str]] = []

    def __call__(self, cmd: list[str]) -> tuple[int, str, str]:
        self.calls.append(cmd)
        arg = {cmd[i]: cmd[i + 1] for i in range(len(cmd) - 1) if cmd[i].startswith("--")}
        target, entry, out = arg["--target"], arg["--entry"], Path(arg["--out"])
        key = out.name
        if (target, entry, key) in self.fail:
            return 1, "", f"shaderc: {target} {entry}: dxc failed (exit 1)"
        out.mkdir(parents=True, exist_ok=True)
        f = out / f"pbr.{entry}.{target}.bin"
        f.write_bytes(b"x" * 10)
        status = "PENDING-CI" if target == "msl" else "passed"
        return 0, f"shaderc: {target} {entry} -> {f} [{status}]\n", ""


class MatrixTest(unittest.TestCase):
    def test_matrix_is_30_per_target_per_stage_dxbc_50(self) -> None:
        # Plan F2 Task 7: dxbc carries T0 (SM 4.0, D3D11 FL10_x) and T1 (SM 5.0, FL11_x). Plan F6 Task 4: per tier
        # 4 deform combinations x (1 unlit + 4 lit LAYER x TRANS) = 20 define sets (the "exclusive" rule drops UNLIT1
        # with a lit group), so 20 per target and stage, dxbc 40. Plan F8 Task 7: + 10 per T1 / T2 tier with FG_INSTANCED
        # (2 deform combinations without SKIN x 5), none at T0 ("tierAxisOff"): 30, dxbc 20 + 30 = 50.
        perms = cs.load_permutations(PERMS)
        jobs = cs.expand_jobs(perms)
        # Plan F10 Task 5: glsl-es300 has the 20 of T0, glsl-es320 the 30 of T1 (F6 built neither LAYER1 nor TRANS1 there).
        self.assertEqual(len(jobs), (5 * 30 + 20 + 50) * 2)
        per = {}
        for j in jobs:
            per[(j.target, j.stage)] = per.get((j.target, j.stage), 0) + 1
        self.assertEqual({k: v for k, v in per.items() if v != 30},
                         {("dxbc", "vs"): 50, ("dxbc", "fs"): 50, ("glsl-es300", "vs"): 20, ("glsl-es300", "fs"): 20})
        self.assertEqual(len(per), 14)
        self.assertEqual({t for j in jobs if j.target == "glsl-es300" for t in [j.defines["TIER"]]}, {"0"})
        self.assertEqual({t for j in jobs if j.target == "dxil" for t in [j.defines["TIER"]]}, {"2"})
        self.assertEqual({t for j in jobs if j.target == "wgsl" for t in [j.defines["TIER"]]}, {"1"})
        self.assertEqual({t for j in jobs if j.target == "dxbc" for t in [j.defines["TIER"]]}, {"0", "1"})
        self.assertIn("T0_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0", {j.key for j in jobs if j.target == "dxbc"})
        keys = {j.key for j in jobs if j.target == "spirv"}
        self.assertEqual(len(keys), 30)
        self.assertIn("T2_SKIN1_MORPH1_UNLIT0_LAYER1_TRANS1_INST0", keys)
        self.assertNotIn("T2_SKIN0_MORPH0_UNLIT1_LAYER1_TRANS0_INST0", keys)  # exclusive
        self.assertNotIn("T2_SKIN0_MORPH0_UNLIT1_LAYER0_TRANS1_INST0", keys)
        self.assertIn("T2_SKIN0_MORPH1_UNLIT0_LAYER1_TRANS1_INST1", keys)
        self.assertNotIn("T2_SKIN1_MORPH0_UNLIT0_LAYER0_TRANS0_INST1", keys)
        self.assertEqual({j.defines["TIER"] for j in jobs if j.defines["FG_INSTANCED"] == "1"}, {"1", "2"})

    def test_exclusive_drops_define_sets_where_both_axes_are_1(self) -> None:
        perms = json.loads(PERMS.read_text(encoding="utf-8"))
        self.assertEqual(perms["exclusive"], [["FG_UNLIT", "FG_CLEARCOAT_SHEEN_SPEC"],
                                              ["FG_UNLIT", "FG_TRANSMISSION_VOLUME"], ["FG_SKIN", "FG_INSTANCED"]])
        self.assertNotIn("fixed", perms)
        per_tier = [j for j in cs.expand_jobs(perms, targets=["spirv"]) if j.entry == "PSMain"]
        self.assertEqual(len(per_tier), 30)
        for j in per_tier:
            self.assertFalse(j.defines["FG_UNLIT"] == "1" and
                             "1" in (j.defines["FG_CLEARCOAT_SHEEN_SPEC"], j.defines["FG_TRANSMISSION_VOLUME"]), j.key)
        del perms["exclusive"]  # without the rule: 2^6 = 64
        self.assertEqual(len([j for j in cs.expand_jobs(perms, targets=["spirv"]) if j.entry == "PSMain"]), 64)

    def test_key_counts(self) -> None:
        # Plan F10 Task 5: the packed material slots bring LAYER1 and TRANS1 to the GLSL ES targets, so no target leaves out
        # an axis: every one has the keys of its tiers.
        self.assertNotIn("targetAxisOff", cs.load_permutations(PERMS))
        self.assertEqual({t: count("pbr", t) for t in cs.TARGETS},
                         {"dxil": 30, "dxbc": 50, "spirv": 30, "msl": 30, "glsl-es300": 20, "glsl-es320": 30, "wgsl": 30})

    def test_packed_only_for_web_targets(self) -> None:
        self.assertIn("PACKED_MATERIAL_TEXTURES=1", defines("pbr", "wgsl", "T1_SKIN0_MORPH0_UNLIT0_LAYER1_TRANS1_INST0"))
        self.assertNotIn("PACKED_MATERIAL_TEXTURES=1", defines("pbr", "wgsl", "T1_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0"))
        for target in ("spirv", "dxbc", "dxil", "msl"):
            self.assertFalse(any("PACKED" in d for d in all_defines("pbr", target)))
        for target in WEB_TARGETS:
            for j in pbr_jobs(target):  # both stages of a key
                lit_group = "LAYER1" in j.key or "TRANS1" in j.key
                self.assertEqual(j.defines.get("PACKED_MATERIAL_TEXTURES"), "1" if lit_group else None, j.id)
                self.assertNotIn("PACKED", j.key)

    def test_only_the_web_targets_have_one_copy_of_the_lighting(self) -> None:
        # Plan F10 Task 14b: the second copy keeps the old renders of the other targets (pbr.hlsl, PSMain).
        perms = cs.load_permutations(PERMS)
        for target in perms["targets"]:
            web = target in ("wgsl", "glsl-es300", "glsl-es320")
            with self.subTest(target=target):
                self.assertEqual(cs.target_defines(perms, target, {}), {"SINGLE_LIGHTING_COPY": "1"} if web else {})

    def test_a_target_define_without_axes_is_for_every_key_of_the_target(self) -> None:
        # Plan F10 Task 12b, F11 Task 9: WGSL has no `precise`, and ANGLE can crash on it (shaders/common/exact.hlsli).
        for name in ("test/compute_probe", "splat/prepare"):
            perms = cs.load_permutations(REPO / "shaders" / f"{name}.permutations.json")
            for target in perms["targets"]:
                with self.subTest(shader=name, target=target):
                    self.assertEqual(cs.target_defines(perms, target, {}), {"NO_PRECISE": "1"} if target in ("wgsl", "glsl-es320") else {})

    def test_target_defines_are_checked(self) -> None:
        perms = json.loads(PERMS.read_text(encoding="utf-8"))
        good = {"targets": ["wgsl"], "whenAny": ["FG_TRANSMISSION_VOLUME"], "define": "PACKED_MATERIAL_TEXTURES=1"}
        perms["targetDefines"] = [good]
        cs.check_permutations(perms)
        for change, message in (({"targets": ["hlsl"]}, "unknown target hlsl"), ({"targets": []}, "needs targets"),
                                ({"whenAny": ["FG_NO_SUCH_AXIS"]}, "unknown axis FG_NO_SUCH_AXIS"),
                                ({"whenAny": ["TIER"]}, "TIER"), ({"whenAny": []}, "needs whenAny"),
                                ({"define": "PACKED"}, "'PACKED' is not NAME=VALUE"),
                                ({"define": "FG_UNLIT=1"}, "FG_UNLIT is an axis")):
            with self.subTest(change=change):
                perms["targetDefines"] = [{**good, **change}]
                with self.assertRaisesRegex(ValueError, f"targetDefines: .*{message}"):
                    cs.check_permutations(perms)

    def test_target_axis_off_names_must_exist(self) -> None:
        perms = json.loads(PERMS.read_text(encoding="utf-8"))
        perms["targetAxisOff"] = [{"target": "glsl-es300", "axis": "FG_NO_SUCH_AXIS", "reason": "x"}]
        with self.assertRaisesRegex(ValueError, "targetAxisOff: unknown axis FG_NO_SUCH_AXIS"):
            cs.check_permutations(perms)
        perms["targetAxisOff"] = [{"target": "no-such-target", "axis": "FG_UNLIT", "reason": "x"}]
        with self.assertRaisesRegex(ValueError, "targetAxisOff: unknown target no-such-target"):
            cs.check_permutations(perms)
        perms["targetAxisOff"] = [{"target": "glsl-es300", "axis": "TIER", "reason": "x"}]
        with self.assertRaisesRegex(ValueError, "targetAxisOff"):
            cs.check_permutations(perms)
        perms["targetAxisOff"] = [{"target": "glsl-es300", "axis": "FG_UNLIT"}]
        with self.assertRaisesRegex(ValueError, "targetAxisOff: .* needs a reason"):
            cs.check_permutations(perms)

    def test_tier_axis_off(self) -> None:
        # Plan F8 Task 7: no key with FG_INSTANCED at T0 (no storage buffers there).
        perms = json.loads(PERMS.read_text(encoding="utf-8"))
        self.assertEqual([(e["TIER"], e["axis"]) for e in perms["tierAxisOff"]], [(0, "FG_INSTANCED")])
        for entry, message in (({"TIER": 0, "axis": "FG_NO_SUCH_AXIS", "reason": "x"}, "unknown axis FG_NO_SUCH_AXIS"),
                               ({"TIER": 3, "axis": "FG_UNLIT", "reason": "x"}, "unknown TIER 3"),
                               ({"TIER": 0, "axis": "TIER", "reason": "x"}, "TIER cannot be switched off"),
                               ({"TIER": 0, "axis": "FG_UNLIT"}, "needs a reason")):
            perms["tierAxisOff"] = [entry]
            with self.assertRaisesRegex(ValueError, f"tierAxisOff: .*{message}"):
                cs.check_permutations(perms)

    def test_exclusive_names_must_be_axes(self) -> None:
        perms = json.loads(PERMS.read_text(encoding="utf-8"))
        perms["exclusive"] = [["FG_UNLIT", "FG_NO_SUCH_AXIS"]]
        with self.assertRaisesRegex(ValueError, "exclusive: unknown axis FG_NO_SUCH_AXIS"):
            cs.check_permutations(perms)
        perms["exclusive"] = [["FG_UNLIT"]]
        with self.assertRaisesRegex(ValueError, "exclusive"):
            cs.check_permutations(perms)
        perms["exclusive"] = [["TIER", "FG_UNLIT"]]
        with self.assertRaisesRegex(ValueError, "exclusive"):
            cs.check_permutations(perms)

    def test_budget_is_32_per_tier_per_target_per_stage(self) -> None:
        # Spec K-A: <= 64 keys per shader per target; dxbc has two tiers, so 32 define sets per tier, counted after the
        # exclusive rule (plan F6 Task 4: 20; plan F8 Task 7: 30, no room for another axis).
        perms = json.loads(PERMS.read_text(encoding="utf-8"))
        perms["axes"]["FG_EXTRA"] = [0, 1]  # 60 define sets per tier
        with self.assertRaisesRegex(ValueError, "dxil: 60 define sets per tier per stage > 32"):
            cs.check_permutations(perms)

    def test_defines_are_in_canonical_order(self) -> None:
        jobs = cs.expand_jobs(cs.load_permutations(PERMS))
        self.assertEqual(list(jobs[0].defines),
                         ["TIER", "FG_SKIN", "FG_MORPH", "FG_UNLIT", "FG_CLEARCOAT_SHEEN_SPEC", "FG_TRANSMISSION_VOLUME",
                          "FG_INSTANCED"])
        self.assertEqual(jobs[0].key, "T2_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0")

    def test_excluded_must_be_complement_of_tiers(self) -> None:
        perms = json.loads(PERMS.read_text(encoding="utf-8"))
        perms["excluded"] = [e for e in perms["excluded"] if e["target"] != "wgsl"]
        with self.assertRaisesRegex(ValueError, "wgsl"):
            cs.check_permutations(perms)


@unittest.skipUnless(os.name == "nt", "the validators of the web targets (tint, glslangValidator) are pinned for Windows only")
@unittest.skipUnless(cs.default_shaderc(), "shaderc not built; ctest unit.shaderc checks the fullest keys")
class WebBudgetTest(unittest.TestCase):
    """Plan F10 Task 5: every pbr key fits the 16 textures and 16 samplers per stage that WebGPU, ES 3.0 and WebGL2 promise.
    Compiles and validates the pixel stage of every web key with the real shaderc."""

    @classmethod
    def setUpClass(cls) -> None:
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        out = Path(tmp.name)
        jobs = [j for t in WEB_TARGETS for j in pbr_jobs(t) if j.entry == "PSMain"]
        with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 4)) as pool:
            items = list(pool.map(
                lambda j: cs.run_job(cs.run_process, cs.default_shaderc(), j.source, j, out, None), jobs))
        cls.failed = [f"{i['id']}: {i['error']}" for i in items if i["status"] != "ok"]
        cls.resources = {}
        for i in items:
            if i["status"] == "ok":
                refl = (out / i["output"]).with_suffix(".refl.json").read_text(encoding="utf-8")
                cls.resources[(i["target"], i["key"])] = json.loads(refl)["resources"]

    def units(self, target: str, key: str) -> list[str]:
        """What takes a texture unit: a texture, on GLSL ES a (texture, sampler) pair."""
        out: list[str] = []
        for r in self.resources[(target, key)]:
            if r["kind"] == "texture":
                out += [r["name"]] if target == "wgsl" else [u["uniform"] for u in r["glslUnits"]]
        return out

    def samplers(self, target: str, key: str) -> list[str]:
        return [r["name"] for r in self.resources[(target, key)] if r["kind"] == "sampler"]

    def test_every_key_compiles_and_validates(self) -> None:
        self.assertEqual(self.failed, [])
        self.assertEqual(len(self.resources), 20 + 30 + 30)

    def test_budget(self) -> None:
        most: dict[str, tuple[int, int]] = {}
        for target, key in self.resources:
            with self.subTest(target=target, key=key):
                n = (len(self.units(target, key)), len(self.samplers(target, key)))
                self.assertLessEqual(n[0], 16)
                self.assertLessEqual(n[1], 16)
                most[target] = max(most.get(target, (0, 0)), n)
        # Plan F10 section 1.4: 3 cubes, iblLut, 2 shadow atlases, the transmission target, 8 pairs, at T1 the SSAO target;
        # the samplers of the environment, the LUT, the shadow atlas and the transmission target, 8 of the pairs.
        self.assertEqual(most, {"glsl-es300": (15, 12), "glsl-es320": (16, 12), "wgsl": (16, 12)})


class RunTest(unittest.TestCase):
    def run_main(self, fake: FakeShaderc, out: Path, extra: list[str] | None = None) -> tuple[int, str]:
        shaderc = out.parent / "shaderc.exe"
        shaderc.write_bytes(b"")
        buf = io.StringIO()
        with redirect_stdout(buf), redirect_stderr(buf):
            rc = cs.main(["--out", str(out), "--shaderc", str(shaderc), "--jobs", "4"] + (extra or []), runner=fake)
        return rc, buf.getvalue()

    def test_all_ok_summary(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "ç ğ out"
            fake = FakeShaderc()
            rc, _ = self.run_main(fake, out)
            self.assertEqual(rc, 0)
            s = json.loads((out / "summary.json").read_text(encoding="utf-8"))
            # Plan F6 Task 4: 20 define sets per tier (dxbc 40): (6 x 20 + 40) x 2 entries = 320; msl 40 PENDING-CI.
            # Plan F6 Task 5: the two GLSL ES targets build 12 (no LAYER1): (4 x 20 + 2 x 12 + 40) x 2 = 288.
            # Plan F6 Task 7: 8 (no TRANS1 either): (4 x 20 + 2 x 8 + 40) x 2 = 272.
            # Plan F8 Task 7: + INST1: (4 x 30 + 8 + 12 + 50) x 2 = 380, msl 60.
            # Plan F10 Task 5: LAYER1 and TRANS1 for GLSL ES (packed slots): (5 x 30 + 20 + 50) x 2 = 440.
            self.assertEqual(s["total"], 440)
            self.assertEqual(s["ok"], 380)
            self.assertEqual(s["failed"], [])
            self.assertEqual(len(s["pendingCi"]), 60)
            self.assertTrue(all("msl" in p for p in s["pendingCi"]))
            self.assertIsInstance(s["msTotal"], (int, float))
            self.assertEqual(len(s["items"]), 440)
            self.assertEqual(s["items"][0]["bytes"], 10)
            # One output directory per (target, permutation): nothing overwritten.
            dirs = {c[c.index("--out") + 1] for c in fake.calls}
            self.assertEqual(len(dirs), 220)  # one per key: 5 x 30 + 20 + 50
            self.assertTrue(all("--validate" in c for c in fake.calls))

    def test_failure_exits_1_and_is_listed(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "out"
            fake = FakeShaderc(fail={("wgsl", "PSMain", "T1_SKIN0_MORPH0_UNLIT1_LAYER0_TRANS0_INST0")})
            rc, _ = self.run_main(fake, out)
            self.assertEqual(rc, 1)
            s = json.loads((out / "summary.json").read_text(encoding="utf-8"))
            self.assertEqual(len(s["failed"]), 1)
            self.assertEqual(s["failed"][0]["id"], "wgsl/T1_SKIN0_MORPH0_UNLIT1_LAYER0_TRANS0_INST0/PSMain")
            self.assertIn("dxc failed", s["failed"][0]["error"])
            self.assertEqual(s["ok"] + len(s["failed"]) + len(s["pendingCi"]), s["total"])

    def test_dxbc_path_is_passed_through(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            fake = FakeShaderc()
            rc, _ = self.run_main(fake, Path(d) / "out", ["--dxbc-path", "direct"])
            self.assertEqual(rc, 0)
            dxbc = [c for c in fake.calls if c[c.index("--target") + 1] == "dxbc"]
            self.assertTrue(dxbc)
            self.assertTrue(all(c[c.index("--dxbc-path") + 1] == "direct" for c in dxbc))

    def test_msl_platform_is_passed_to_msl_jobs_only_and_only_when_given(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            fake = FakeShaderc()
            rc, _ = self.run_main(fake, Path(d) / "out", ["--msl-platform", "ios"])
            self.assertEqual(rc, 0)
            for c in fake.calls:
                if c[c.index("--target") + 1] == "msl":
                    self.assertEqual(c[c.index("--msl-platform") + 1], "ios")
                else:
                    self.assertNotIn("--msl-platform", c)
            fake = FakeShaderc()
            self.assertEqual(self.run_main(fake, Path(d) / "out")[0], 0)
            self.assertFalse([c for c in fake.calls if "--msl-platform" in c])

    def test_missing_shaderc_exits_2(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            buf = io.StringIO()
            with redirect_stdout(buf), redirect_stderr(buf):
                rc = cs.main(["--out", str(Path(d) / "out"), "--shaderc", str(Path(d) / "no-shaderc.exe")],
                             runner=FakeShaderc())
            self.assertEqual(rc, 2)
            self.assertIn("tool not found: shaderc", buf.getvalue())

    def test_default_shaderc_is_the_newest_of_the_hosts_preset(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            repo = Path(d)
            made = {}
            for host, preset, exe in (("win32", "win-msvc", "shaderc.exe"), ("linux", "linux-clang", "shaderc")):
                self.assertIsNone(cs.default_shaderc(host, repo))
                for i, cfg in enumerate(("Debug", "Release")):
                    f = repo / "build" / preset / "tools" / "shaderc" / cfg / exe
                    f.parent.mkdir(parents=True)
                    f.write_bytes(b"")
                    os.utime(f, (1000 - i, 1000 - i))
                    made[host, cfg] = f
            for host in ("win32", "linux"):
                self.assertEqual(cs.default_shaderc(host, repo), made[host, "Debug"])


LIBRARY = REPO / "shaders" / "library.json"


class LibraryTest(unittest.TestCase):
    """Build step for the RHI (plan F2 Task 2): every shader of shaders/library.json, only the targets the
    RHI backends load, written to <out>/<shader>/<target>/<key>/ for ShaderLibrary."""

    def run_main(self, fake: FakeShaderc, out: Path, extra: list[str]) -> tuple[int, str]:
        shaderc = out.parent / "shaderc.exe"
        shaderc.write_bytes(b"")
        buf = io.StringIO()
        with redirect_stdout(buf), redirect_stderr(buf):
            rc = cs.main(["--out", str(out), "--shaderc", str(shaderc), "--jobs", "4"] + extra, runner=fake)
        return rc, buf.getvalue()

    def test_library_layout_and_target_filter(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "ç shaders"
            fake = FakeShaderc()
            rc, text = self.run_main(fake, out, ["--library", str(LIBRARY), "--targets", "spirv,dxbc"])
            self.assertEqual(rc, 0, text)
            s = json.loads((out / "summary.json").read_text(encoding="utf-8"))
            # pbr: spirv T2 x 20 + dxbc (T0 + T1) x 20 define sets, 2 entries (plan F6 Task 4; 8 before); triangle: 2 targets x 2 entries;
            # color_triangle: the same + its dxbc T0 variant (2 entries, plan F2 Task 7); textured: 2 x 2 + its
            # dxbc direct-path variant (2 entries); skybox (plan F2 Task 5): 2 x 2 + dxbc T0 variant (2);
            # ui/imgui (Task 6): 2 targets x 2 entries; plan F3 Task 5: ibl/{equirect_to_cube, prefilter_ggx,
            # prefilter_lambert, brdf_lut} 2 targets x 2 entries each (T1 / T2 only), ibl/background 2 x 2 + its dxbc
            # T0 variant (2). Plan F3 Task 7: test/depth_sample 2 targets x 4 entries + its dxbc T0 variant (4);
            # shadow: spirv T2 x 4 + dxbc (T0 + T1) x 4 define sets, 2 entries. Plan F5 Task 5: shadow/tile_clear
            # 2 targets x 2 entries + its dxbc T0 variant (2). Plan F6 Task 5: ibl/prefilter_ggx and ibl/brdf_lut gain
            # a PSCharlie entry (the sheen cube / LUT): + 2 targets x 2. Plan F6b Task 2, 2 targets each: test/compute_fill 2 entries, test/compute_probe 2
            # (its dxil / msl targets are filtered out here), test/buffer_view 5. Plan F6b Task 3: splat/splat and
            # splat/composite, 2 targets x 2 entries + the dxbc T0 variant (2) each. Plan F6b Task 4, 2 targets each:
            # splat/{splat_gpu 2, prepare 1, sort_count 1, sort_scan 3, sort_scatter 1} entries. Plan F8 Task 3:
            # post/tonemap_pass and post/upscale, 2 targets x 2 entries + the dxbc T0 variant (2) each. Plan F8 Task 5:
            # post/fxaa the same, post/taa and post/reactive 2 targets x 2 entries (T1 / T2 only). Task 6:
            # post/bloom_down and post/bloom_up, 2 targets x 2 entries + the dxbc T0 variant (2) each.
            # Plan F8 Task 7: INST1 adds 10 define sets to pbr and 2 to shadow, for spirv T2 and dxbc T1 each.
            # Plan F8 Task 8: shadow_merged, 2 targets x 2 entries. Task 10: post/ssao and post/ssao_blur, the same each.
            # Plan F9 Task 4: post/fsr1_easu and post/fsr1_rcas, 2 targets x 2 entries + the dxbc T0 variant (2) each.
            self.assertEqual(s["total"], 48 + 120 + 4 + 6 + 6 + 6 + 4 + 4 * 4 + 6 + 12 + 24 + 6 + 4 + 2 * (2 + 2 + 5) + 2 * 6 + 2 * 8 + 2 * 6 + 2 * 2 + 2 * 8 + 6 + 2 * 4 + 2 * 6 + 2 * 2 + 2 * 4 + 2 * 6)
            self.assertEqual(s["failed"], [])
            self.assertEqual({i["target"] for i in s["items"]}, {"spirv", "dxbc"})
            dirs = {Path(c[c.index("--out") + 1]).relative_to(out).as_posix() for c in fake.calls}
            self.assertIn("pbr/spirv/T2_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0", dirs)
            self.assertIn("pbr/dxbc/T1_SKIN1_MORPH1_UNLIT1_LAYER0_TRANS0_INST0", dirs)
            self.assertIn("pbr/dxbc/T0_SKIN0_MORPH0_UNLIT0_LAYER1_TRANS1_INST0", dirs)
            self.assertIn("color_triangle/dxbc/default-t0", dirs)
            self.assertIn("skybox/dxbc/default-t0", dirs)
            self.assertIn("triangle/spirv/default", dirs)
            self.assertIn("triangle/dxbc/default", dirs)
            self.assertIn("color_triangle/spirv/default", dirs)
            self.assertIn("textured/dxbc/default", dirs)
            self.assertIn("skybox/spirv/default", dirs)
            self.assertIn("imgui/dxbc/default", dirs)
            self.assertIn("prefilter_ggx/spirv/default", dirs)
            self.assertIn("background/dxbc/default-t0", dirs)
            self.assertIn("depth_sample/dxbc/default-t0", dirs)
            self.assertIn("shadow/spirv/T2_SKIN1_MORPH1_INST0", dirs)
            self.assertIn("shadow/dxbc/T0_SKIN0_MORPH0_INST0", dirs)
            self.assertIn("splat/spirv/default", dirs)
            self.assertIn("composite/dxbc/default-t0", dirs)
            self.assertIn("prepare/spirv/default", dirs)
            self.assertIn("sort_scan/dxbc/default", dirs)
            self.assertIn("compute_fill/dxbc/default", dirs)
            self.assertIn("compute_probe/spirv/default", dirs)
            self.assertIn("tile_clear/spirv/default", dirs)
            self.assertIn("tile_clear/dxbc/default-t0", dirs)
            self.assertIn("pbr/spirv/T2_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0/PSMain", {i["id"] for i in s["items"]})

    def test_library_totals_and_dxil_for_every_shader(self) -> None:
        # Plan F7 Task 1: every shader of the library has a dxil target with one key per T2 define set: the 12 files that
        # had none add 28 jobs to the F6 totals 406 / 358 / 0 / 48. A wrong total here means the plan's gate line changes.
        # Plan F6b's shaders (merged for F8) add 81 jobs, 14 of them msl. Plan F8 Task 3 adds 20, 4 of them msl, Task 5
        # 26, 6 of them msl, Task 6 20, 4 of them msl,
        # Task 7 (INST1) 132, 24 of them msl, Task 8 (shadow_merged) 8, 2 of them msl, Task 10 (ssao) 16,
        # 4 of them msl. Plan F10 Task 2 adds the web targets of the test shaders: 54 (5 x 3 targets with 2 or 4 entries:
        # 36; compute_fill, compute_probe and buffer_view 2 targets: 18). Task 5 adds 60: the LAYER1 / TRANS1 keys of pbr for
        # glsl-es300 (12) and glsl-es320 (18), 2 entries each. Task 6 adds the web targets of the other shaders, 146:
        # 14 shaders with 3 targets (12 with 2 entries, 2 with 3: 90); 6 with 2 targets and 2 entries (24), splat_gpu too (4),
        # the four compute shaders of the splat sort with 6 entries (12) and velocity with 4 keys (16).
        # Plan F13 Task 4 adds msl to the 14 files that had none: 35. Plan F9 Task 4 (fsr1_easu, fsr1_rcas) 20, 4 of them msl. Plan F11 Task 10c adds
        # the web targets of these two: 12.
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "lib"
            rc, text = self.run_main(FakeShaderc(), out, ["--library", str(LIBRARY)])
            self.assertEqual(rc, 0, text)
            s = json.loads((out / "summary.json").read_text(encoding="utf-8"))
            self.assertEqual((s["total"], s["ok"], len(s["failed"]), len(s["pendingCi"])), (1104, 949, 0, 155))
            self.assertEqual(sum(1 for i in s["items"] if i["target"] == "msl"), 155)
            by_shader: dict[str, dict[str, set[tuple[str, str]]]] = {}
            for i in s["items"]:
                by_shader.setdefault(i["shader"], {}).setdefault(i["target"], set()).add((i["entry"], i["key"]))
            self.assertEqual(len(by_shader), len(json.loads(LIBRARY.read_text(encoding="utf-8"))["shaders"]))
            for shader, targets in by_shader.items():
                with self.subTest(shader=shader):
                    self.assertEqual(targets.get("dxil"), targets["spirv"])  # D3D12 and Vulkan are both T2
                    self.assertEqual(targets.get("msl"), targets["spirv"])  # and Metal

    def test_every_library_shader_has_msl(self) -> None:
        # Plan F13 Task 4: the Metal backend loads every shader of the library, and its RHI tests those of the second list.
        for library in (LIBRARY, REPO / "tests" / "unit" / "rhi" / "shaders" / "library.json"):
            with self.subTest(library=library.relative_to(REPO).as_posix()):
                files = json.loads(library.read_text(encoding="utf-8"))["shaders"]
                self.assertEqual([f for f in files if "msl" not in cs.load_permutations(REPO / f)["targets"]], [])

    def test_shader_without_tier_axis_has_key_default(self) -> None:
        perms = cs.load_permutations(REPO / "shaders" / "test" / "triangle.permutations.json")
        jobs = cs.expand_jobs(perms)
        # Plan F10 Task 2: glsl-es300 is tier 0 and has the tier 0 key only.
        self.assertEqual({(j.target, j.key) for j in jobs},
                         {(t, "default") for t in ("dxil", "spirv", "dxbc", "msl", "glsl-es320", "wgsl")}
                         | {("glsl-es300", "default-t0")})
        self.assertEqual({j.shader for j in jobs}, {"triangle"})

    def test_dxbc_paths_build_a_direct_variant_with_its_own_key(self) -> None:
        # Plan F2 Task 4: textured.hlsl is also built on the direct DXBC path (key "default-direct"), so
        # the D3D11 RHI test can pair a cross VS with a direct PS and see the rejection.
        perms = cs.load_permutations(REPO / "shaders" / "test" / "textured.permutations.json")
        jobs = cs.expand_jobs(perms, library=True)
        dxbc = sorted((j.key, j.entry, j.dxbc_path) for j in jobs if j.target == "dxbc")
        self.assertEqual(dxbc, [("default", "PSMain", "cross"), ("default", "VSMain", "cross"),
                                ("default-direct", "PSMain", "direct"), ("default-direct", "VSMain", "direct")])
        self.assertEqual({j.key for j in jobs if j.target == "spirv"}, {"default"})
        direct = next(j for j in jobs if j.key == "default-direct")
        cmd = cs.command(Path("shaderc"), direct.source, direct, Path("out"), None)
        self.assertEqual(cmd[cmd.index("--dxbc-path") + 1], "direct")
        cross = next(j for j in jobs if j.target == "dxbc" and j.key == "default")
        # A per-target path wins over the run's --dxbc-path.
        cmd = cs.command(Path("shaderc"), cross.source, cross, Path("out"), "direct")
        self.assertEqual(cmd[cmd.index("--dxbc-path") + 1], "cross")

    def test_tier0_variant_builds_a_t0_key_with_tier_0(self) -> None:
        # Plan F2 Task 7: a shader without a TIER axis can add a dxbc T0 variant (key "<key>-t0", TIER=0, so
        # shaderc emits SM 4.0 for D3D11 FL10_x); the "default" outputs stay SM 5.0 and unchanged.
        perms = cs.load_permutations(REPO / "shaders" / "test" / "color_triangle.permutations.json")
        jobs = cs.expand_jobs(perms, library=True)
        dxbc = sorted((j.key, j.entry, tuple(j.defines.items())) for j in jobs if j.target == "dxbc")
        self.assertEqual(dxbc, [("default", "PSMain", ()), ("default", "VSMain", ()),
                                ("default-t0", "PSMain", (("TIER", "0"),)),
                                ("default-t0", "VSMain", (("TIER", "0"),))])
        self.assertEqual({j.key for j in jobs if j.target == "spirv"}, {"default"})
        t0 = next(j for j in jobs if j.key == "default-t0")
        cmd = cs.command(Path("shaderc"), t0.source, t0, Path("out"), None)
        self.assertEqual(cmd[cmd.index("--define") + 1], "TIER=0")
        self.assertEqual(t0.out_dir(Path("o")).as_posix(), "o/color_triangle/dxbc/default-t0")

    def test_glsl_es300_without_a_tier_axis_builds_the_t0_key_only(self) -> None:
        # Plan F10 Task 2: every tier 0 device loads "<key>-t0" (engine/rhi tierKey), and glsl-es300 has no other device.
        perms = cs.load_permutations(REPO / "shaders" / "test" / "color_triangle.permutations.json")
        jobs = [j for j in cs.expand_jobs(perms, ["glsl-es300", "glsl-es320", "wgsl"], library=True)]
        self.assertEqual([(j.target, j.key, j.entry, j.defines) for j in jobs],
                         [("glsl-es300", "default-t0", "PSMain", {"TIER": "0"}),
                          ("glsl-es300", "default-t0", "VSMain", {"TIER": "0"}),
                          ("glsl-es320", "default", "PSMain", {}), ("glsl-es320", "default", "VSMain", {}),
                          ("wgsl", "default", "PSMain", {}), ("wgsl", "default", "VSMain", {})])
        # With a TIER axis the key names the tier: no suffix.
        pbr = cs.expand_jobs(cs.load_permutations(PERMS), ["glsl-es300"])
        self.assertTrue(all(j.key.startswith("T0_") and not j.key.endswith("-t0") for j in pbr))

    def test_test_shaders_have_the_web_targets(self) -> None:
        # Plan F10 Task 2: the shaders of the RHI suites. Compute and storage buffers need tier 1.
        web = {"glsl-es300", "glsl-es320", "wgsl"}
        tier1 = {"compute_fill", "compute_probe", "buffer_view", "dynamic_buffer"}
        one_backend = {"root_args", "sampler_tables", "stage_index"}  # D3D12, D3D12, Metal
        native_code = {"foreign_test", "upscale_pattern"}  # plan F9: foreign libraries, which the web backends do not have
        seen = set()
        for folder in ("shaders/test", "tests/unit/rhi/shaders"):
            for file in (REPO / folder).glob("*.permutations.json"):
                shader = file.name.removesuffix(".permutations.json")
                seen.add(shader)
                with self.subTest(shader=shader):
                    want = set() if shader in one_backend | native_code else web - {"glsl-es300"} if shader in tier1 else web
                    self.assertEqual(set(cs.load_permutations(file)["targets"]) & web, want)
        self.assertLessEqual(tier1 | one_backend | native_code | {"triangle", "color_triangle", "textured", "skybox", "depth_sample"}, seen)

    def test_web_targets_of_the_whole_library(self) -> None:
        # Plan F10 Task 6, its table: which shader has which web target. Every shader of the library is in one row. The key
        # of glsl-es300 is that of tier 0, the keys of the others are those of tier 1.
        every = ("glsl-es300", "glsl-es320", "wgsl")
        tier1 = ("glsl-es320", "wgsl")  # storage buffers, compute or a tier 1 feature
        rows = {
            every: "pbr shadow triangle color_triangle textured skybox depth_sample imgui background brdf_lut "
                   "equirect_to_cube prefilter_ggx prefilter_lambert tile_clear bloom_down bloom_up fxaa tonemap_pass "
                   "upscale fsr1_easu fsr1_rcas composite splat",
            tier1: "reactive ssao ssao_blur taa camera velocity shadow_merged prepare sort_count sort_scan sort_scatter "
                   "splat_gpu compute_fill compute_probe buffer_view",
        }
        want = {shader: targets for targets, names in rows.items() for shader in names.split()}
        emitted: dict[str, dict[str, set[tuple[str, str, str]]]] = {}
        tiered = set()
        for perms in cs.load_library(LIBRARY):
            jobs = cs.expand_jobs(perms, library=True)
            if "TIER" in perms["axes"]:
                tiered.add(jobs[0].shader)
            for j in jobs:
                emitted.setdefault(j.shader, {}).setdefault(j.target, set()).add((j.entry, j.key, j.defines.get("TIER")))
        self.assertEqual(set(emitted), set(want))
        for shader, targets in emitted.items():
            with self.subTest(shader=shader):
                self.assertEqual(tuple(sorted(set(targets) & set(every))), want[shader])
                if shader not in tiered:
                    base = {entry for entry, _, _ in targets["spirv"]}
                    self.assertEqual({t: targets[t] for t in want[shader]},
                                     {t: {(e, "default-t0", "0") if t == "glsl-es300" else (e, "default", None) for e in base}
                                      for t in want[shader]})
                    continue
                for t in want[shader]:
                    self.assertEqual({tier for _, _, tier in targets[t]}, {"0" if t == "glsl-es300" else "1"})
                    # The keys of D3D11, which has both tiers.
                    self.assertEqual(targets[t], {k for k in targets["dxbc"] if k[2] == ("0" if t == "glsl-es300" else "1")})

    def test_tier0_variant_is_checked(self) -> None:
        base = json.loads((REPO / "shaders" / "test" / "color_triangle.permutations.json").read_text(encoding="utf-8"))
        bad = json.loads(json.dumps(base))
        bad["targets"]["spirv"]["tier0Variant"] = True
        with self.assertRaisesRegex(ValueError, "tier0Variant"):
            cs.check_permutations(bad)
        tiered = json.loads(PERMS.read_text(encoding="utf-8"))
        tiered["targets"]["dxbc"]["tier0Variant"] = True
        with self.assertRaisesRegex(ValueError, "tier0Variant"):
            cs.check_permutations(tiered)

    def test_dxbc_paths_are_checked(self) -> None:
        base = json.loads((REPO / "shaders" / "test" / "textured.permutations.json").read_text(encoding="utf-8"))
        bad = json.loads(json.dumps(base))
        bad["targets"]["dxbc"]["dxbcPaths"] = ["cross", "sideways"]
        with self.assertRaisesRegex(ValueError, "dxbcPaths"):
            cs.check_permutations(bad)
        bad = json.loads(json.dumps(base))
        bad["targets"]["spirv"]["dxbcPaths"] = ["cross"]
        with self.assertRaisesRegex(ValueError, "dxbcPaths"):
            cs.check_permutations(bad)

    def test_unknown_target_filter_is_usage_error(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            rc, text = self.run_main(FakeShaderc(), Path(d) / "out", ["--library", str(LIBRARY), "--targets", "hlsl"])
            self.assertEqual(rc, 2)
            self.assertIn("unknown target", text)


if __name__ == "__main__":
    unittest.main()
