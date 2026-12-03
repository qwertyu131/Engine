"""scripts/make_f05_assets.py (plan F5 Task 2): the committed settings fixtures under tests/assets/f05 are exactly what
the script writes (--check), byte-exact (a git checkout must not normalise their line ends), and each Review Focus 1
ini kind has its fixture.

Run: python -m unittest tests.unit.scripts.test_make_f05_assets
"""
from __future__ import annotations

import importlib.util
import subprocess
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load():
    spec = importlib.util.spec_from_file_location("make_f05_assets", REPO / "scripts" / "make_f05_assets.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["make_f05_assets"] = mod
    spec.loader.exec_module(mod)
    return mod


mk = _load()
BAD = REPO / "tests" / "assets" / "f05" / "bad"


class Fixtures(unittest.TestCase):
    def test_committed_fixtures_are_fresh(self):
        self.assertEqual(mk.main(["--check"]), 0, "run python scripts/make_f05_assets.py")

    def test_review_focus_1_ini_kinds(self):
        b = {p.name: p.read_bytes() for p in BAD.glob("*.ini")}
        self.assertTrue(b["bom.ini"].startswith(b"\xef\xbb\xbf"))
        self.assertIn(b"\r\n", b["crlf.ini"])
        self.assertFalse(b["no_final_newline.ini"].endswith(b"\n"))
        self.assertIn(b"\x00", b["nul_byte.ini"])
        with self.assertRaises(UnicodeDecodeError):
            b["bad_utf8.ini"].decode("utf-8")
        self.assertIn(b"[SystemSettings\n", b["unterminated_section.ini"])
        self.assertEqual(max(len(line) for line in b["long_line.ini"].split(b"\n")), 10_000)
        self.assertEqual(b["duplicate_keys.ini"].count(b"r.Test.Int="), 2)
        self.assertEqual(set(b), set(mk.bad_fixtures()))

    def test_review_focus_1_pack_kinds(self):
        # plan F5 Task 4: one hostile .shaderpack per Review Focus 1 pack item, derived from the valid tiny pack
        packs = {p.name: p.read_bytes() for p in BAD.glob("*.shaderpack")}
        self.assertEqual(set(packs), set(mk.pack_fixtures()))
        tiny = (BAD.parent / "pack" / "tiny.shaderpack").read_bytes()
        self.assertEqual(tiny[:8], b"ENGSPACK")
        self.assertEqual(int.from_bytes(tiny[24:32], "little"), len(tiny))
        for kind in ("truncated_header", "truncated", "bad_magic", "bad_version", "offset_past_end", "size_past_end",
                     "overlap", "count_2_31", "name_unterminated", "name_too_long", "duplicate", "checksum"):
            self.assertIn(kind + ".shaderpack", packs)
        self.assertEqual(int.from_bytes(packs["count_2_31.shaderpack"][12:16], "little"), 1 << 31)
        self.assertLess(len(packs["truncated.shaderpack"]), len(tiny))

    def test_no_windows_reserved_names(self):
        # "nul.ini" cannot be checked out on Windows (NUL, CON, PRN, AUX, COM1.., LPT1.. with any extension)
        reserved = {"con", "prn", "aux", "nul"} | {f"com{i}" for i in range(10)} | {f"lpt{i}" for i in range(10)}
        for path in mk.fixtures():
            self.assertNotIn(path.name.split(".")[0].lower(), reserved, path.name)

    def test_fixtures_are_binary_in_git(self):
        # .gitattributes must mark tests/assets/f05 as -text, or a checkout could rewrite CRLF / LF
        out = subprocess.run(["git", "-C", str(REPO), "check-attr", "text", "--", "tests/assets/f05/bad/crlf.ini"],
                             capture_output=True, text=True)
        self.assertEqual(out.returncode, 0, out.stderr)
        self.assertIn("text: unset", out.stdout)


if __name__ == "__main__":
    unittest.main()
