"""docs/scalability.md (plan F5 Task 6, spec 14 K-F): the Low..Cinematic table is the same as Config/DefaultScalability.ini
(every group x cvar x level, no row missing or extra), and the measured frame times cover every all-groups level 0..4
on the reference scene for vulkan and d3d11 with validation on and off, plus d3d11 FL10_0 at levels 0 and 1.

Run: python -m unittest tests.unit.scripts.test_scalability_doc
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
DOC = REPO / "docs" / "scalability.md"
INI = REPO / "Config" / "DefaultScalability.ini"
SPEC = REPO / "docs" / "superpowers" / "specs" / "2026-11-27-cross-platform-gltf-renderer-design.md"
GROUPS = ("ShadowQuality", "LightingQuality", "PostProcessQuality", "TextureQuality", "EffectsQuality",
          "AntiAliasingQuality", "ResolutionQuality")


def ini_table() -> dict[tuple[str, str], list[str]]:
    table: dict[tuple[str, str], list[str | None]] = {}
    section = None
    for raw in INI.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith((";", "#")):
            continue
        m = re.fullmatch(r"\[(\w+)@([0-4])\]", line)
        if m:
            section = (m.group(1), int(m.group(2)))
            continue
        key, _, value = line.partition("=")
        row = table.setdefault((section[0], key.strip()), [None] * 5)
        row[section[1]] = value.strip()
    return table


def doc_table(text: str) -> dict[tuple[str, str], list[str]]:
    table = {}
    for line in text.splitlines():
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) == 7 and cells[0] in GROUPS:
            table[(cells[0], cells[1].strip("`"))] = [c.strip("`") for c in cells[2:]]
    return table


class ScalabilityDoc(unittest.TestCase):
    def setUp(self):
        self.text = DOC.read_text(encoding="utf-8")

    def test_table_equals_the_ini(self):
        ini = ini_table()
        self.assertEqual(len({g for g, _ in ini}), 7)
        for k, v in ini.items():
            self.assertNotIn(None, v, f"{k}: a level without a value in the ini")
        self.assertEqual(doc_table(self.text), ini, "docs/scalability.md table != Config/DefaultScalability.ini")

    def test_measured_levels(self):
        # rows "| <backend> | <validation> | <level> | <ms> | ..." of the measured table
        seen = set()
        for line in self.text.splitlines():
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if len(cells) >= 4 and cells[0] in ("vulkan", "d3d11", "d3d11 FL10_0") and cells[1] in ("on", "off"):
                if re.fullmatch(r"[0-4]", cells[2]) and re.fullmatch(r"[0-9]+\.[0-9]+", cells[3]):
                    seen.add((cells[0], cells[1], int(cells[2])))
        for backend in ("vulkan", "d3d11"):
            for val in ("on", "off"):
                for level in range(5):
                    self.assertIn((backend, val, level), seen)
        for level in (0, 1):
            self.assertTrue(("d3d11 FL10_0", "on", level) in seen or ("d3d11 FL10_0", "off", level) in seen)
        self.assertIn("K-E", self.text)

    def test_splat_settings_are_documented(self):
        """Plan F6b Task 5: spec 8 lists the six splat cvars with their defaults, spec 6.2 has the extension's row, and
        docs/scalability.md reports the frame time of the 1 M splat scene per EffectsQuality level."""
        spec = SPEC.read_text(encoding="utf-8")
        settings = spec[spec.index("\n## 8."):spec.index("\n## 9.")]
        for cvar, default in (("r.Splat.Enable", "1"), ("r.Splat.MaxSplats", "4194304"), ("r.Splat.SHDegree", "3"),
                              ("r.Splat.T0MaxSplats", "65536"), ("r.Splat.ForceCpu", "0"),
                              ("r.Asset.MaxSplats", "4194304")):
            self.assertRegex(settings, rf"\| `{re.escape(cvar)}` \| {default} \|")
        rows = spec[spec.index("\n### 6.2"):spec.index("\n## 7.")]
        row = re.search(r"^\| KHR_gaussian_splatting \|([^|]+)\|([^|]+)\|([^|]+)\|(.+)\|$", rows, re.M)
        self.assertIsNotNone(row)
        self.assertIn("FALLBACK", row[1])
        self.assertIn("ON", row[2])
        self.assertIn("ON", row[3])
        self.assertRegex(row[4], r"[0-9]+\.[0-9]+ ms")
        for backend in ("vulkan", "d3d11"):
            for level in range(5):
                self.assertRegex(self.text, rf"\| 1 M splats, EffectsQuality {level}[^|]*\| {backend} \|[^|]+\| [0-9.]+ \|")


if __name__ == "__main__":
    unittest.main()
