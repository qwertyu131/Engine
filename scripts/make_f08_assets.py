"""F8 geometry and light fixtures (plan F8 Tasks 7 to 10) under tests/assets/f08/.

Usage:
    python scripts/make_f08_assets.py            # (re)writes every fixture
    python scripts/make_f08_assets.py --check    # exit 1 if a committed fixture differs from what this writes

Layout:
    instances_grid.gltf   EXT_mesh_gpu_instancing: 7 x 7 cubes with their own rotation and scale, a mirrored node with the same
                          mesh, a second material, a BLEND mesh, diffuse transmission with a volume (its shader reads the
                          object's scale), a row under an animated node; on a floor, with a sun and three point lights whose
                          ranges reach different cubes. Camera 0.
    instances_10k.gltf    100 x 100 cubes, one node. Camera 0. No light.
    lights_512.gltf       512 point lights of six colours, 32 x 16, 2 apart, above a floor with 9 x 5 blocks. Camera 0.
    ibl_light.gltf        EXT_lights_image_based: scene 0 has the second of two lights, scene 1 none; a cube of 4 x 4 with
                          two mips, every face a grey of its own.
    ssao_box.gltf         a box and a low slab on a floor, a small box on the slab, a wall behind. Camera 0. No light.
    splat_glass.gltf      KHR_gaussian_splatting behind glass: a cloud of 300 splats, a blended pane before its far half, a
                          post before the middle, then three panes of glass (smooth, rough, thick with refraction) and a
                          small cloud before the first one. Camera 0. No light.
    ibl_bad/              the same file with one fault each, named after it.
Every value goes through float32, so the bytes do not depend on the machine. Stdlib only.
"""
from __future__ import annotations

import argparse
import base64
import copy
import json
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from make_f06_assets import png_stored  # noqa: E402

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "tests" / "assets" / "f08"
GENERATOR = "scripts/make_f08_assets.py"


def r5(v: float) -> float:
    """Five decimals: a last-bit difference of a math library does not reach the file."""
    return round(v, 5) + 0.0


