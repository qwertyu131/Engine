"""scripts/shader_digest.py (plan F10 Task 2): the guard of the shader outputs that exist before the web targets. A blob or a
known reflection field that differs is "changed" (exit 1), as is an output that is gone ("missing"); a new output and a new
reflection field are neither.

Run: python -m unittest tests.unit.scripts.test_shader_digest
"""
from __future__ import annotations

import contextlib
import importlib.util
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load():
    spec = importlib.util.spec_from_file_location("shader_digest", REPO / "scripts" / "shader_digest.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["shader_digest"] = mod
    spec.loader.exec_module(mod)
    return mod


sd = _load()

RESOURCE = {"name": "Frame", "kind": "cbuffer", "space": 0, "index": 0, "arraySize": 1, "sizeBytes": 64,
            "targetBinding": {"set": 0, "binding": 0}}


class ShaderDigest(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.lib = Path(tmp.name) / "lib ç"
        self.file = Path(tmp.name) / "out" / "digest.json"
        self.items: list[dict] = []
        for target, ext in (("spirv", "spv"), ("dxbc", "dxbc"), ("dxil", "dxil")):
            for entry in ("VSMain", "PSMain"):
                self.add("tri", target, "default", entry, ext)
        self.run_main("--targets", "spirv,dxbc,dxil", "--write", str(self.file), expect=0)

    def add(self, shader: str, target: str, key: str, entry: str, ext: str, status: str = "ok") -> Path:
        rel = f"{shader}/{target}/{key}/{shader}.{entry}.{target}.{ext}"
        blob = self.lib / rel
        blob.parent.mkdir(parents=True, exist_ok=True)
        blob.write_bytes(rel.encode())
        self.refl(blob).write_text(json.dumps({"entry": entry, "stage": "vs", "target": target, "pushConstants": None,
                                               "resources": [RESOURCE], "vertexInputs": []}), encoding="utf-8")
        self.items.append({"shader": shader, "target": target, "key": key, "entry": entry, "status": status, "output": rel})
        self.write_summary()
        return blob

    def write_summary(self) -> None:
        (self.lib / "summary.json").write_text(json.dumps({"items": self.items, "msTotal": 1.0}), encoding="utf-8")

    @staticmethod
    def refl(blob: Path) -> Path:
        return blob.with_name(blob.name[: -len(blob.suffix)] + ".refl.json")

    def run_main(self, *args: str, expect: int) -> str:
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            code = sd.main(["--dir", str(self.lib), *args])
        self.assertEqual(code, expect, out.getvalue())
        return out.getvalue()

    def check(self, *args: str, expect: int) -> str:
        return self.run_main("--check", str(self.file), *args, expect=expect)

    def blob(self) -> Path:
        return self.lib / "tri/spirv/default/tri.VSMain.spirv.spv"

    def test_unchanged(self) -> None:
        out = self.check(expect=0)
        self.assertIn("6 checked (dxbc 2, dxil 2, spirv 2), 0 changed, 0 missing, 0 added", out)
        # Nothing of the machine is in the file: the same tree elsewhere gives the same bytes.
        self.assertNotIn(str(self.lib.name), self.file.read_text(encoding="utf-8"))

    def test_changed_blob_is_named(self) -> None:
        self.blob().write_bytes(b"other")
        out = self.check(expect=1)
        self.assertIn("changed: tri/spirv/default/VSMain (blob)", out)
        self.assertIn("1 changed", out)
        self.assertIn("0 changed", self.check("--targets", "dxil", expect=0))

    def test_reflection_ignores_layout_and_new_fields_only(self) -> None:
        refl = self.refl(self.blob())
        j = json.loads(refl.read_text(encoding="utf-8"))
        j["resources"][0]["glslBlock"] = 3
        j["resources"][0]["dim"] = "2d"
        j["newField"] = 1
        refl.write_text(json.dumps(j, indent=4), encoding="utf-8")
        self.check(expect=0)
        j["resources"][0]["targetBinding"]["binding"] = 1
        refl.write_text(json.dumps(j), encoding="utf-8")
        self.assertIn("changed: tri/spirv/default/VSMain (reflection)", self.check(expect=1))

    def test_missing_fails_and_added_does_not(self) -> None:
        self.add("tri", "spirv", "k2", "VSMain", "spv")
        self.assertIn("0 missing, 1 added", self.check(expect=0))
        self.items = [i for i in self.items if i["entry"] != "PSMain" or i["target"] != "dxil"]
        self.write_summary()
        self.assertIn("missing: tri/dxil/default/PSMain", self.check(expect=1))

    def test_failed_item_is_missing(self) -> None:
        self.items[0]["status"] = "failed"
        self.write_summary()
        self.assertIn("1 missing", self.check(expect=1))

    def test_a_target_without_a_record_is_an_error(self) -> None:
        self.add("tri", "wgsl", "default", "VSMain", "wgsl")
        self.assertIn("no digests for: wgsl", self.check("--targets", "wgsl", expect=2))

    def test_write_of_one_target_keeps_the_others(self) -> None:
        self.add("tri", "msl", "default", "VSMain", "metal", status="pendingCi")
        before = json.loads(self.file.read_text(encoding="utf-8"))["targets"]
        self.run_main("--targets", "msl", "--write", str(self.file), expect=0)
        after = json.loads(self.file.read_text(encoding="utf-8"))["targets"]
        self.assertEqual(set(after), {"spirv", "dxbc", "dxil", "msl"})
        self.assertEqual({t: after[t] for t in before}, before)
        # Without --targets: the targets that the shader build of every tree makes. msl is checked when it is named.
        self.assertIn("6 checked", self.check(expect=0))
        self.assertIn("not checked: msl", self.check(expect=0))
        self.assertIn("1 checked (msl 1)", self.check("--targets", "msl", expect=0))

    def test_usage(self) -> None:
        self.run_main(expect=2)
        self.run_main("--check", str(self.file) + ".no", expect=2)
        self.run_main("--targets", "msl", "--write", str(self.file), expect=2)  # no output of that target
        self.blob().unlink()
        self.assertIn("tri.VSMain.spirv.spv", self.check(expect=2))  # summary.json lists it


if __name__ == "__main__":
    unittest.main()
