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

    def test_reference_scene(self):
        # plan F5 Task 5 (spec K-E): Sponza + 10 skinned Fox copies + 64 point lights + 1 directional, glTF camera 0
        import json
        path = REPO / "tests" / "assets" / "f05" / "reference_scene.gltf"
        doc = json.loads(path.read_text(encoding="utf-8"))
        lights = doc["extensions"]["KHR_lights_punctual"]["lights"]
        self.assertEqual(sum(1 for lt in lights if lt["type"] == "point"), 64)
        self.assertEqual(sum(1 for lt in lights if lt["type"] == "directional"), 1)
        self.assertTrue(all(lt.get("range") == 6.0 for lt in lights if lt["type"] == "point"))
        self.assertEqual(len({tuple(lt["color"]) for lt in lights if lt["type"] == "point"}), 4)
        used = [n["extensions"]["KHR_lights_punctual"]["light"] for n in doc["nodes"]
                if "KHR_lights_punctual" in n.get("extensions", {})]
        self.assertEqual(sorted(used), list(range(65)))
        for n in doc["nodes"]:
            if "KHR_lights_punctual" in n.get("extensions", {}) and \
                    lights[n["extensions"]["KHR_lights_punctual"]["light"]]["type"] == "point":
                self.assertAlmostEqual(n["translation"][1], 1.5)
        self.assertEqual(len(doc["skins"]), 10)
        self.assertEqual(len(doc["animations"]), 10)  # each copy's Survey: the default set (no overlap) has 10
        targets = [frozenset(c["target"]["node"] for c in a["channels"]) for a in doc["animations"]]
        for i in range(10):
            for j in range(i):
                self.assertFalse(targets[i] & targets[j], "overlapping animations shrink the default set")
        self.assertEqual(doc["cameras"][0]["type"], "perspective")
        self.assertEqual(doc["cameras"][0]["perspective"]["yfov"], 1.0)
        self.assertTrue(any(n.get("camera") == 0 for n in doc["nodes"]))
        for key in ("buffers", "images"):
            for b in doc[key]:
                self.assertTrue(b["uri"].startswith("../glTF-Sample-Assets/Models/"), b["uri"])
                self.assertTrue((path.parent / b["uri"]).is_file(), b["uri"])
        # every index into a top-level array is in range (the generator merges two glTF documents)
        n = {k: len(doc.get(k, [])) for k in ("accessors", "bufferViews", "buffers", "images", "materials", "meshes",
                                             "nodes", "samplers", "skins", "textures", "cameras")}
        for a in doc["accessors"]:
            self.assertLess(a["bufferView"], n["bufferViews"])
        for v in doc["bufferViews"]:
            self.assertLess(v["buffer"], n["buffers"])
        for t in doc["textures"]:
            self.assertLess(t["source"], n["images"])
            self.assertLess(t.get("sampler", 0), max(1, n["samplers"]))
        for m in doc["meshes"]:
            for p in m["primitives"]:
                self.assertLess(p.get("material", 0), n["materials"])
                for acc in list(p["attributes"].values()) + [p.get("indices", 0)]:
                    self.assertLess(acc, n["accessors"])
        for nd in doc["nodes"]:
            self.assertLess(nd.get("mesh", 0), n["meshes"])
            self.assertLess(nd.get("skin", 0), max(1, n["skins"]))
            for c in nd.get("children", []):
                self.assertLess(c, n["nodes"])
        for s in doc["skins"]:
            self.assertTrue(all(j < n["nodes"] for j in s["joints"]))
            self.assertLess(s["inverseBindMatrices"], n["accessors"])
        for a in doc["animations"]:
            for smp in a["samplers"]:
                self.assertLess(smp["input"], n["accessors"])
                self.assertLess(smp["output"], n["accessors"])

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