class Doc:
    def __init__(self) -> None:
        self.data = bytearray()
        self.views: list[dict] = []
        self.accessors: list[dict] = []
        self.doc: dict = {"asset": {"version": "2.0", "generator": GENERATOR}, "scene": 0, "scenes": [{"nodes": []}],
                          "nodes": [], "meshes": [], "materials": []}

    def floats(self, rows: list, bounds: bool = False) -> int:
        """An accessor of float tuples (or scalars)."""
        width = len(rows[0]) if isinstance(rows[0], (tuple, list)) else 1
        flat = [r5(c) for row in rows for c in (row if width > 1 else (row,))]
        acc = self._add(struct.pack(f"<{len(flat)}f", *flat), {1: "SCALAR", 3: "VEC3", 4: "VEC4"}[width], len(rows), 5126)
        if bounds:
            columns = [struct.unpack(f"<{len(rows)}f", struct.pack(f"<{len(rows)}f", *flat[k::width])) for k in range(width)]
            self.accessors[acc]["min"] = [min(c) for c in columns]
            self.accessors[acc]["max"] = [max(c) for c in columns]
        return acc

    def indices(self, values: list[int]) -> int:
        return self._add(struct.pack(f"<{len(values)}H", *values), "SCALAR", len(values), 5123)

    def _add(self, blob: bytes, kind: str, count: int, component: int) -> int:
        self.data.extend(b"\0" * (-len(self.data) % 4))
        self.views.append({"buffer": 0, "byteOffset": len(self.data), "byteLength": len(blob)})
        self.data.extend(blob)
        self.accessors.append({"bufferView": len(self.views) - 1, "componentType": component, "count": count, "type": kind})
        return len(self.accessors) - 1

    def cube(self) -> dict:
        """The attributes and indices of a cube of edge 1 around the origin, flat normals."""
        pos, nrm, idx = [], [], []
        for axis in range(3):
            for sign in (1.0, -1.0):
                n = [0.0, 0.0, 0.0]
                n[axis] = sign
                u, v = [0.0] * 3, [0.0] * 3
                u[(axis + 1) % 3] = sign  # u x v = n: counter-clockwise from outside
                v[(axis + 2) % 3] = 1.0
                base = len(pos)
                for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                    pos.append(tuple((n[k] + a * u[k] + b * v[k]) * 0.5 for k in range(3)))
                    nrm.append(tuple(n))
                idx += [base, base + 1, base + 2, base, base + 2, base + 3]
        return {"attributes": {"POSITION": self.floats(pos, True), "NORMAL": self.floats(nrm)}, "indices": self.indices(idx)}

    def material(self, name: str, colour: list[float], roughness: float = 0.6, **more) -> int:
        self.doc["materials"].append({"name": name, "pbrMetallicRoughness": {
            "baseColorFactor": colour, "metallicFactor": 0.0, "roughnessFactor": roughness}, **more})
        return len(self.doc["materials"]) - 1

    def mesh(self, geometry: dict, material: int) -> int:
        self.doc["meshes"].append({"primitives": [{**geometry, "material": material}]})
        return len(self.doc["meshes"]) - 1

    def node(self, root: bool = True, **fields) -> int:
        self.doc["nodes"].append(fields)
        if root:
            self.doc["scenes"][0]["nodes"].append(len(self.doc["nodes"]) - 1)
        return len(self.doc["nodes"]) - 1

    def instances(self, translations: list, rotations: list | None = None, scales: list | None = None) -> dict:
        """The `extensions` of a node with these instances."""
        attributes = {"TRANSLATION": self.floats(translations)}
        if rotations:
            attributes["ROTATION"] = self.floats(rotations)
        if scales:
            attributes["SCALE"] = self.floats(scales)
        self.use("EXT_mesh_gpu_instancing")
        return {"EXT_mesh_gpu_instancing": {"attributes": attributes}}

    def light(self, light: dict, **node) -> None:
        self.use("KHR_lights_punctual")
        lights = self.doc.setdefault("extensions", {}).setdefault("KHR_lights_punctual", {"lights": []})["lights"]
        if light not in lights:
            lights.append(light)
        self.node(extensions={"KHR_lights_punctual": {"light": lights.index(light)}}, **node)

    def camera(self, position: list[float], pitch: float, yfov: float, zfar: float) -> None:
        self.doc["cameras"] = [{"type": "perspective", "perspective": {"yfov": yfov, "znear": 0.1, "zfar": zfar}}]
        half = math.radians(pitch) / 2
        self.node(camera=0, translation=position, rotation=[r5(math.sin(half)), 0, 0, r5(math.cos(half))])

    def use(self, extension: str) -> None:
        used = self.doc.setdefault("extensionsUsed", [])
        if extension not in used:
            used.append(extension)

    def bytes(self) -> bytes:
        self.doc["buffers"] = [{"byteLength": len(self.data), "uri": "data:application/octet-stream;base64," +
                                base64.b64encode(bytes(self.data)).decode()}]
        self.doc["bufferViews"] = self.views
        self.doc["accessors"] = self.accessors
        return (json.dumps(self.doc, indent=1) + "\n").encode("utf-8")


def turn_y(degrees: float) -> tuple:
    half = math.radians(degrees) / 2
    return (0.0, math.sin(half), 0.0, math.cos(half))


