"""scripts/f06_retro_model.py (plan F6 Task 6): the analytic KHR_materials_retroreflection model behind the probe test.

Checks the model at the limits the registry README states (KhronosGroup/glTF da88a3b, KHR_materials_retroreflection):
  - [Retroreflection] w = 0 is the regular BRDF, w = 1 the retroreflective variant, linear in between ("A retroreflection
    weight then linearly blends between the regular ... (at a factor of 0) and their retroreflective variants (at a
    factor of 1)");
  - [Implementation] V_retro = 2 N (V.N) - V: at normal incidence (V = N) V_retro = V, so the variant equals the regular
    BRDF; the variant at V is the regular BRDF at V_retro (f(L, reflect(-V, N)));
  - the back-scatter peak ("an increased response in the back-scatter direction"): seen from the light direction the
    retroreflective variant is brighter than the regular BRDF;
  - the model's scene constants equal tests/assets/f06/retroreflection.gltf (factor, base colour, roughness, metallic,
    the light's intensity and direction), so the probe values belong to that file.

Run: python -m unittest tests.unit.scripts.test_f06_retro_model
"""
from __future__ import annotations

import importlib.util
import json
import math
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


rm = _load("f06_retro_model", REPO / "scripts" / "f06_retro_model.py")
N = (0.0, 0.0, 1.0)


class RetroModelTest(unittest.TestCase):
    def test_weight_zero_is_regular_and_blend_is_linear(self):
        l, v = rm.direction(45.0), rm.direction(-15.0)
        alpha = rm.ROUGHNESS ** 2
        regular = rm.dielectric_brdf(l, v, N, 0.8, alpha, 2.0)
        retro = rm.dielectric_brdf(l, rm.reflect_view(v, N), N, 0.8, alpha, 2.0)
        self.assertEqual(rm.shade(l, v, N, 0.8, rm.ROUGHNESS, 0.0, 2.0), regular)
        self.assertAlmostEqual(rm.shade(l, v, N, 0.8, rm.ROUGHNESS, 1.0, 2.0), retro, places=12)
        self.assertAlmostEqual(rm.shade(l, v, N, 0.8, rm.ROUGHNESS, 0.25, 2.0), regular + 0.25 * (retro - regular),
                               places=12)

    def test_reflect_view(self):
        v = rm.direction(30.0)
        r = rm.reflect_view(v, N)
        self.assertAlmostEqual(r[0], -v[0], places=12)  # mirrored about N in the plane of incidence
        self.assertAlmostEqual(r[2], v[2], places=12)   # N.V_retro = N.V
        self.assertEqual(rm.reflect_view(N, N), N)      # normal incidence: V_retro = V

    def test_normal_incidence_retro_equals_regular(self):
        l = rm.direction(45.0)
        alpha = rm.ROUGHNESS ** 2
        self.assertAlmostEqual(rm.shade(l, N, N, 0.8, rm.ROUGHNESS, 1.0, 2.0),
                               rm.dielectric_brdf(l, N, N, 0.8, alpha, 2.0), places=12)

    def test_variant_is_regular_at_v_retro(self):
        # f_retro(L, V) = f(L, reflect(-V, N)): seen from the light (V = L) it is the regular BRDF at the mirror direction.
        l = rm.direction(45.0)
        alpha = rm.ROUGHNESS ** 2
        mirror = rm.direction(-45.0)
        self.assertAlmostEqual(rm.shade(l, l, N, 0.8, rm.ROUGHNESS, 1.0, 2.0),
                               rm.dielectric_brdf(l, mirror, N, 0.8, alpha, 2.0), places=12)

    def test_back_scatter_peak(self):
        retro_view, off_view = rm.probes(rm.W)
        plain_view, plain_off = rm.probes(0.0)
        self.assertGreater(retro_view[0], plain_view[0] + 40)  # seen from the light: much brighter
        self.assertLessEqual(abs(off_view[0] - plain_off[0]), 6)  # 60 deg off: about the regular value
        self.assertTrue(all(0 <= c <= 255 for p in (retro_view, off_view) for c in p))

    def test_constants_match_the_fixture(self):
        doc = json.loads((REPO / "tests" / "assets" / "f06" / "retroreflection.gltf").read_text(encoding="utf-8"))
        mat = doc["materials"][0]
        pbr = mat["pbrMetallicRoughness"]
        self.assertEqual(mat["extensions"]["KHR_materials_retroreflection"]["retroreflectionFactor"], rm.W)
        self.assertEqual(pbr["baseColorFactor"][:3], list(rm.BASE_COLOR))
        self.assertEqual(pbr["metallicFactor"], 0.0)
        self.assertEqual(pbr["roughnessFactor"], rm.ROUGHNESS)
        lights = doc["extensions"]["KHR_lights_punctual"]["lights"]
        self.assertEqual(lights[0]["type"], "directional")
        self.assertEqual(lights[0]["intensity"], rm.LIGHT_INTENSITY)
        node = next(n for n in doc["nodes"] if "extensions" in n and "KHR_lights_punctual" in n["extensions"])
        x, y, z, w = node["rotation"]
        # The node's -Z axis rotated by the quaternion: the light travels along -L.
        fwd = (-(2.0 * (x * z + w * y)), -(2.0 * (y * z - w * x)), -(1.0 - 2.0 * (x * x + y * y)))
        want = rm.direction(rm.LIGHT_ANGLE_DEG)
        for a, b in zip(fwd, want):
            self.assertAlmostEqual(a, -b, places=6)


if __name__ == "__main__":
    unittest.main()
