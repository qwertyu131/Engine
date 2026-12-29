"""Tests for scripts/compare_trees.py (stdlib unittest).

Run: python -m unittest discover tests   (or: python -m unittest tests/unit/scripts/test_compare_trees.py)
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SCRIPT = REPO / "scripts" / "compare_trees.py"
FILES = {"pbr/spirv/T1/pbr.VSMain.spirv.spv": b"\x03\x02\x23\x07", "pbr/spirv/T1/pbr.VSMain.spirv.refl.json": b"{}\n",
         "ü ğ/a.bin": b"a"}


class CompareTreesTest(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory(prefix="eng-trees-")
        self.addCleanup(tmp.cleanup)
        self.a, self.b = Path(tmp.name) / "a", Path(tmp.name) / "b"
        for root in (self.a, self.b):
            for name, data in FILES.items():
                self.put(root, name, data)

    @staticmethod
    def put(root: Path, name: str, data: bytes) -> None:
        (root / name).parent.mkdir(parents=True, exist_ok=True)
        (root / name).write_bytes(data)

    def run_script(self, *extra: str) -> tuple[int, str]:
        p = subprocess.run([sys.executable, str(SCRIPT), str(self.a), str(self.b), *extra], capture_output=True)
        return p.returncode, (p.stdout + p.stderr).decode("utf-8")

    def test_equal_trees(self) -> None:
        rc, out = self.run_script()
        self.assertEqual(rc, 0, out)
        self.assertIn("3 of 3 files equal: 0 different, 0 missing", out)

    def test_one_changed_byte_names_the_file(self) -> None:
        self.put(self.b, "ü ğ/a.bin", b"b")
        rc, out = self.run_script()
        self.assertEqual(rc, 1, out)
        self.assertIn("different: ü ğ/a.bin", out)
        self.assertIn("2 of 3 files equal: 1 different, 0 missing", out)

    def test_a_file_in_one_tree_only_is_missing_in_either_direction(self) -> None:
        (self.b / "ü ğ/a.bin").unlink()
        self.put(self.b, "new.spv", b"x")
        rc, out = self.run_script()
        self.assertEqual(rc, 1, out)
        self.assertIn(f"missing in {self.b}: ü ğ/a.bin", out)
        self.assertIn(f"missing in {self.a}: new.spv", out)
        self.assertIn("2 of 4 files equal: 0 different, 2 missing", out)

    def test_run_records_at_the_root_are_not_compared_and_named(self) -> None:
        # compile_shaders.py writes its times and the path of shaderc into <out>/summary.json.
        self.put(self.a, "summary.json", b"1")
        self.put(self.b, "summary.json", b"2")
        rc, out = self.run_script()
        self.assertEqual(rc, 0, out)
        self.assertIn("not compared: summary.json", out)
        self.put(self.a, "pbr/summary.json", b"1")  # only the one at the root
        self.put(self.b, "pbr/summary.json", b"2")
        self.assertEqual(self.run_script()[0], 1)

    def test_an_empty_or_absent_tree_is_an_error_not_equality(self) -> None:
        empty = self.a.parent / "empty"
        empty.mkdir()
        self.a = self.b = empty
        rc, out = self.run_script()
        self.assertEqual(rc, 2, out)
        self.assertIn("no files", out)
        self.a = empty / "absent"
        self.assertEqual(self.run_script()[0], 2)


if __name__ == "__main__":
    unittest.main()