def instances_grid() -> bytes:
    d = Doc()
    cube = d.cube()
    grey = d.mesh(cube, d.material("grey", [0.7, 0.7, 0.72, 1]))
    red = d.mesh(cube, d.material("red", [0.8, 0.1, 0.05, 1], 0.3))
    glass = d.mesh(cube, d.material("glass", [0.1, 0.3, 0.9, 0.5], 0.2, alphaMode="BLEND"))
    leaf = d.mesh(cube, d.material("leaf", [0.2, 0.7, 0.2, 1], 0.8, extensions={
        "KHR_materials_diffuse_transmission": {"diffuseTransmissionFactor": 0.8, "diffuseTransmissionColorFactor": [0.9, 1, 0.3]},
        "KHR_materials_volume": {"thicknessFactor": 1.0, "attenuationDistance": 0.5, "attenuationColor": [0.8, 0.3, 0.1]}}))
    d.use("KHR_materials_diffuse_transmission")
    d.use("KHR_materials_volume")
    floor = d.mesh(cube, d.material("floor", [0.5, 0.45, 0.4, 1], 0.9))
    grid = [(x, z) for z in range(-3, 4) for x in range(-3, 4)]
    d.node(name="grid", mesh=grey, extensions=d.instances(
        [(x * 1.2, 0.5, z * 1.2) for x, z in grid], [turn_y(17.0 * x + 29.0 * z) for x, z in grid],
        [(0.5 + 0.05 * (x + 3), 0.6 + 0.1 * abs(z), 0.5) for x, z in grid]))
    d.node(name="mirrored", mesh=grey, scale=[-1, 1, 1], extensions=d.instances(
        [(x * 1.2, 1.7, -3.6) for x in range(-2, 3)], [turn_y(20.0 * x) for x in range(-2, 3)]))
    d.node(name="red", mesh=red, extensions=d.instances([(x * 1.2, 1.6, 0.0) for x in range(-3, 4)], None,
                                                        [(0.4, 0.4, 0.4)] * 7))
    d.node(name="glass", mesh=glass, extensions=d.instances([(x * 1.5, 1.0, 5.0) for x in range(-2, 3)]))
    d.node(name="leaf", mesh=leaf, extensions=d.instances([(x * 1.4, 2.6, -1.0) for x in range(-1, 2)], None,
                                                          [(0.4 + 0.3 * k, 0.8, 0.1 + 0.3 * k) for k in range(3)]))
    row = d.node(False, name="row", mesh=grey, extensions=d.instances(
        [(x * 0.9, 0.0, 0.0) for x in range(-3, 4)], None, [(0.5, 0.5, 0.5)] * 7))
    spin = d.node(name="spin", translation=[0, 3.6, -2], children=[row])
    d.node(name="floor", mesh=floor, translation=[0, -0.1, 0], scale=[14, 0.2, 14])
    d.light({"type": "directional", "color": [1, 0.95, 0.9], "intensity": 2.0}, rotation=[-0.5, 0.2, 0, 0.84261])
    for k, colour in enumerate(([1, 0.6, 0.3], [0.3, 1, 0.5], [0.4, 0.5, 1])):
        d.light({"type": "point", "color": colour, "intensity": 12.0, "range": 3.0}, translation=[-3.0 + 3.0 * k, 1.8, 1.5])
    d.camera([0, 5.5, 10.5], -24.0, 0.8, 60.0)
    times = d.floats([0.0, 1.0], True)
    turns = d.floats([turn_y(0.0), turn_y(80.0)])
    d.doc["animations"] = [{"name": "spin", "samplers": [{"input": times, "output": turns}],
                            "channels": [{"sampler": 0, "target": {"node": spin, "path": "rotation"}}]}]
    return d.bytes()


def instances_10k() -> bytes:
    d = Doc()
    mesh = d.mesh(d.cube(), d.material("grey", [0.7, 0.7, 0.72, 1]))
    d.node(mesh=mesh, extensions=d.instances([(x - 49.5, 0.0, z - 49.5) for z in range(100) for x in range(100)], None,
                                             [(0.6, 0.6 + 0.1 * ((x + z) % 5), 0.6) for z in range(100) for x in range(100)]))
    d.camera([0, 45, 75], -32.0, 0.9, 300.0)
    return d.bytes()


def lights_512() -> bytes:
    d = Doc()
    cube = d.cube()
    d.node(name="floor", mesh=d.mesh(cube, d.material("grey", [0.7, 0.7, 0.7, 1], 0.7)), translation=[0, -0.25, 0],
           scale=[66, 0.5, 34])
    block = d.mesh(cube, d.material("block", [0.8, 0.8, 0.8, 1], 0.4))
    for z in range(-2, 3):
        for x in range(-4, 5):
            d.node(mesh=block, translation=[7.0 * x + 1.0, 0.75, 6.0 * z + 1.0], scale=[1, 1.5, 1])
    colours = ([1, 0.3, 0.2], [0.3, 1, 0.3], [0.3, 0.4, 1], [1, 0.9, 0.3], [0.9, 0.3, 1], [0.3, 0.9, 1])
    for z in range(16):
        for x in range(32):
            d.light({"type": "point", "color": colours[(x + 2 * z) % 6], "intensity": 3.0, "range": 3.0},
                    translation=[2.0 * x - 31.0, 1.2, 2.0 * z - 15.0])
    d.camera([0, 24, 34], -36.0, 0.9, 120.0)
    return d.bytes()


