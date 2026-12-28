"""scripts/make_f17_assets.py (plan F17 Task 3): the committed sound fixtures are what the script writes, the encoded ones have
the hashes that it names, and --check sees a changed, a missing and a foreign file.

Run: python -m unittest tests.unit.scripts.test_make_f17_assets
"""
from __future__ import annotations

import contextlib
import importlib.util
import io
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parents[3]


def _load():
    spec = importlib.util.spec_from_file_location("make_f17_assets", REPO / "scripts" / "make_f17_assets.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["make_f17_assets"] = mod
    spec.loader.exec_module(mod)
    return mod


mk = _load()


class Fixtures(unittest.TestCase):
    def test_committed_fixtures_are_fresh(self):
        self.assertEqual(mk.main(["--check"]), 0, "run python scripts/make_f17_assets.py")

    def test_check_sees_a_bad_file(self):
        wanted = mk.fixtures()
        for name, change in (("tone.flac", lambda f: f.write_bytes(f.read_bytes()[:-1] + b"\0")),
                             ("tone.ogg", lambda f: f.write_bytes(b"OggS")),
                             ("values_u8.wav", Path.unlink),
                             ("other.wav", lambda f: f.write_bytes(b"RIFF"))):
            with self.subTest(name), tempfile.TemporaryDirectory() as directory:
                copy = Path(directory) / "f17"
                shutil.copytree(mk.OUT, copy)
                change(copy / name)
                text = io.StringIO()
                with mock.patch.object(mk, "OUT", copy), mock.patch.object(mk, "fixtures", return_value=wanted), \
                        contextlib.redirect_stderr(text):
                    self.assertEqual(mk.main(["--check"]), 1)
                self.assertEqual(text.getvalue().count("\n"), 1)
                self.assertTrue(text.getvalue().startswith(name + ": "))

    def test_flac_checksums(self):
        # The check values of the two CRCs for the text 123456789 (CRC-8 0xF4, CRC-16/BUYPASS 0xFEE8).
        self.assertEqual(mk.crc(b"123456789", 8, 0x07), 0xF4)
        self.assertEqual(mk.crc(b"123456789", 16, 0x8005), 0xFEE8)


if __name__ == "__main__":
    unittest.main()
