"""scripts/f06b_splat_model.py (plan F6b Task 1): the analytic KHR_gaussian_splatting renderer behind the golden gate,
checked against values computed here by hand from the extension README.

Run: python -m unittest tests.unit.scripts.test_f06b_splat_model
"""
from __future__ import annotations

import importlib.util
import json
import math
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]


def _load(name: str):
    spec = importlib.util.spec_from_file_location(name, REPO / "scripts" / f"{name}.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


model = _load("f06b_splat_model")
mk = _load("make_f06b_assets")


def gltf(doc) -> "model.Gltf":
    """A make_f06b_assets Doc as the model reads it."""
    with tempfile.TemporaryDirectory() as tmp:
        p = Path(tmp) / "x.gltf"
        p.write_bytes(doc.gltf())
        return model.Gltf(p)


def pixel(rows, x, y):
    return tuple(rows[y][x * 4:x * 4 + 4])


class SplatModel(unittest.TestCase):
    def test_isotropic_splat_falls_off_as_the_gaussian_and_ends_at_three_sigma(self):
        size, sigma, opacity = 65, 0.1, 0.8          # odd: pixel (32, 32) is on the optical axis
        g = gltf(mk.scene([mk.splat((0.0, 0.0, 0.0), sigma, (1.0, 1.0, 1.0), opacity)], eye=(0.0, 0.0, 4.0)))
        camera = model.scene_camera(g, 1.0)
        (_, layer), = model.layers(g, size, size, camera)
        focal = size / 2 / math.tan(0.4)
        variance = (sigma * focal / 4.0) ** 2 + 0.3  # the README's J on the axis, plus the low-pass term
        for r in (0, 1, 2, 3, 5):
            expected = struct.unpack("<f", struct.pack("<f", opacity))[0] * math.exp(-r * r / (2 * variance))
            self.assertAlmostEqual(layer[(32 * size + 32 + r) * 4 + 3], expected, delta=1e-6, msg=f"radius {r}")
            self.assertAlmostEqual(layer[((32 + r) * size + 32) * 4 + 3], expected, delta=1e-6, msg=f"radius {r}")
        end = 3.0 * math.sqrt(variance)
        self.assertGreater(layer[(32 * size + 32 + math.floor(end)) * 4 + 3], 0.0)
        for y in range(size):
            for x in range(size):
                if math.hypot(x - 32, y - 32) > end + 1e-9:
                    self.assertEqual(layer[(y * size + x) * 4 + 3], 0.0)

    def test_sh_constants_are_the_readme_table(self):
        table = [0.2820947917738781, -0.4886025119029199, 0.4886025119029199, -0.4886025119029199, 1.092548430592079,
                 -1.092548430592079, 0.3153915652525200, -1.092548430592079, 0.5462742152960395, -0.5900435899266435,
                 2.890611442640554, -0.4570457994644657, 0.3731763325901154, -0.4570457994644657, 1.445305721320277,
                 -0.5900435899266435]
        self.assertEqual([k for k, _ in model.SH_BASIS], table)
        # The polynomials: orthonormal over the sphere (a wrong polynomial or constant breaks a norm or a product).
        n = 40
        total = [[0.0] * 16 for _ in range(16)]
        for a in range(n):
            z = (a + 0.5) * 2 / n - 1
            for b in range(2 * n):
                phi = (b + 0.5) * math.pi / n
                s = math.sqrt(1 - z * z)
                v = [k * f(s * math.cos(phi), s * math.sin(phi), z) for k, f in model.SH_BASIS]
                for i in range(16):
                    for j in range(16):
                        total[i][j] += v[i] * v[j] * 4 * math.pi / (2 * n * n)
        for i in range(16):
            for j in range(16):
                self.assertAlmostEqual(total[i][j], 1.0 if i == j else 0.0, delta=0.01, msg=f"{i}, {j}")

    def test_sh_color_signs_and_bias(self):
        one = (1.0, 1.0, 1.0)
        zero = (0.0, 0.0, 0.0)
        self.assertEqual(model.sh_color([zero], (0.0, 0.0, -1.0)), (0.5, 0.5, 0.5))
        d = (0.6, 0.0, 0.8)
        self.assertAlmostEqual(model.sh_color([zero, zero, one], d)[0], 0.5 + 0.4886025119029199 * 0.8, delta=1e-12)
        self.assertAlmostEqual(model.sh_color([zero, zero, zero, one], d)[0], 0.5 - 0.4886025119029199 * 0.6, delta=1e-12)
        self.assertEqual(model.sh_color([(-10.0, 0.0, 10.0)], d)[0], 0.0)  # negative clamped, above 1 kept
        self.assertGreater(model.sh_color([(-10.0, 0.0, 10.0)], d)[2], 3.0)

    def test_projected_covariance_of_a_rotated_ellipsoid_on_the_axis(self):
        # sigma (0.4, 0.2, 0.3) turned 30 degrees about +Z, 5 in front of the camera: Sigma' = (f / 5)^2 R2 S2^2 R2^T,
        # y down flips the sign of xy. cos^2 = 0.75, sin^2 = 0.25, sin cos = sqrt(3) / 4.
        g = gltf(mk.scene([mk.splat((0.0, 0.0, 0.0), (0.4, 0.2, 0.3), rotation=mk.axis_angle((0.0, 0.0, 1.0), 30.0))]))
        camera = model.scene_camera(g, 1.0)
        item, = model.splat_items(g, camera)
        s = item.project(0, camera, camera.view(), 200, 200)
        k = (100 / math.tan(0.4) / 5.0) ** 2
        self.assertAlmostEqual(s.cov[0], k * (0.16 * 0.75 + 0.04 * 0.25) + 0.3, delta=1e-4)
        self.assertAlmostEqual(s.cov[1], -k * (0.16 - 0.04) * math.sqrt(3) / 4, delta=1e-4)
        self.assertAlmostEqual(s.cov[2], k * (0.16 * 0.25 + 0.04 * 0.75) + 0.3, delta=1e-4)
        self.assertAlmostEqual(s.mean[0], 100.0, delta=1e-4)
        self.assertAlmostEqual(s.mean[1], 100.0, delta=1e-4)

    def test_off_axis_projection_is_the_derivative_of_the_projection(self):
        camera = model.Camera((0.3, -0.2, 4.0), (0.1, 0.1, 0.0))
        view, fx, fy, h = camera.view(), 300.0, 250.0, 1e-5

        def screen(p):
            v = model.transform(view, p)
            return -fx * v[0] / v[2], fy * v[1] / v[2]
        p = (0.7, 0.9, 0.5)
        sigma = ((0.04, 0.01, 0.0), (0.01, 0.09, -0.02), (0.0, -0.02, 0.05))
        jac = [[(screen(tuple(c + h * (i == a) for i, c in enumerate(p)))[r] -
                 screen(tuple(c - h * (i == a) for i, c in enumerate(p)))[r]) / (2 * h) for a in range(3)] for r in range(2)]
        expected = [sum(jac[r][i] * sigma[i][j] * jac[c][j] for i in range(3) for j in range(3))
                    for r, c in ((0, 0), (0, 1), (1, 1))]
        xx, xy, yy = model.project_covariance(sigma, view, model.transform(view, p), fx, fy)
        for got, want in zip((xx - 0.3, xy, yy - 0.3), expected):
            self.assertAlmostEqual(got, want, delta=1e-3 * abs(expected[0]))

    def test_two_splats_swap_when_the_camera_moves_to_the_other_side(self):
        red, green = mk.splat((0.0, 0.0, 0.5), 0.4, (1.0, 0.0, 0.0), 0.9), mk.splat((0.0, 0.0, -0.5), 0.4, (0.0, 1.0, 0.0), 0.9)
        for eye, front in ((5.0, 0), (-5.0, 1)):
            for order in ([red, green], [green, red]):
                rows = model.render(gltf(mk.scene(order, eye=(0.0, 0.0, eye))), 33, 33)
                p = pixel(rows, 16, 16)
                self.assertGreater(p[front], 200, (eye, p))
                self.assertLess(p[1 - front], 60, (eye, p))

    def test_sort_key(self):
        identity = model.IDENTITY
        bits = lambda f: struct.unpack("<I", struct.pack("<f", f))[0]  # noqa: E731
        self.assertEqual(model.splat_key(identity, (3.0, 4.0, 0.0), (0.0, 0.0, 0.0)), 0x7FFFFFFF - bits(25.0))
        self.assertEqual(model.splat_key(identity, (1.0, 1.0, 1.0), (1.0, 1.0, 1.0)), 0x7FFFFFFF)
        self.assertEqual(model.splat_key(identity, (1e-20, 0.0, 0.0), (0.0, 0.0, 0.0)), 0x7FFFFFFF)  # denormal d2
        self.assertEqual(model.splat_key(identity, (1e30, 0.0, 0.0), (0.0, 0.0, 0.0)), model.NO_KEY)  # overflow
        self.assertLess(model.splat_key(identity, (9.0, 0.0, 0.0), (0.0,) * 3), model.splat_key(identity, (2.0, 0.0, 0.0), (0.0,) * 3))

    def test_linear_cloud_is_encoded_after_blending(self):
        for space, encode in ((mk.SRGB, lambda c: c), (mk.LINEAR, lambda c: c ** (1 / 2.2))):
            rows = model.render(gltf(mk.scene([mk.splat((0.0, 0.0, 0.0), 1.0, (0.25, 0.5, 1.0), 0.5)], space)), 33, 33,
                                background=(0.0, 0.0, 0.0))
            for got, c in zip(pixel(rows, 16, 16), (0.25, 0.5, 1.0)):
                self.assertAlmostEqual(got, encode(c) * 0.5 * 255, delta=1.0, msg=space)

    def test_sh_direction_follows_the_node_rotation(self):
        # An SH degree 1 lobe turned with its node looks as from the turned camera without the rotation.
        lobe = mk.splat((0.0, 0.0, 0.0), 0.5, (0.5, 0.5, 0.5), 1.0, sh=[(0.0,) * 3, (0.0,) * 3, (0.8, -0.8, 0.0)])
        turned = mk.scene([lobe])
        turned.doc["nodes"][0]["rotation"] = list(mk.axis_angle((0.0, 1.0, 0.0), 90.0))
        turned.doc["nodes"][0]["scale"] = [2.0, 2.0, 2.0]
        a = pixel(model.render(gltf(turned), 17, 17), 8, 8)
        b = pixel(model.render(gltf(mk.scene([lobe], eye=(-5.0, 0.0, 0.0))), 17, 17), 8, 8)
        self.assertEqual(a, b)
        self.assertNotEqual(a[0], a[1])

    def test_runs_split_by_colour_space_only(self):
        g = gltf_file("two_clouds_interleaved")
        items = model.splat_items(g, model.scene_camera(g, 1.0))
        self.assertEqual(model.runs(items), [[0, 1]])
        order = model.splat_order(items, [0, 1], model.scene_camera(g, 1.0))
        self.assertEqual([i for i, _ in order], [0, 1, 0, 1, 0, 1])  # the clouds alternate in depth
        g = gltf_file("srgb_and_lin")
        items = model.splat_items(g, model.scene_camera(g, 1.0))
        self.assertEqual(model.runs(items), [[0], [1]])

    def test_animation_and_visibility(self):
        g = gltf_file("node_anim")
        camera = model.scene_camera(g, 1.0)
        self.assertEqual([len(model.splat_items(g, camera, t)) for t in (0.0, 0.5, 1.2, 1.6)], [2, 2, 1, 2])
        world = model.splat_items(g, camera, 1.0)[0].world
        self.assertAlmostEqual(world[3], 1.0, delta=1e-6)
        self.assertAlmostEqual(world[4], 1.5, delta=1e-6)  # x axis on +y, scaled 1.5

    def test_sample_viewer_mode_shows_its_deviations(self):
        # A screen-filling splat is dropped, and a half transparent one is composited darker than the README's.
        g = gltf_file("close_splat")
        viewer = model.render(g, 64, 64, sample_viewer=True)
        self.assertEqual(pixel(viewer, 2, 32)[:3], pixel(viewer, 2, 2)[:3])
        g = gltf(mk.scene([mk.splat((0.0, 0.0, 0.0), 0.2, (0.9, 0.9, 0.9), 0.5)]))
        a, b = (pixel(model.render(g, 65, 65, background=(0.0,) * 3, sample_viewer=s), 32, 32)[0] for s in (False, True))
        self.assertAlmostEqual(a, 0.45 * 255, delta=1.5)
        self.assertAlmostEqual(b, 0.45 * 0.5 ** (1 / 2.2) * 255, delta=1.5)

    def test_committed_unit_test_values(self):
        committed = json.loads((REPO / "tests/unit/renderer/data/f06b_model_values.json").read_text(encoding="utf-8"))
        fresh = json.loads(json.dumps(model.values()))
        self.assertEqual(len(fresh["views"]), 20)
        self.assertEqual(len(fresh["cameras"]), 12)

        def same(a, b, where):
            if isinstance(a, dict):
                self.assertEqual(a.keys(), b.keys(), where)
                for k in a:
                    same(a[k], b[k], f"{where}/{k}")
            elif isinstance(a, list):
                self.assertEqual(len(a), len(b), where)
                for i, (x, y) in enumerate(zip(a, b)):
                    same(x, y, f"{where}/{i}")
            elif isinstance(a, float):  # another platform's libm may round the last bit differently
                self.assertTrue(math.isclose(a, b, rel_tol=1e-9, abs_tol=1e-9), (where, a, b))
            else:
                self.assertEqual(a, b, where)
        same(fresh, committed, "")

    def test_cli_writes_a_png_and_probes(self):
        with tempfile.TemporaryDirectory() as tmp:
            out, probes = Path(tmp) / "a.png", Path(tmp) / "a.json"
            self.assertEqual(model.main(["--case", "one_splat", "--out", str(out), "--probes", str(probes), "--width", "96",
                                         "--height", "96"]), 0)
            data = out.read_bytes()
            self.assertEqual(struct.unpack(">II", data[16:24]), (96, 96))
            raw = zlib.decompress(data[data.index(b"IDAT") + 4:data.index(b"IEND") - 8])
            found = json.loads(probes.read_text(encoding="utf-8"))
            self.assertGreaterEqual(len(found), 4)
            for p in found:
                at = p["y"] * (96 * 4 + 1) + 1 + p["x"] * 4
                self.assertEqual(list(raw[at:at + 4]), p["rgba"])
            self.assertEqual(model.main(["--case", "no_such_case", "--out", str(out)]), 2)


def gltf_file(name: str) -> "model.Gltf":
    return model.Gltf(model.find_case(name))


if __name__ == "__main__":
    unittest.main()