def ibl_light() -> dict:
    images = []
    for size in (4, 2):
        for face in range(6):
            grey = 40 * face + size
            images.append({"mimeType": "image/png", "uri": "data:image/png;base64," + base64.b64encode(
                png_stored(size, size, bytes([grey, grey, grey, 255]) * (size * size))).decode()})
    light = {"name": "second", "intensity": 2.5, "rotation": [0, 0.6, 0, 0.8],
             "irradianceCoefficients": [[r5(0.1 * i), r5(0.2 * i), r5(-0.3 * i)] for i in range(9)],
             "specularImageSize": 4, "specularImages": [list(range(6)), list(range(6, 12))]}
    first = {"irradianceCoefficients": [[1, 1, 1]] + [[0, 0, 0]] * 8, "specularImageSize": 2, "specularImages": [list(range(6, 12))]}
    return {"asset": {"version": "2.0", "generator": GENERATOR}, "extensionsUsed": ["EXT_lights_image_based"], "scene": 0,
            "scenes": [{"extensions": {"EXT_lights_image_based": {"light": 1}}}, {}], "images": images,
            "extensions": {"EXT_lights_image_based": {"lights": [first, light]}}}


def ibl_bad() -> dict[str, bytes]:
    """Every fault that the loader has to find, in light 1 or the scene."""
    faults = {
        "light_index": lambda d, light: d["scenes"][0]["extensions"]["EXT_lights_image_based"].update(light=2),
        "no_lights": lambda d, light: d["extensions"]["EXT_lights_image_based"].update(lights=[]),
        "eight_coefficients": lambda d, light: light["irradianceCoefficients"].pop(),
        "two_colours": lambda d, light: light["irradianceCoefficients"][3].pop(),
        "no_coefficients": lambda d, light: light.pop("irradianceCoefficients"),
        "infinite_coefficient": lambda d, light: light["irradianceCoefficients"][4].__setitem__(1, 1e300),
        "five_faces": lambda d, light: light["specularImages"][1].pop(),
        "no_mips": lambda d, light: light.update(specularImages=[]),
        "too_many_mips": lambda d, light: light.update(specularImages=[list(range(6))] * 4),
        "image_index": lambda d, light: light["specularImages"][1].__setitem__(5, 12),
        "image_size": lambda d, light: light["specularImages"][1].__setitem__(5, 0),
        "not_square": lambda d, light: d["images"][3].update(uri="data:image/png;base64," + base64.b64encode(
            png_stored(4, 2, bytes(32))).decode()),
        "size_zero": lambda d, light: light.update(specularImageSize=0),
        "size_three": lambda d, light: light.update(specularImageSize=3),
        "size_8192": lambda d, light: light.update(specularImageSize=8192),
        "zero_rotation": lambda d, light: light.update(rotation=[0, 0, 0, 0]),
        "infinite_rotation": lambda d, light: light["rotation"].__setitem__(0, 1e300),
        "negative_intensity": lambda d, light: light.update(intensity=-1),
        "text_intensity": lambda d, light: light.update(intensity="1"),
    }
    out = {}
    for name, fault in faults.items():
        d = copy.deepcopy(ibl_light())
        fault(d, d["extensions"]["EXT_lights_image_based"]["lights"][1])
        out[f"ibl_bad/{name}.gltf"] = text(d)
    return out


def ssao_box() -> bytes:
    d = Doc()
    cube = d.cube()
    grey = d.mesh(cube, d.material("grey", [0.75, 0.75, 0.75, 1], 0.8))
    red = d.mesh(cube, d.material("red", [0.8, 0.25, 0.2, 1], 0.5))
    d.node(name="floor", mesh=grey, translation=[0, -0.1, 0], scale=[8, 0.2, 6])
    d.node(name="wall", mesh=grey, translation=[0, 1.0, -1.6], scale=[8, 2.0, 0.2])
    d.node(name="box", mesh=red, translation=[-0.9, 0.5, 0], rotation=list(turn_y(20.0)))
    d.node(name="slab", mesh=grey, translation=[1.0, 0.15, 0.2], scale=[1.4, 0.3, 1.2])
    d.node(name="small box", mesh=red, translation=[1.0, 0.5, 0.2], scale=[0.4, 0.4, 0.4])
    d.camera([0, 2.2, 4.6], -22.0, 0.8, 40.0)
    return d.bytes()


def splat_cloud(d: Doc, splats: list[tuple]) -> int:
    """A mesh of splats (position, scale, display colour, opacity) of SH degree 0 without rotation."""
    d.use("KHR_gaussian_splatting")
    prefix = "KHR_gaussian_splatting:"
    attributes = {"POSITION": d.floats([s[0] for s in splats], True),
                  prefix + "ROTATION": d.floats([(0, 0, 0, 1)] * len(splats)),
                  prefix + "SCALE": d.floats([s[1] for s in splats]),
                  prefix + "OPACITY": d.floats([s[3] for s in splats]),
                  prefix + "SH_DEGREE_0_COEF_0": d.floats([tuple((c - 0.5) / 0.28209479 for c in s[2]) for s in splats])}
    d.doc["meshes"].append({"primitives": [{"mode": 0, "attributes": attributes, "extensions": {
        "KHR_gaussian_splatting": {"kernel": "ellipse", "colorSpace": "srgb_rec709_display"}}}]})
    return len(d.doc["meshes"]) - 1


