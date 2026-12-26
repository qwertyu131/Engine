"""scripts/make_f08_assets.py (plan F8 Task 7): the committed fixtures are what the script writes.

Run: python -m unittest tests.unit.scripts.test_make_f08_assets
"""
from __future__ import annotations

import importlib.util
import json
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load():
    spec = importlib.util.spec_from_file_location("make_f08_assets", REPO / "scripts" / "make_f08_assets.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["make_f08_assets"] = mod
    spec.loader.exec_module(mod)
    return mod


mk = _load()


class MakeF08Assets(unittest.TestCase):
    def test_committed_fixtures_are_current(self) -> None:
        self.assertEqual(mk.main(["--check"]), 0, "run python scripts/make_f08_assets.py")

    def test_fixtures_name_only_extensions_they_use(self) -> None:
        for name, data in mk.fixtures().items():
            doc = json.loads(data)
            text = json.dumps({k: v for k, v in doc.items() if k != "extensionsUsed"})
            for extension in doc.get("extensionsUsed", []):
                self.assertIn(f'"{extension}"', text, name)


if __name__ == "__main__":
    unittest.main()
