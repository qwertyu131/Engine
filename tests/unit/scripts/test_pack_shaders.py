"""scripts/pack_shaders.py (plan F5 Task 4): byte-reproducible .shaderpack output, entries sorted by
(shader, entry, key), the K-A budget (a fake 65-key shader exits 1), and the v1 layout read back by an independent
parser here (header, entry table, string table, blob + reflection + FNV-1a 64).

Run: python -m unittest tests.unit.scripts.test_pack_shaders
"""
from __future__ import annotations

import contextlib
import hashlib
import importlib.util
import io
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load():
    spec = importlib.util.spec_from_file_location("pack_shaders", REPO / "scripts" / "pack_shaders.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["pack_shaders"] = mod
    spec.loader.exec_module(mod)
    return mod


ps = _load()


EXTENSIONS = {"spirv": "spv", "msl": "metal"}  # of shaderc; the others: the target name


def fake_library(root: Path, shaders: dict[str, list[str]], target: str = "spirv", status: str = "ok") -> None:
    """A compile_shaders --library output: per shader its keys, entries VSMain + PSMain, summary.json in shuffled
    order (the pack must sort)."""
    items = []
    for shader, keys in shaders.items():
        for key in keys:
            for entry, stage in (("VSMain", "vs"), ("PSMain", "fs")):
                rel = f"{shader}/{target}/{key}/{shader}.{entry}.{target}.{EXTENSIONS.get(target, target)}"
                p = root / rel
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_bytes(f"blob {shader} {entry} {key}".encode() * 3)
                p.with_name(p.name[: -len(p.suffix)] + ".refl.json").write_text(
                    json.dumps({"stage": stage, "entry": entry, "target": target, "resources": [],
                                "vertexInputs": []}), encoding="utf-8")
                items.append({"id": f"{shader}/{target}/{key}/{entry}", "target": target, "entry": entry,
                              "stage": stage, "key": key, "shader": shader, "status": status, "output": rel})
    items.reverse()
    (root / "summary.json").write_text(json.dumps({"items": items}), encoding="utf-8")


def parse(data: bytes) -> dict:
    magic, version, count, target, sto, size = struct.unpack_from("<8sIIIIQ", data, 0)
    assert magic == b"ENGSPACK" and version == 1 and size == len(data) and sto == 32 + 48 * count
    entries = []
    for i in range(count):
        sn, en, kn, stage, bo, bs, ro, rs, res = struct.unpack_from("<IIIIQQQII", data, 32 + 48 * i)
        assert res == 0 and ro == bo + bs and bo % 8 == 0

        def name(off: int) -> str:
            end = data.index(b"\0", sto + off)
            return data[sto + off:end].decode("utf-8")

        blob, refl = data[bo:bo + bs], data[ro:ro + rs]
        (check,) = struct.unpack_from("<Q", data, ro + rs)
        assert check == ps.fnv1a64(blob + refl)
        entries.append({"shader": name(sn), "entry": name(en), "key": name(kn), "stage": stage, "blob": blob,
                        "refl": refl})
    return {"target": target, "entries": entries}


class PackShaders(unittest.TestCase):
    def run_main(self, args: list[str]) -> tuple[int, str, str]:
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = ps.main(args)
        return code, out.getvalue(), err.getvalue()

    def test_reproducible_and_sorted(self):
        with tempfile.TemporaryDirectory() as tmp:
            lib = Path(tmp) / "lib ç"
            fake_library(lib, {"pbr": ["T2_SKIN1_MORPH0_UNLIT0", "T2_SKIN0_MORPH0_UNLIT0"], "background": ["default"]})
            code, out, err = self.run_main(["--in", str(lib), "--out", str(Path(tmp) / "a"), "--targets", "spirv"])
            self.assertEqual(code, 0, err)
            self.assertIn("pack spirv: 6 entries, 3 keys, ", out)
            code, _, err = self.run_main(["--in", str(lib), "--out", str(Path(tmp) / "b"), "--targets", "spirv"])
            self.assertEqual(code, 0, err)
            a = (Path(tmp) / "a" / "spirv.shaderpack").read_bytes()
            b = (Path(tmp) / "b" / "spirv.shaderpack").read_bytes()
            self.assertEqual(hashlib.sha256(a).hexdigest(), hashlib.sha256(b).hexdigest())
            p = parse(a)
            self.assertEqual(p["target"], 0)
            keys = [(e["shader"], e["entry"], e["key"]) for e in p["entries"]]
            self.assertEqual(keys, sorted(keys))
            self.assertEqual(keys[0], ("background", "PSMain", "default"))
            first = next(e for e in p["entries"] if e["key"] == "T2_SKIN1_MORPH0_UNLIT0" and e["entry"] == "VSMain")
            self.assertEqual(first["blob"], b"blob pbr VSMain T2_SKIN1_MORPH0_UNLIT0" * 3)
            self.assertEqual(first["stage"], 0)
            self.assertEqual(json.loads(first["refl"])["entry"], "VSMain")

    def test_budget_65_keys_exits_1(self):
        with tempfile.TemporaryDirectory() as tmp:
            lib = Path(tmp) / "lib"
            fake_library(lib, {"big": [f"K{i:03d}" for i in range(65)], "ok": ["default"]}, target="dxbc")
            code, _, err = self.run_main(["--in", str(lib), "--out", str(Path(tmp) / "o"), "--targets", "dxbc"])
            self.assertEqual(code, 1)
            self.assertIn("dxbc big: 65 permutation keys > 64 (K-A)", err)
            self.assertFalse((Path(tmp) / "o" / "dxbc.shaderpack").exists())
            fake_library(lib, {"big": [f"K{i:03d}" for i in range(64)]}, target="dxbc")
            code, _, err = self.run_main(["--in", str(lib), "--out", str(Path(tmp) / "o"), "--targets", "dxbc"])
            self.assertEqual(code, 0, err)  # 64 is inside the budget
            self.assertEqual(parse((Path(tmp) / "o" / "dxbc.shaderpack").read_bytes())["target"], 1)

    def test_budget_line_per_target(self):
        # plan F6 Task 1 (F5 carry-over): one line per target with the largest key count and its shader
        with tempfile.TemporaryDirectory() as tmp:
            lib = Path(tmp) / "lib"
            fake_library(lib, {"pbr": [f"T2_K{i:02d}" for i in range(20)], "shadow": [f"T2_S{i}" for i in range(8)],
                               "background": ["default"]})
            code, out, err = self.run_main(["--in", str(lib), "--out", str(Path(tmp) / "o"), "--targets", "spirv"])
            self.assertEqual(code, 0, err)
            self.assertIn("budget spirv: max 20 keys (pbr) <= 64", out.splitlines())
            fake_library(lib, {"a": ["k1", "k2"], "b": ["k1", "k2"]}, target="dxbc")
            code, out, err = self.run_main(["--in", str(lib), "--out", str(Path(tmp) / "o"), "--targets", "dxbc"])
            self.assertEqual(code, 0, err)
            self.assertIn("budget dxbc: max 2 keys (a) <= 64", out.splitlines())  # a tie names the first shader

    def test_dxil_target(self):
        # plan F7 Task 1: a new value of the existing v1 target field; the K-A budget line of the D3D12 pack
        self.assertEqual(ps.TARGETS["dxil"], 2)
        self.assertEqual(ps.VERSION, 1)
        with tempfile.TemporaryDirectory() as tmp:
            lib = Path(tmp) / "lib"
            fake_library(lib, {"pbr": [f"T2_K{i:02d}" for i in range(20)], "shadow": [f"T2_S{i}" for i in range(4)]},
                         target="dxil")
            code, out, err = self.run_main(["--in", str(lib), "--out", str(Path(tmp) / "o"), "--targets", "dxil"])
            self.assertEqual(code, 0, err)
            self.assertIn("budget dxil: max 20 keys (pbr) <= 64", out.splitlines())
            self.assertEqual(parse((Path(tmp) / "o" / "dxil.shaderpack").read_bytes())["target"], 2)

    def test_web_targets(self):
        # plan F10 Task 2: the pack ids of engine/rhi/ShaderLibrary.cpp; plan F13 Task 4: msl
        self.assertEqual(ps.TARGETS, {"spirv": 0, "dxbc": 1, "dxil": 2, "wgsl": 3, "glsl-es300": 4, "glsl-es320": 5, "msl": 6})
        self.assertEqual(ps.VERSION, 1)
        for target, pack_id in (("wgsl", 3), ("glsl-es300", 4), ("glsl-es320", 5)):
            with self.subTest(target=target), tempfile.TemporaryDirectory() as tmp:
                lib = Path(tmp) / "lib"
                fake_library(lib, {"tri": ["default"]}, target=target)
                code, _, err = self.run_main(["--in", str(lib), "--out", str(Path(tmp) / "o"), "--targets", target])
                self.assertEqual(code, 0, err)
                self.assertEqual(parse((Path(tmp) / "o" / f"{target}.shaderpack").read_bytes())["target"], pack_id)

    def test_msl_packs_the_metallib_next_to_the_text(self):
        # plan F13 Task 4: shaderc writes MSL text ("pendingCi", only Apple's compiler checks it); the pack holds what
        # scripts/build_metallib.py makes of it.
        with tempfile.TemporaryDirectory() as tmp:
            lib, args = Path(tmp) / "lib", ["--in", str(Path(tmp) / "lib"), "--out", str(Path(tmp) / "o"), "--targets", "msl"]
            fake_library(lib, {"tri": ["default"]}, target="msl", status="pendingCi")
            texts = sorted(lib.rglob("*.metal"))
            self.assertEqual(len(texts), 2)
            texts[0].with_suffix(".metallib").write_bytes(b"MTLB PSMain")
            code, _, err = self.run_main(args)
            self.assertEqual(code, 2)
            self.assertIn("tri/msl/default/tri.VSMain.msl.metallib missing: run scripts/build_metallib.py on macOS", err)
            self.assertFalse((Path(tmp) / "o" / "msl.shaderpack").exists())
            texts[1].with_suffix(".metallib").write_bytes(b"MTLB VSMain")
            code, out, err = self.run_main(args)
            self.assertEqual(code, 0, err)
            self.assertIn("pack msl: 2 entries, 1 keys, ", out)
            p = parse((Path(tmp) / "o" / "msl.shaderpack").read_bytes())
            self.assertEqual(p["target"], 6)
            self.assertEqual([e["blob"] for e in p["entries"]], [b"MTLB PSMain", b"MTLB VSMain"])

    def test_usage_errors(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertEqual(self.run_main(["--in", tmp, "--out", tmp])[0], 2)  # no summary.json
            self.assertEqual(self.run_main(["--in", tmp, "--out", tmp, "--targets", "hlsl"])[0], 2)
            self.assertEqual(self.run_main(["--out", tmp])[0], 2)

    def test_build_pack_rejects_duplicates_and_long_names(self):
        e = ps.Entry("s", "VSMain", "k", 0, b"x", b"{}")
        with self.assertRaises(ps.PackError):
            ps.build_pack("spirv", [e, e])
        with self.assertRaises(ps.PackError):
            ps.build_pack("spirv", [ps.Entry("s" * 256, "VSMain", "k", 0, b"x", b"{}")])
        self.assertEqual(len(ps.build_pack("spirv", [])), 32)


if __name__ == "__main__":
    unittest.main()
