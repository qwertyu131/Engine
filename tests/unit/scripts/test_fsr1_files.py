"""third_party/fsr1 holds the files of FSR1 1.0.2 (MIT) without a change (plan F9 Task 4)."""
from __future__ import annotations

import hashlib
import unittest
from pathlib import Path

FSR1 = Path(__file__).resolve().parents[3] / "third_party" / "fsr1"
# github.com/GPUOpen-Effects/FidelityFX-FSR at a21ffb8f6c13233ba336352bdff293894c706575
SHA256 = {
    "ffx_a.h": "f60e2722fcd13989523b9164d776ab382b3692791767f3bf8bb19967f763f3fb",
    "ffx_fsr1.h": "93c3922362ea7fc99cbcc698ca30c98de4f8c246d1fbb0b09e015ddef38ce3a5",
    "license.txt": "db089274ce766da70f5b7d791029c3486f9f9e27c8c79c652689603d3192e802",
}


class Fsr1FilesTest(unittest.TestCase):
    def test_files_are_the_upstream_ones(self):
        self.assertEqual({f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in FSR1.iterdir()}, SHA256)

    def test_provider_text_names_this_version(self):
        text = (FSR1.parents[1] / "engine" / "upscale" / "Upscaler.h").read_text(encoding="utf-8")
        self.assertIn('kFsr1Provider = "FSR 1.0.2"', text)  # the release of the commit above


if __name__ == "__main__":
    unittest.main()