def splat_glass() -> bytes:
    d = Doc()
    cube = d.cube()
    d.node(name="floor", mesh=d.mesh(cube, d.material("grey", [0.6, 0.6, 0.6, 1], 0.8)), translation=[0, -1.3, -1], scale=[6, 0.2, 6])
    cloud = []
    for i in range(300):  # a wavy band, 4.4 wide, in two depths
        u, v = (i * 0.618034) % 1.0, (i * 0.754878) % 1.0
        far = i % 2
        cloud.append(((4.4 * u - 2.2, 1.6 * v - 0.8 + 0.25 * math.sin(6 * u), -1.2 - 1.4 * far - 0.3 * v),
                      (0.16, 0.06, 0.06) if far else (0.06, 0.14, 0.06),
                      (0.15 + 0.7 * u, 0.8 - 0.6 * v, 0.2 + 0.6 * far), 0.85))
    d.node(name="cloud", mesh=splat_cloud(d, cloud))
    d.node(name="blended pane", translation=[0, 0.7, -2.0], scale=[4.6, 0.8, 0.02],
           mesh=d.mesh(cube, d.material("blended", [0.1, 0.3, 0.9, 0.5], 0.9, alphaMode="BLEND")))
    d.node(name="post", mesh=d.mesh(cube, d.material("red", [0.8, 0.2, 0.15, 1], 0.6)), translation=[0.35, -0.2, -0.7], scale=[0.2, 2.0, 0.2])
    for e in ("KHR_materials_transmission", "KHR_materials_volume", "KHR_materials_ior"):
        d.use(e)
    for name, x, roughness, thickness in (("smooth", -1.45, 0.0, 0.0), ("rough", 0.0, 0.35, 0.0), ("thick", 1.45, 0.0, 0.5)):
        more = {"KHR_materials_transmission": {"transmissionFactor": 1.0}}
        if thickness > 0:
            more |= {"KHR_materials_volume": {"thicknessFactor": thickness}, "KHR_materials_ior": {"ior": 1.4}}
        d.node(name=name, mesh=d.mesh(cube, d.material(name, [0.95, 0.95, 0.95, 1], roughness, extensions=more)),
               translation=[x, 0, 0], scale=[1.3, 1.8, 0.04])
    near = [((-1.8 + 0.12 * k, -0.5 + 0.05 * k, 0.6), (0.07, 0.07, 0.07), (0.95, 0.85, 0.1), 0.95) for k in range(6)]
    d.node(name="near cloud", mesh=splat_cloud(d, near))
    d.camera([0, 0.5, 5.0], -5.0, 0.7, 40.0)
    return d.bytes()


def text(doc: dict) -> bytes:
    return (json.dumps(doc, indent=1) + "\n").encode("utf-8")


def fixtures() -> dict[str, bytes]:
    return {**ibl_bad(), "ibl_light.gltf": text(ibl_light()), "instances_grid.gltf": instances_grid(), "instances_10k.gltf": instances_10k(), "lights_512.gltf": lights_512(),
            "ssao_box.gltf": ssao_box(), "splat_glass.gltf": splat_glass()}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if a committed fixture is stale or missing")
    args = ap.parse_args(argv)
    files = fixtures()
    if args.check:
        stale = [rel for rel, data in files.items() if not (OUT / rel).is_file() or (OUT / rel).read_bytes() != data]
        extra = sorted(p.relative_to(OUT).as_posix() for p in OUT.rglob("*") if p.is_file() and p.relative_to(OUT).as_posix() not in files)
        if stale or extra:
            print("make_f08_assets: stale or missing: " + ", ".join(stale) + "; not generated: " + ", ".join(extra) +
                  " (run python scripts/make_f08_assets.py)", file=sys.stderr)
            return 1
        print(f"make_f08_assets: {len(files)} fixtures up to date")
        return 0
    OUT.mkdir(parents=True, exist_ok=True)
    for rel, data in files.items():
        (OUT / rel).parent.mkdir(parents=True, exist_ok=True)
        (OUT / rel).write_bytes(data)
    print(f"make_f08_assets: wrote {len(files)} files under {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
