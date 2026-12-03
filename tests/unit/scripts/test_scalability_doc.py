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


if __name__ == "__main__":
    unittest.main()
