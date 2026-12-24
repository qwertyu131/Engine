"""F6 material-extension test fixtures (plan F6 Task 2; later tasks add theirs) under tests/assets/f06/.

Usage:
    python scripts/make_f06_assets.py            # (re)writes every fixture
    python scripts/make_f06_assets.py --check    # exit 1 if a committed fixture differs from what this writes

Layout:
    bad/       hostile material-extension / texture-transform / variants / visibility / instancing data (plan F6
               Review Focus 1). bad/expected.json lists every fixture with what the loader must do and the pinned
               glTF-Validator's verdict (tests/assets/tools/gltf_validator-2.0.0-dev.3.10, measured on each file):
                 "exit": 2        the loader refuses it with "message" in its error; the validator reports "validator"
                                  as an error (the F3 parity rule);
                 "warning": str   the loader loads it with a warning containing the text and a clamped / safe value;
                                  the validator reports no error for it ("validator": "none" or the info / warning
                                  code it gives).
    *.gltf     valid fixtures: retroreflection (KHR_materials_retroreflection read from the raw JSON, factor 0.75, its
               white texture with a KHR_texture_transform; Task 6: the scene of scripts/f06_retro_model.py, a grey
               rough dielectric quad lit by one directional light at 45 deg), retroreflection_ibl (Task 6 review: a
               smooth metal quad with retroreflectionFactor 1 and no light, the image-based term alone), instancing5 (EXT_mesh_gpu_instancing, 5 instances: the
               r.Asset.MaxInstances cap test), pointer_uv_offset (Task 2), emissive_strength4 (Task 3: emissive strength
               4 on a black quad), clearcoat_two_samplers (Task 4: two clearcoat textures with different samplers), ior2 /
               ior0 (Task 3 follow-up: KHR_materials_ior 2 and the special value 0 on a black quad),
               pointer_ior_invalid / pointer_emissive_strength_invalid (Task 3 review: animation pointers to an ior of
               -1 / 0.5 and an emissive strength of -1 / 3e38, which the renderer clamps with a warning),
               clearcoat_samplers (Task 5: REPEAT and CLAMP clearcoat samplers, u = 0..2), specular_samplers (the same
               with KHR_materials_specular, the second texture REPEAT), pointer_sheen (Task 5: an
               animated sheenColorFactor), iridescence_thickness_huge / iridescence_ior_huge / iridescence_both_huge /
               pointer_iridescence_thickness (Task 6 review: a metal quad with iridescenceThicknessMaximum and / or
               iridescenceIor 3e38, static or animated, which the renderer clamps to a finite bound with a warning),
               iridescence_thickness_min_huge / pointer_iridescence_ior / iridescence_texture_huge (Task 6 re-review:
               a static iridescenceThicknessMinimum, a posed iridescenceIor, 3e38 with an iridescenceThicknessTexture),
               transmission_two / transmission_one / transmission_blend / volume_box (Task 7, Review Focus 2: two
               overlapping glass quads over a red backdrop, one glass quad, a BLEND glass, a double-sided glass box with
               KHR_materials_volume around the origin), transmission_ior0 / volume_thickness_huge / volume_black_thin /
               volume_distance_tiny / dispersion_huge / pointer_thickness_huge / pointer_dispersion_huge (Task 7,
               Review Focus 1: hostile transmission / volume / dispersion values, static and posed), variants_animated
               (Task 8, Review Focus 3: two KHR_materials_variants and a rotation animation), variants_normal_map (two
               variants with a normal map on different UV sets, no TANGENT, no normal map on the default material),
               roughness0 / clearcoat_roughness0 (a black quad with roughnessFactor 0; a black rough metal with a
               clearcoat of the default clearcoatRoughnessFactor 0), clearcoat_ior2 (that coat with KHR_materials_ior 2),
               mip_none_shared (one image through a mipmapping and through a non-mipmapping sampler),
               slab_diffuse_transmission / slab_transmission / slab_occluded (a closed slab that transmits light; the
               last one with an opaque quad behind it), slab_occluder_factor (that quad with a
               diffuseTransmissionFactor of 0, animated to 1), slab_occluder_transmission0 (that
               quad with a static transmissionFactor of 0).

Every fixture is one textured quad (POSITION, NORMAL, TEXCOORD_0, uint16 indices) on node 0, one 1 x 1 PNG image and
one sampler, all data-URI embedded, plus the data of the case. A non-finite factor cannot be written as a JSON number
(JSON has no NaN / Infinity), so the "NaN" cases use 1e999, which JSON parsers read as out of range. Stdlib only.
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

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "tests" / "assets" / "f06"
GENERATOR = "scripts/make_f06_assets.py"
# A 1 x 1 opaque white RGBA PNG (fixed bytes, no zlib-version dependence).
PNG_1X1 = base64.b64decode(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP4//8/AwAI/AL+XJ/PPwAAAABJRU5ErkJggg==")
OVERFLOW = "1e999"  # written raw into the JSON text (see the module docstring)


def png_stored(w: int, h: int, rgba: bytes) -> bytes:
    """An RGBA PNG whose zlib stream uses stored (uncompressed) deflate blocks: the bytes do not depend on a zlib
    build, so --check compares them exactly."""
    import zlib as _z  # crc32 / adler32 only (fixed functions)
    raw = b"".join(bytes([0]) + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))
    blocks = bytearray([0x78, 0x01])
    for i in range(0, max(len(raw), 1), 65535):
        part = raw[i:i + 65535]
        final = 1 if i + 65535 >= len(raw) else 0
        blocks += bytes([final]) + struct.pack("<HH", len(part), len(part) ^ 0xFFFF) + part
    blocks += struct.pack(">I", _z.adler32(raw))

    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", _z.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    return bytes([0x89]) + b"PNG" + bytes([13, 10, 26, 10]) + chunk(b"IHDR", ihdr) + chunk(b"IDAT", bytes(blocks)) + chunk(b"IEND", b"")


def f32(values) -> bytes:
    return b"".join(struct.pack("<f", v) for v in values)


class Doc:
    """A textured quad on node 0; add() appends a blob as a bufferView + accessor and returns the accessor index."""

    def __init__(self):
        self.data = bytearray()
        self.views: list[dict] = []
        self.accessors: list[dict] = []
        pos = self.add(f32([-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0]), "VEC3", 4, target=34962,
                       minmax=([-1.0, -1.0, 0.0], [1.0, 1.0, 0.0]))
        nrm = self.add(f32([0, 0, 1] * 4), "VEC3", 4, target=34962)
        uv = self.add(f32([0, 1, 1, 1, 1, 0, 0, 0]), "VEC2", 4, target=34962)
        idx = self.add(struct.pack("<6H", 0, 1, 2, 0, 2, 3), "SCALAR", 6, 5123, target=34963)
        self.prim: dict = {"attributes": {"POSITION": pos, "NORMAL": nrm, "TEXCOORD_0": uv}, "indices": idx,
                           "material": 0}
        self.material: dict = {"name": "m0", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}
        self.doc: dict = {
            "asset": {"version": "2.0", "generator": GENERATOR}, "scene": 0, "scenes": [{"nodes": [0]}],
            "nodes": [{"name": "quad", "mesh": 0}], "meshes": [{"primitives": [self.prim]}],
            "materials": [self.material],
            "textures": [{"source": 0, "sampler": 0}],
            "images": [{"uri": "data:image/png;base64," + base64.b64encode(PNG_1X1).decode()}],
            "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}],
        }
        self.raw: dict[str, str] = {}  # placeholder string -> raw JSON text (1e999)

    def add(self, blob: bytes, type_: str, count: int, component: int = 5126, target: int | None = None,
            minmax: tuple[list, list] | None = None) -> int:
        while len(self.data) % 4:
            self.data.append(0)
        view = {"buffer": 0, "byteOffset": len(self.data), "byteLength": len(blob)}
        if target:
            view["target"] = target
        self.data.extend(blob)
        self.views.append(view)
        acc = {"bufferView": len(self.views) - 1, "componentType": component, "count": count, "type": type_}
        if minmax:
            acc["min"], acc["max"] = minmax
        self.accessors.append(acc)
        return len(self.accessors) - 1

    def use(self, *extensions: str) -> "Doc":
        used = self.doc.setdefault("extensionsUsed", [])
        for e in extensions:
            if e not in used:
                used.append(e)
        return self

    def ext(self, name: str, value: dict) -> "Doc":
        self.material.setdefault("extensions", {})[name] = value
        return self.use(name)

    def overflow(self) -> str:
        """A placeholder the serialiser replaces with the raw number 1e999."""
        key = f"__RAW{len(self.raw)}__"
        self.raw[key] = OVERFLOW
        return key

    def bytes(self) -> bytes:
        while len(self.data) % 4:
            self.data.append(0)
        d = copy.deepcopy(self.doc)
        d["buffers"] = [{"byteLength": len(self.data),
                         "uri": "data:application/octet-stream;base64," + base64.b64encode(bytes(self.data)).decode()}]
        d["bufferViews"] = self.views
        d["accessors"] = self.accessors
        text = json.dumps(d, indent=1, ensure_ascii=False) + "\n"
        for key, raw in self.raw.items():
            text = text.replace(f'"{key}"', raw)
        return text.encode("utf-8")


def instanced(doc: Doc, translations: list[tuple[float, float, float]], scales: list[tuple[float, float, float]] | None
              ) -> Doc:
    t = doc.add(f32([c for v in translations for c in v]), "VEC3", len(translations))
    attrs = {"TRANSLATION": t}
    if scales is not None:
        attrs["SCALE"] = doc.add(f32([c for v in scales for c in v]), "VEC3", len(scales))
    doc.doc["nodes"][0]["extensions"] = {"EXT_mesh_gpu_instancing": {"attributes": attrs}}
    return doc.use("EXT_mesh_gpu_instancing")


def variants(doc: Doc, names: list[str], mappings: list[dict]) -> Doc:
    doc.doc["extensions"] = {"KHR_materials_variants": {"variants": [{"name": n} for n in names]}}
    doc.prim["extensions"] = {"KHR_materials_variants": {"mappings": mappings}}
    doc.doc["materials"].append({"name": "m1"})
    return doc.use("KHR_materials_variants")


def fixtures() -> dict[str, bytes]:
    """Relative path under tests/assets/f06 -> file bytes."""
    files: dict[str, bytes] = {}
    expected: list[dict] = []

    def bad(name: str, doc: Doc, focus: str, validator: str, *, message: str | None = None,
            warning: str | None = None) -> None:
        assert (message is None) != (warning is None)
        files[f"bad/{name}"] = doc.bytes()
        e = {"file": name, "reviewFocus": focus, "validator": validator}
        if message is not None:
            e.update(exit=2, message=message)
        else:
            e["warning"] = warning
        expected.append(e)

    # --- factors outside their schema range --------------------------------------------------------------------
    bad("clearcoat_factor_negative.gltf", Doc().ext("KHR_materials_clearcoat", {"clearcoatFactor": -0.5}),
        "a negative factor", "VALUE_NOT_IN_RANGE", message="clearcoatFactor -0.5 outside [0, 1]")
    d = Doc()
    bad("clearcoat_factor_overflow.gltf", d.ext("KHR_materials_clearcoat", {"clearcoatFactor": d.overflow()}),
        "a non-finite factor (1e999: JSON has no NaN)", "VALUE_NOT_IN_RANGE", message="invalid JSON")
    bad("sheen_color_over_one.gltf", Doc().ext("KHR_materials_sheen", {"sheenColorFactor": [2.0, 0.0, 0.0]}),
        "a colour factor above its maximum", "VALUE_NOT_IN_RANGE", message="sheenColorFactor[0] 2 outside [0, 1]")
    bad("specular_color_negative.gltf", Doc().ext("KHR_materials_specular", {"specularColorFactor": [-1.0, 0, 0]}),
        "a negative colour factor", "VALUE_NOT_IN_RANGE", message="specularColorFactor[0] -1 outside [0, inf)")
    bad("anisotropy_strength_over_one.gltf", Doc().ext("KHR_materials_anisotropy", {"anisotropyStrength": 1.5}),
        "a factor above its maximum", "VALUE_NOT_IN_RANGE", message="anisotropyStrength 1.5 outside [0, 1]")
    bad("emissive_strength_negative.gltf", Doc().ext("KHR_materials_emissive_strength", {"emissiveStrength": -2.0}),
        "a negative emissive strength", "VALUE_NOT_IN_RANGE", message="emissiveStrength -2 outside [0, inf)")
    bad("ior_between_0_and_1.gltf", Doc().ext("KHR_materials_ior", {"ior": 0.5}),
        "ior < 1 other than the schema's special value 0", "VALUE_NOT_IN_RANGE",
        message="ior 0.5 is neither 0 nor >= 1")
    bad("dispersion_negative.gltf", Doc().ext("KHR_materials_dispersion", {"dispersion": -1.0}).ext(
        "KHR_materials_transmission", {"transmissionFactor": 1.0}).ext("KHR_materials_volume", {"thicknessFactor": 1.0}),
        "a negative dispersion", "VALUE_NOT_IN_RANGE", message="dispersion -1 outside [0, inf)")
    bad("iridescence_thickness_min_gt_max.gltf", Doc().ext("KHR_materials_iridescence", {
        "iridescenceFactor": 1.0, "iridescenceThicknessMinimum": 500.0, "iridescenceThicknessMaximum": 100.0}),
        "iridescenceThicknessMinimum > iridescenceThicknessMaximum",
        "KHR_MATERIALS_IRIDESCENCE_THICKNESS_RANGE_WITHOUT_TEXTURE (info)",
        warning="iridescenceThicknessMinimum 500 > iridescenceThicknessMaximum 100")
    bad("attenuation_distance_zero.gltf", Doc().ext("KHR_materials_volume", {"attenuationDistance": 0.0}),
        "attenuationDistance 0 (schema: > 0)", "VALUE_NOT_IN_RANGE", message="attenuationDistance 0 must be > 0")
    bad("attenuation_distance_negative.gltf", Doc().ext("KHR_materials_volume", {"attenuationDistance": -1.0}),
        "a negative attenuationDistance", "VALUE_NOT_IN_RANGE", message="attenuationDistance -1 must be > 0")
    bad("retroreflection_factor_negative.gltf",
        Doc().ext("KHR_materials_retroreflection", {"retroreflectionFactor": -1.0}),
        "a negative factor of an extension the validator does not know", "UNSUPPORTED_EXTENSION (info)",
        warning="retroreflectionFactor -1 outside [0, 1]: clamped to 0")
    # --- texture references ----------------------------------------------------------------------------------------
    bad("texture_index_out_of_range.gltf", Doc().ext("KHR_materials_clearcoat", {
        "clearcoatFactor": 1.0, "clearcoatTexture": {"index": 5}}),
        "an extension texture index out of range", "UNRESOLVED_REFERENCE", message="texture 5 does not exist")
    bad("texcoord_7.gltf", Doc().ext("KHR_materials_clearcoat", {
        "clearcoatFactor": 1.0, "clearcoatTexture": {"index": 0, "texCoord": 7}}),
        "an extension texture with texCoord 7", "MESH_PRIMITIVE_TOO_FEW_TEXCOORDS",
        message="uses TEXCOORD_7, which the primitive lacks")
    # --- KHR_texture_transform -------------------------------------------------------------------------------------
    d = Doc()
    d.material["pbrMetallicRoughness"]["baseColorTexture"]["extensions"] = {
        "KHR_texture_transform": {"scale": [0.0, 1.0]}}
    bad("transform_scale_zero.gltf", d.use("KHR_texture_transform"), "transform scale 0", "none (no issue)",
        warning="KHR_texture_transform scale (0, 1) has a 0 component")
    d = Doc()
    d.material["pbrMetallicRoughness"]["baseColorTexture"]["extensions"] = {
        "KHR_texture_transform": {"scale": [d.overflow(), 1.0]}}
    bad("transform_scale_overflow.gltf", d.use("KHR_texture_transform"), "transform scale NaN / Inf (1e999)",
        "VALUE_NOT_IN_RANGE", message="invalid JSON")
    d = Doc()
    d.material["pbrMetallicRoughness"]["baseColorTexture"]["extensions"] = {
        "KHR_texture_transform": {"rotation": 1e30}}
    bad("transform_rotation_huge.gltf", d.use("KHR_texture_transform"), "transform rotation 1e30", "none (no issue)",
        warning="KHR_texture_transform rotation 1e+30 reduced to")
    # --- KHR_materials_variants ------------------------------------------------------------------------------------
    bad("variants_missing_material.gltf", variants(Doc(), ["a"], [{"material": 9, "variants": [0]}]),
        "a mapping to a material that does not exist", "UNRESOLVED_REFERENCE",
        message="KHR_materials_variants mapping material 9 does not exist")
    bad("variants_index_out_of_range.gltf", variants(Doc(), ["a"], [{"material": 1, "variants": [5]}]),
        "a variant index out of range", "UNRESOLVED_REFERENCE", message="glTF parse error")
    bad("variants_twice.gltf", variants(Doc(), ["a", "b"], [{"material": 1, "variants": [0]},
                                                           {"material": 0, "variants": [0, 1]}]),
        "the same variant twice in one primitive", "KHR_MATERIALS_VARIANTS_NON_UNIQUE_VARIANT",
        message="KHR_materials_variants variant 0 is mapped twice")
    # --- KHR_node_visibility ---------------------------------------------------------------------------------------
    d = Doc().use("KHR_node_visibility")
    d.doc["nodes"][0]["extensions"] = {"KHR_node_visibility": {"visible": 1}}
    # The pinned validator does not check KHR_node_visibility (UNSUPPORTED_EXTENSION, info; no error), so by the F3
    # parity rule the loader warns and uses a safe value: the schema default true. The loader checks the raw JSON
    # first, because fastgltf refuses a non-boolean `visible` (InvalidGltf).
    bad("visible_not_bool.gltf", d, "visible not a bool", "UNSUPPORTED_EXTENSION (info; schema: boolean)",
        warning="node 0: KHR_node_visibility visible is not a boolean: the node stays visible (default true)")
    # Plan F6 Task 3 (f06.t02 review note): the same with KHR_node_visibility in extensionsRequired. Before Task 3 the
    # required-extension policy refused it (LaterPhase, exit 2); with the extension Supported it is the same warning
    # (the pinned validator reports no error for it, so the F3 parity rule keeps it loadable).
    d = Doc().use("KHR_node_visibility")
    d.doc["extensionsRequired"] = ["KHR_node_visibility"]
    d.doc["nodes"][0]["extensions"] = {"KHR_node_visibility": {"visible": 1}}
    bad("visible_not_bool_required.gltf", d, "visible not a bool, KHR_node_visibility required",
        "UNSUPPORTED_EXTENSION (info; schema: boolean)",
        warning="node 0: KHR_node_visibility visible is not a boolean: the node stays visible (default true)")
    # --- EXT_mesh_gpu_instancing -----------------------------------------------------------------------------------
    bad("instancing_count_mismatch.gltf", instanced(Doc(), [(0, 0, 0), (2, 0, 0), (4, 0, 0)], [(1, 1, 1)] * 2),
        "instancing accessors with mismatched counts", "UNSUPPORTED_EXTENSION (info)",
        warning="EXT_mesh_gpu_instancing attributes have different counts (3, 2): the first 2 instances are used")

    files["bad/expected.json"] = (json.dumps({
        "comment": "Generated by scripts/make_f06_assets.py: every bad/ fixture with the loader outcome (exit 2 + "
                   "message substring, or a warning substring) and the pinned glTF-Validator's verdict.",
        "fixtures": expected}, indent=1) + "\n").encode("utf-8")

    # --- valid fixtures --------------------------------------------------------------------------------------------
    # retroreflection (plan F6 Task 2 loader fixture; Task 6 probe scene, scripts/f06_retro_model.py): base colour
    # 0.8, metallic 0, roughness 0.35, retroreflectionFactor 0.75 x the white 1 x 1 texture (its transform changes
    # nothing on a constant texture), one directional light of intensity 2 on node 1 whose -Z points along -L, L =
    # (sin 45 deg, 0, cos 45 deg): a rotation of 45 deg about +Y.
    d = Doc()
    del d.material["pbrMetallicRoughness"]["baseColorTexture"]
    d.material["pbrMetallicRoughness"].update(baseColorFactor=[0.8, 0.8, 0.8, 1.0], metallicFactor=0.0,
                                              roughnessFactor=0.35)
    d.ext("KHR_materials_retroreflection", {"retroreflectionFactor": 0.75, "retroreflectionTexture": {
        "index": 0, "extensions": {"KHR_texture_transform": {"offset": [0.25, 0.5], "rotation": 0.5,
                                                               "scale": [2.0, 3.0]}}}})
    half = math.radians(45.0) / 2.0
    d.doc["nodes"].append({"name": "sun", "rotation": [0.0, math.sin(half), 0.0, math.cos(half)],
                           "extensions": {"KHR_lights_punctual": {"light": 0}}})
    d.doc["scenes"][0]["nodes"].append(1)
    d.doc["extensions"] = {"KHR_lights_punctual": {"lights": [{"type": "directional", "intensity": 2.0}]}}
    files["retroreflection.gltf"] = d.use("KHR_texture_transform", "KHR_lights_punctual").bytes()
    # retroreflection_ibl (plan F6 Task 6 review: the image-based retroreflection term in isolation): a smooth metal
    # quad (baseColorFactor 0.9, metallic 1, roughness 0.2, no texture), retroreflectionFactor 1, no light. Its colour
    # is only the IBL metal term F(N.V) x specular(reflect(-V, N)); with the term as implemented (pbr.hlsl, V_retro =
    # 2 N (V.N) - V) the lookup becomes specular(V), so the render from V equals the render without the extension from
    # the mirrored camera (same N.V and Fresnel), and differs from it at the same camera.
    d = Doc()
    del d.material["pbrMetallicRoughness"]["baseColorTexture"]
    d.material["pbrMetallicRoughness"].update(baseColorFactor=[0.9, 0.9, 0.9, 1.0], metallicFactor=1.0,
                                              roughnessFactor=0.2)
    files["retroreflection_ibl.gltf"] = d.ext("KHR_materials_retroreflection", {"retroreflectionFactor": 1.0}).bytes()
    files["instancing5.gltf"] = instanced(Doc(), [(float(2 * i), 0.0, 0.0) for i in range(5)], None).bytes()
    # pointer_uv_offset (plan F6 Task 2, test_pointer_facade): a 2 x 1 texture (left red, right green), NEAREST, clamp;
    # baseColorTexture KHR_texture_transform scale (0.25, 1), offset animated (0, 0) -> (1, 0) over t = 0..2 through
    # KHR_animation_pointer. The quad centre (UV 0.5, 0.5) samples u = 0.125 + offset.x: red at t = 0.1 (0.175),
    # green at t = 1 (0.625).
    d = Doc()
    d.doc["images"] = [{"uri": "data:image/png;base64," + base64.b64encode(
        png_stored(2, 1, bytes([255, 0, 0, 255, 0, 255, 0, 255]))).decode()}]
    d.doc["samplers"] = [{"magFilter": 9728, "minFilter": 9728, "wrapS": 33071, "wrapT": 33071}]
    d.material["pbrMetallicRoughness"]["baseColorTexture"]["extensions"] = {
        "KHR_texture_transform": {"offset": [0.0, 0.0], "scale": [0.25, 1.0]}}
    d.material["pbrMetallicRoughness"]["metallicFactor"] = 0.0
    t_in = d.add(f32([0.0, 2.0]), "SCALAR", 2, minmax=([0.0], [2.0]))  # 2 s: t = 1 does not wrap to 0 (loop)
    t_out = d.add(f32([0.0, 0.0, 1.0, 0.0]), "VEC2", 2)
    d.doc["animations"] = [{"name": "uv", "samplers": [{"input": t_in, "output": t_out}], "channels": [{
        "sampler": 0, "target": {"path": "pointer", "extensions": {"KHR_animation_pointer": {
            "pointer": "/materials/0/pbrMetallicRoughness/baseColorTexture/extensions/KHR_texture_transform/offset"}}}}]}]
    files["pointer_uv_offset.gltf"] = d.use("KHR_texture_transform", "KHR_animation_pointer").bytes()
    # emissive_strength4 (plan F6 Task 3, test_scene_extensions): a black, rough dielectric quad (baseColorFactor 0,
    # metallic 0, roughness 1) with emissiveFactor (0.2, 0.1, 0.05) and KHR_materials_emissive_strength 4. With the IBL
    # off (r.IBL.Intensity = 0) and no light, its colour before the tonemap is exposure x 4 x emissiveFactor, so the
    # render at r.Exposure = 0.25 equals the r.Material.EmissiveStrength = 0 render at r.Exposure = 1 (powers of two:
    # exact in float).
    d = Doc()
    d.material["pbrMetallicRoughness"].update(baseColorFactor=[0.0, 0.0, 0.0, 1.0], metallicFactor=0.0,
                                              roughnessFactor=1.0)
    d.material["emissiveFactor"] = [0.2, 0.1, 0.05]
    files["emissive_strength4.gltf"] = d.ext("KHR_materials_emissive_strength", {"emissiveStrength": 4.0}).bytes()
    # ior2 / ior0 (plan F6 Task 3 follow-up): a black, smooth dielectric quad (baseColorFactor 0, metallic 0, roughness
    # 0.2) with KHR_materials_ior 2 (f0 = (1/3)^2 = 0.111 instead of 0.04: a brighter IBL reflection) and with the
    # schema's special value 0 (f0 = ((0 - 1) / (0 + 1))^2 = 1: a mirror; never NaN).
    for name, ior in (("ior2.gltf", 2.0), ("ior0.gltf", 0.0)):
        d = Doc()
        d.material["pbrMetallicRoughness"].update(baseColorFactor=[0.0, 0.0, 0.0, 1.0], metallicFactor=0.0,
                                                  roughnessFactor=0.2)
        files[name] = d.ext("KHR_materials_ior", {"ior": ior}).bytes()
    # pointer_ior_invalid / pointer_emissive_strength_invalid (plan F6 Task 3 review, Review Focus 1): a grey dielectric
    # quad (baseColorFactor 0.5, metallic 0, roughness 0.2) whose valid static value (ior 2 / emissiveStrength 4,
    # emissiveFactor (0.2, 0.1, 0.05)) is animated through KHR_animation_pointer to values the loader refuses in the
    # file: STEP keys at t = 0 and 1 (2 s timeline), ior -1 then 0.5 (neither 0 nor >= 1), emissiveStrength -1 then 3e38 (above the
    # renderer's cap). The validator reports no error (it does not range-check animated values); the renderer clamps
    # and warns once per material and property: the quad stays finite and non-black.
    for name, ext, prop, static, keys in (
            ("pointer_ior_invalid.gltf", "KHR_materials_ior", "ior", 2.0, (-1.0, 0.5)),
            ("pointer_emissive_strength_invalid.gltf", "KHR_materials_emissive_strength", "emissiveStrength", 4.0,
             (-1.0, 3e38))):
        d = Doc()
        d.material["pbrMetallicRoughness"].update(baseColorFactor=[0.5, 0.5, 0.5, 1.0], metallicFactor=0.0,
                                                  roughnessFactor=0.2)
        if prop == "emissiveStrength":
            d.material["emissiveFactor"] = [0.2, 0.1, 0.05]
        d.ext(ext, {prop: static})
        # 2 s (keys at 0, 1, 2; the last repeats key 1): t = 1.25 does not wrap to key 0 (loop).
        t_in = d.add(f32([0.0, 1.0, 2.0]), "SCALAR", 3, minmax=([0.0], [2.0]))
        t_out = d.add(f32([keys[0], keys[1], keys[1]]), "SCALAR", 3)
        d.doc["animations"] = [{"name": prop, "samplers": [{"input": t_in, "output": t_out, "interpolation": "STEP"}],
                                "channels": [{"sampler": 0, "target": {"path": "pointer", "extensions": {
                                    "KHR_animation_pointer": {"pointer": f"/materials/0/extensions/{ext}/{prop}"}}}}]}]
        files[name] = d.use("KHR_animation_pointer").bytes()
    # clearcoat_two_samplers (plan F6 Task 4, Review Focus 4): clearcoatTexture through texture 0 (sampler 0, LINEAR
    # mipmapped) and clearcoatRoughnessTexture through texture 1 (the same image, sampler 1, NEAREST): two samplers in one
    # extension.
    d = Doc()
    d.doc["samplers"].append({"magFilter": 9728, "minFilter": 9728, "wrapS": 33071, "wrapT": 33071})
    d.doc["textures"].append({"source": 0, "sampler": 1})
    files["clearcoat_two_samplers.gltf"] = d.ext("KHR_materials_clearcoat", {
        "clearcoatFactor": 1.0, "clearcoatTexture": {"index": 0}, "clearcoatRoughnessFactor": 0.5,
        "clearcoatRoughnessTexture": {"index": 1}}).bytes()
    # clearcoat_samplers (plan F6 Task 5, Review Focus 4): TEXCOORD_0 spans u = 0..2 across the quad; a 2 x 1 texture
    # (left black, right white, NEAREST). clearcoatTexture uses sampler 0 (REPEAT), clearcoatRoughnessTexture the same
    # image through sampler 1 (CLAMP_TO_EDGE). u = 1.25 samples clearcoatTexture's black texel (no clearcoat) as u = 0.25
    # does; with the CLAMP sampler it would sample the white one (clearcoat 1) as u = 0.75 does. A black, rough base: the
    # clearcoat reflection is what the probes see.
    d = Doc()
    d.prim["attributes"]["TEXCOORD_0"] = d.add(f32([0, 1, 2, 1, 2, 0, 0, 0]), "VEC2", 4, target=34962)
    d.doc["images"] = [{"uri": "data:image/png;base64," + base64.b64encode(
        png_stored(2, 1, bytes([0, 0, 0, 255, 255, 255, 255, 255]))).decode()}]
    d.doc["samplers"] = [{"magFilter": 9728, "minFilter": 9728, "wrapS": 10497, "wrapT": 10497},
                         {"magFilter": 9728, "minFilter": 9728, "wrapS": 33071, "wrapT": 33071}]
    d.doc["textures"] = [{"source": 0, "sampler": 0}, {"source": 0, "sampler": 1}]
    del d.material["pbrMetallicRoughness"]["baseColorTexture"]
    d.material["pbrMetallicRoughness"].update(baseColorFactor=[0.0, 0.0, 0.0, 1.0], metallicFactor=0.0,
                                              roughnessFactor=1.0)
    files["clearcoat_samplers.gltf"] = d.ext("KHR_materials_clearcoat", {
        "clearcoatFactor": 1.0, "clearcoatTexture": {"index": 0}, "clearcoatRoughnessFactor": 0.0,
        "clearcoatRoughnessTexture": {"index": 1}}).bytes()
    # specular_samplers: the same quad, image and samplers with KHR_materials_specular. The first texture (specularTexture:
    # alpha 1 everywhere) uses CLAMP, the second (specularColorTexture, F0 = 0.04 x 20 x the texel) REPEAT: u = 1.25 is the
    # black texel only with the second texture's own sampler.
    del d.material["extensions"]
    d.doc["extensionsUsed"] = []
    files["specular_samplers.gltf"] = d.ext("KHR_materials_specular", {
        "specularFactor": 1.0, "specularTexture": {"index": 1}, "specularColorFactor": [20.0, 20.0, 20.0],
        "specularColorTexture": {"index": 0}}).bytes()
    # pointer_sheen (plan F6 Task 5, test_pointer_facade): a black, rough dielectric quad with KHR_materials_sheen
    # (sheenRoughnessFactor 0.5); sheenColorFactor animated (0, 0, 0) -> (0, 1, 0) over t = 0..1 (LINEAR, held to t = 2)
    # through KHR_animation_pointer: the quad turns green.
    d = Doc()
    del d.material["pbrMetallicRoughness"]["baseColorTexture"]
    d.material["pbrMetallicRoughness"].update(baseColorFactor=[0.0, 0.0, 0.0, 1.0], metallicFactor=0.0,
                                              roughnessFactor=1.0)
    d.ext("KHR_materials_sheen", {"sheenColorFactor": [0.0, 0.0, 0.0], "sheenRoughnessFactor": 0.5})
    t_in = d.add(f32([0.0, 1.0, 2.0]), "SCALAR", 3, minmax=([0.0], [2.0]))
    t_out = d.add(f32([0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.0]), "VEC3", 3)
    d.doc["animations"] = [{"name": "sheen", "samplers": [{"input": t_in, "output": t_out}], "channels": [{
        "sampler": 0, "target": {"path": "pointer", "extensions": {"KHR_animation_pointer": {
            "pointer": "/materials/0/extensions/KHR_materials_sheen/sheenColorFactor"}}}}]}]
    files["pointer_sheen.gltf"] = d.use("KHR_animation_pointer").bytes()
    # iridescence_thickness_huge / iridescence_ior_huge / iridescence_both_huge / pointer_iridescence_thickness (plan F6
    # Task 6 review, Review Focus 1): a grey metal quad (baseColorFactor 0.8, metallic 1, roughness 0.3) with
    # iridescenceFactor 1 and no thickness texture (getIridescenceInfo: thickness = iridescenceThicknessMaximum). The
    # schema allows any thickness >= 0 and any iridescenceIor >= 1, so 3e38 is valid (the validator reports no error),
    # but 2 x ior x thickness overflows float in evalIridescence (OPD = inf, cos(inf) = NaN, sanitised to 0: a black
    # surface). The renderer clamps both values to a finite bound where they enter MaterialExtCB, with one warning per
    # material and property. pointer_iridescence_thickness animates a valid static maximum of 400 nm to 3e38 (STEP keys
    # at t = 0 and 1 of a 2 s timeline).
    # Task 6 re-review (regression coverage of the clamp): iridescence_thickness_min_huge sets the static
    # iridescenceThicknessMinimum and Maximum to 3e38 (equal, so no minimum > maximum warning); pointer_iridescence_ior
    # animates a valid static iridescenceIor of 2 to 3e38 (STEP keys as above); iridescence_texture_huge sets ior
    # 3e38, minimum 1e38 and maximum 3e38 with an iridescenceThicknessTexture (texture 1: a 1 x 1 image of green 128, so
    # the thickness is mix(minimum, maximum, 0.5) and both enter the shader; minimum < maximum, so the validator reports
    # no unused-texture info).
    for name, ior, minimum, thickness in (("iridescence_thickness_huge.gltf", 2.0, None, 3e38),
                                          ("iridescence_ior_huge.gltf", 3e38, None, 400.0),
                                          ("iridescence_both_huge.gltf", 3e38, None, 3e38),
                                          ("pointer_iridescence_thickness.gltf", 2.0, None, 400.0),
                                          ("iridescence_thickness_min_huge.gltf", 2.0, 3e38, 3e38),
                                          ("pointer_iridescence_ior.gltf", 2.0, None, 400.0),
                                          ("iridescence_texture_huge.gltf", 3e38, 1e38, 3e38)):
        d = Doc()
        d.material["pbrMetallicRoughness"].update(baseColorFactor=[0.8, 0.8, 0.8, 1.0], metallicFactor=1.0,
                                                  roughnessFactor=0.3)
        irid = {"iridescenceFactor": 1.0, "iridescenceIor": ior}
        if minimum is not None:
            irid["iridescenceThicknessMinimum"] = minimum
        irid["iridescenceThicknessMaximum"] = thickness
        if name == "iridescence_texture_huge.gltf":
            d.doc["images"].append({"uri": "data:image/png;base64," + base64.b64encode(
                png_stored(1, 1, bytes([128, 128, 128, 255]))).decode()})
            d.doc["textures"].append({"source": 1, "sampler": 0})
            irid["iridescenceThicknessTexture"] = {"index": 1}
        d.ext("KHR_materials_iridescence", irid)
        if name.startswith("pointer_"):
            prop, rest = (("iridescenceIor", 2.0) if name == "pointer_iridescence_ior.gltf"
                          else ("iridescenceThicknessMaximum", 400.0))
            t_in = d.add(f32([0.0, 1.0, 2.0]), "SCALAR", 3, minmax=([0.0], [2.0]))
            t_out = d.add(f32([rest, 3e38, 3e38]), "SCALAR", 3)
            d.doc["animations"] = [{"name": "ior" if prop == "iridescenceIor" else "thickness", "samplers": [
                {"input": t_in, "output": t_out, "interpolation": "STEP"}], "channels": [{
                    "sampler": 0, "target": {"path": "pointer", "extensions": {"KHR_animation_pointer": {
                        "pointer": "/materials/0/extensions/KHR_materials_iridescence/" + prop}}}}]}]
            d.use("KHR_animation_pointer")
        files[name] = d.bytes()
    files.update(transmission_fixtures())
    # variants_animated (plan F6 Task 8, Review Focus 3: variant churn with an animation playing): the quad with
    # KHR_materials_variants "red" -> material 1 (red) and "green" -> material 2 (green), material 0 white by default,
    # and a LINEAR rotation of node 0 about +Z over 2 s.
    d = Doc()
    d.doc["materials"] = [
        {"name": "white", "pbrMetallicRoughness": {"baseColorFactor": [1.0, 1.0, 1.0, 1.0], "metallicFactor": 0.0}},
        {"name": "red", "pbrMetallicRoughness": {"baseColorFactor": [1.0, 0.05, 0.05, 1.0], "metallicFactor": 0.0}},
        {"name": "green", "pbrMetallicRoughness": {"baseColorFactor": [0.05, 1.0, 0.05, 1.0], "metallicFactor": 0.0}}]
    d.doc["extensions"] = {"KHR_materials_variants": {"variants": [{"name": "red"}, {"name": "green"}]}}
    d.prim["extensions"] = {"KHR_materials_variants": {"mappings": [{"material": 1, "variants": [0]},
                                                                    {"material": 2, "variants": [1]}]}}
    s45 = math.sin(math.radians(45.0))
    t_in = d.add(f32([0.0, 1.0, 2.0]), "SCALAR", 3, minmax=([0.0], [2.0]))
    t_out = d.add(f32([0.0, 0.0, 0.0, 1.0, 0.0, 0.0, s45, s45, 0.0, 0.0, 1.0, 0.0]), "VEC4", 3)
    d.doc["animations"] = [{"name": "spin", "samplers": [{"input": t_in, "output": t_out}],
                            "channels": [{"sampler": 0, "target": {"node": 0, "path": "rotation"}}]}]
    files["variants_animated.gltf"] = d.use("KHR_materials_variants").bytes()
    # variants_normal_map: no TANGENT; material 0 (the default) has no normal map, "up" -> material 1 samples it with
    # TEXCOORD_0 and "left" -> material 2 with TEXCOORD_1. TEXCOORD_0: u grows along +Y, so its tangent is +Y;
    # TEXCOORD_1: u grows along -X, tangent -X (both unmirrored: w = 1). The 1 x 1 normal map is tilted 45 deg towards
    # the tangent, so "up" faces (0, 1, 1) and "left" (-1, 0, 1); neither is the (1, 0, 0) a missing tangent stands for.
    d = Doc()
    d.prim["attributes"]["TEXCOORD_0"] = d.add(f32([0, 0, 0, 1, 1, 1, 1, 0]), "VEC2", 4, target=34962)
    d.prim["attributes"]["TEXCOORD_1"] = d.add(f32([1, 0, 0, 0, 0, 1, 1, 1]), "VEC2", 4, target=34962)
    d.doc["images"] = [{"uri": "data:image/png;base64," + base64.b64encode(
        png_stored(1, 1, bytes([218, 128, 218, 255]))).decode()}]
    grey = {"baseColorFactor": [0.5, 0.5, 0.5, 1.0], "metallicFactor": 0.0, "roughnessFactor": 1.0}
    d.doc["materials"] = [
        {"name": "flat", "pbrMetallicRoughness": grey},
        {"name": "up", "pbrMetallicRoughness": grey, "normalTexture": {"index": 0}},
        {"name": "left", "pbrMetallicRoughness": grey, "normalTexture": {"index": 0, "texCoord": 1}}]
    d.doc["extensions"] = {"KHR_materials_variants": {"variants": [{"name": "up"}, {"name": "left"}]}}
    d.prim["extensions"] = {"KHR_materials_variants": {"mappings": [{"material": 1, "variants": [0]},
                                                                    {"material": 2, "variants": [1]}]}}
    files["variants_normal_map.gltf"] = d.use("KHR_materials_variants").bytes()
    # texcoord_2_3: a rough dielectric with baseColorTexture (2 x 1, red | blue) on TEXCOORD_2 and emissiveTexture (2 x 1, black | green) on TEXCOORD_3. The right texels are chosen by
    # TEXCOORD_2 = 0.25 with a morph delta of +0.5 at weight 1 and by TEXCOORD_3 = 0.75; TEXCOORD_0 and 1 choose the left
    # ones. Blue + green; with TEXCOORD_0 the quad is red.
    d = Doc()
    for n, u in enumerate((0.25, 0.25, 0.25, 0.75)):
        d.prim["attributes"][f"TEXCOORD_{n}"] = d.add(f32([u, 0.5] * 4), "VEC2", 4, target=34962)
    d.prim["targets"] = [{"TEXCOORD_2": d.add(f32([0.5, 0.0] * 4), "VEC2", 4, target=34962)}]
    d.doc["meshes"][0]["weights"] = [1.0]
    d.doc["images"] = [{"uri": "data:image/png;base64," + base64.b64encode(png_stored(2, 1, bytes(p))).decode()}
                       for p in ([255, 0, 0, 255, 0, 0, 255, 255], [0, 0, 0, 255, 0, 255, 0, 255])]
    d.doc["samplers"] = [{"magFilter": 9728, "minFilter": 9728, "wrapS": 33071, "wrapT": 33071}]
    d.doc["textures"] = [{"source": 0, "sampler": 0}, {"source": 1, "sampler": 0}]
    d.material["pbrMetallicRoughness"].update(baseColorTexture={"index": 0, "texCoord": 2}, metallicFactor=0.0,
                                              roughnessFactor=1.0)
    d.material.update(emissiveTexture={"index": 1, "texCoord": 3}, emissiveFactor=[0.0, 0.5, 0.0])
    files["texcoord_2_3.gltf"] = d.bytes()
    # morph_color_clamp: a rough dielectric (base colour 0.5) with COLOR_0 (0.5, 1, 0.5) and one target with the COLOR_0
    # delta (1, 0, -1). The weight goes 0.5 (t = 0) -> 1 (t = 1, held to 2): the colour is exactly (1, 1, 0) at t = 0 and
    # (1.5, 1, -0.5), clamped to the same, at t = 1.
    d = Doc()
    del d.material["pbrMetallicRoughness"]["baseColorTexture"]
    d.material["pbrMetallicRoughness"].update(baseColorFactor=[0.5, 0.5, 0.5, 1.0], metallicFactor=0.0,
                                              roughnessFactor=1.0)
    d.prim["attributes"]["COLOR_0"] = d.add(f32([0.5, 1.0, 0.5] * 4), "VEC3", 4, target=34962)
    d.prim["targets"] = [{"COLOR_0": d.add(f32([1.0, 0.0, -1.0] * 4), "VEC3", 4, target=34962)}]
    d.doc["meshes"][0]["weights"] = [0.5]
    t_in = d.add(f32([0.0, 1.0, 2.0]), "SCALAR", 3, minmax=([0.0], [2.0]))
    t_out = d.add(f32([0.5, 1.0, 1.0]), "SCALAR", 3)
    d.doc["animations"] = [{"name": "overshoot", "samplers": [{"input": t_in, "output": t_out}],
                            "channels": [{"sampler": 0, "target": {"node": 0, "path": "weights"}}]}]
    files["morph_color_clamp.gltf"] = d.bytes()
    # roughness0 / clearcoat_roughness0: a black quad whose only light is the highlight of a punctual light (added by the
    # test), from a perfectly smooth dielectric (roughnessFactor 0) or from a perfectly smooth clearcoat (its default
    # clearcoatRoughnessFactor 0) over a rough black metal, which reflects nothing head-on.
    for name, rough in (("roughness0.gltf", 0.0), ("clearcoat_roughness0.gltf", 1.0)):
        d = Doc()
        del d.material["pbrMetallicRoughness"]["baseColorTexture"]
        d.material["pbrMetallicRoughness"].update(baseColorFactor=[0.0, 0.0, 0.0, 1.0],
                                                  metallicFactor=0.0 if rough == 0.0 else 1.0, roughnessFactor=rough)
        if rough > 0.0:
            d.ext("KHR_materials_clearcoat", {"clearcoatFactor": 1.0})
        files[name] = d.bytes()
    # clearcoat_ior2: the same coat over a black rough metal with KHR_materials_ior 2. The coat's ior is 1.5 by definition
    # and a metal has no ior, so the extension must change nothing.
    d = Doc()
    del d.material["pbrMetallicRoughness"]["baseColorTexture"]
    d.material["pbrMetallicRoughness"].update(baseColorFactor=[0.0, 0.0, 0.0, 1.0], metallicFactor=1.0,
                                              roughnessFactor=1.0)
    d.ext("KHR_materials_clearcoat", {"clearcoatFactor": 1.0})
    files["clearcoat_ior2.gltf"] = d.ext("KHR_materials_ior", {"ior": 2.0}).bytes()
    # mip_none_shared: a 2 x 2 black / white checker repeated 256 times over two unlit quads, so minified. The left one
    # (material 0) mipmaps and shows its average; the right one (material 1) uses the same image with minFilter NEAREST:
    # every pixel is a black or a white texel.
    d = Doc()
    d.prim["attributes"]["TEXCOORD_0"] = d.add(f32([0, 256, 256, 256, 256, 0, 0, 0]), "VEC2", 4, target=34962)
    white, black = [255, 255, 255, 255], [0, 0, 0, 255]
    d.doc["images"] = [{"uri": "data:image/png;base64," + base64.b64encode(
        png_stored(2, 2, bytes(white + black + black + white))).decode()}]
    d.doc["samplers"] = [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497},
                         {"magFilter": 9728, "minFilter": 9728, "wrapS": 10497, "wrapT": 10497}]
    d.doc["textures"] = [{"source": 0, "sampler": 0}, {"source": 0, "sampler": 1}]
    d.ext("KHR_materials_unlit", {})
    d.doc["materials"].append({"name": "m1", "pbrMetallicRoughness": {"baseColorTexture": {"index": 1}},
                               "extensions": {"KHR_materials_unlit": {}}})
    d.doc["meshes"].append({"primitives": [dict(d.prim, material=1)]})
    d.doc["nodes"] = [{"name": "mipmapped", "mesh": 0, "translation": [-1.1, 0.0, 0.0]},
                      {"name": "level 0", "mesh": 1, "translation": [1.1, 0.0, 0.0]}]
    d.doc["scenes"] = [{"nodes": [0, 1]}]
    files["mip_none_shared.gltf"] = d.bytes()
    return files


def transmission_doc(glass: dict, *, backdrop: bool = True, front: bool = False) -> Doc:
    """Plan F6 Task 7: a glass quad (material 0, node 0: 0.8 x 0.8 centred at x = -0.3, z = 0) in front of an opaque red
    backdrop (material 1, node 1: 4 x 4 at z = -1), optionally a second glass quad (material 0, node 2: centred at
    x = +0.3, z = 0.5) overlapping the first around x = 0."""
    d = Doc()
    d.material.clear()
    d.material.update(glass)
    d.material.setdefault("name", "glass")
    nodes = [{"name": "glass", "mesh": 0, "translation": [-0.3, 0.0, 0.0], "scale": [0.4, 0.4, 1.0]}]
    if backdrop:
        d.doc["materials"].append({"name": "red backdrop", "pbrMetallicRoughness": {
            "baseColorFactor": [1.0, 0.05, 0.05, 1.0], "metallicFactor": 0.0, "roughnessFactor": 1.0}})
        d.doc["meshes"].append({"primitives": [dict(d.prim, material=len(d.doc["materials"]) - 1)]})
        nodes.append({"name": "backdrop", "mesh": len(d.doc["meshes"]) - 1, "translation": [0.0, 0.0, -1.0],
                      "scale": [2.0, 2.0, 1.0]})
    if front:
        nodes.append({"name": "glass front", "mesh": 0, "translation": [0.3, 0.0, 0.5], "scale": [0.4, 0.4, 1.0]})
    d.doc["nodes"] = nodes
    d.doc["scenes"] = [{"nodes": list(range(len(nodes)))}]
    for ext in glass.get("extensions", {}):
        d.use(ext)
    return d


def transmission_fixtures() -> dict[str, bytes]:
    """Plan F6 Task 7 (Review Focus 1 / 2): transmission edge cases and hostile transmission / volume / dispersion
    values. Every glass material is a white, smooth dielectric (metallic 0, roughness 0) with transmissionFactor 1, so
    its colour is the red backdrop seen through it (never black unless a NaN reaches the pixel)."""
    files: dict[str, bytes] = {}

    def glass(extra: dict | None = None, **material) -> dict:
        m = {"name": "glass", "pbrMetallicRoughness": {"baseColorFactor": [1.0, 1.0, 1.0, 1.0], "metallicFactor": 0.0,
                                                       "roughnessFactor": 0.0},
             "extensions": {"KHR_materials_transmission": {"transmissionFactor": 1.0}}}
        m["extensions"].update(extra or {})
        m.update(material)
        return m

    # transmission_two / transmission_one (Review Focus 2: two overlapping transmissive meshes do not see each other):
    # the front glass (node 2) over the back one (node 0) at the screen centre renders the same with and without the back
    # glass, because the transmission target holds only the opaque scene.
    files["transmission_two.gltf"] = transmission_doc(glass(), front=True).bytes()
    files["transmission_one.gltf"] = transmission_doc(glass()).bytes()
    # transmission_blend (Review Focus 2: transmission plus alphaMode BLEND): the glass is BLEND with alpha 0.5.
    files["transmission_blend.gltf"] = transmission_doc(
        glass(alphaMode="BLEND", pbrMetallicRoughness={"baseColorFactor": [1.0, 1.0, 1.0, 0.5], "metallicFactor": 0.0,
                                                       "roughnessFactor": 0.0})).bytes()
    # volume_box (Review Focus 2: the camera inside a volume): six glass quads forming a 2 x 2 x 2 box around the
    # origin, their front faces inwards (single-sided: the validator warns KHR_MATERIALS_VOLUME_DOUBLE_SIDED for a
    # double-sided volume), KHR_materials_volume thickness 1, attenuation (0.5, 0.8, 1.0) over 0.5; the test puts the
    # camera at the centre.
    d = transmission_doc(glass({"KHR_materials_volume": {"thicknessFactor": 1.0, "attenuationColor": [0.5, 0.8, 1.0],
                                                         "attenuationDistance": 0.5}}),
                         backdrop=False)
    s2 = math.sqrt(0.5)
    faces = [([0.0, 0.0, -1.0], [0.0, 0.0, 0.0, 1.0]), ([0.0, 0.0, 1.0], [0.0, 1.0, 0.0, 0.0]),
             ([-1.0, 0.0, 0.0], [0.0, s2, 0.0, s2]), ([1.0, 0.0, 0.0], [0.0, -s2, 0.0, s2]),
             ([0.0, -1.0, 0.0], [-s2, 0.0, 0.0, s2]), ([0.0, 1.0, 0.0], [s2, 0.0, 0.0, s2])]
    d.doc["nodes"] = [{"name": f"face{i}", "mesh": 0, "translation": t, "rotation": r} for i, (t, r) in enumerate(faces)]
    d.doc["scenes"] = [{"nodes": list(range(6))}]
    files["volume_box.gltf"] = d.bytes()
    # Hostile values (Review Focus 1; the validator reports no error for any: each is inside its schema range):
    #   transmission_ior0: KHR_materials_ior 0 (the schema's special value): 1 / ior = inf, GLSL refract() undefined;
    #   volume_thickness_huge: thicknessFactor 3e38 (no schema maximum): an infinite refracted ray;
    #   volume_black_thin: attenuationColor (0, 0, 0), thicknessFactor 0, attenuationDistance 1: pow(0, 0) in Beer's law;
    #   volume_distance_tiny: attenuationColor (1, 0.5, 0), thicknessFactor 1, attenuationDistance 1e-30: an infinite
    #     Beer exponent (pow(1, inf) = NaN for the white channel);
    #   dispersion_huge: KHR_materials_ior 1 with dispersion 3e38: halfSpread = (1 - 1) x 0.025 x 3e38 is finite, but the
    #     clamp keeps every finite ior safe;
    #   pointer_thickness_huge / pointer_dispersion_huge: thicknessFactor 1 / dispersion 1 (ior 1.5) animated to 3e38
    #     (STEP keys at t = 0 and 1 of a 2 s timeline).
    files["transmission_ior0.gltf"] = transmission_doc(glass({"KHR_materials_ior": {"ior": 0.0}})).bytes()
    files["volume_thickness_huge.gltf"] = transmission_doc(glass({"KHR_materials_volume": {
        "thicknessFactor": 3e38}})).bytes()
    files["volume_black_thin.gltf"] = transmission_doc(glass({"KHR_materials_volume": {
        "thicknessFactor": 0.0, "attenuationColor": [0.0, 0.0, 0.0], "attenuationDistance": 1.0}})).bytes()
    files["volume_distance_tiny.gltf"] = transmission_doc(glass({"KHR_materials_volume": {
        "thicknessFactor": 1.0, "attenuationColor": [1.0, 0.5, 0.0], "attenuationDistance": 1e-30}})).bytes()
    files["dispersion_huge.gltf"] = transmission_doc(glass({"KHR_materials_ior": {"ior": 1.0},
                                                           "KHR_materials_volume": {"thicknessFactor": 1.0},
                                                           "KHR_materials_dispersion": {"dispersion": 3e38}})).bytes()
    for name, ext, prop, static in (("pointer_thickness_huge.gltf", "KHR_materials_volume", "thicknessFactor", 1.0),
                                    ("pointer_dispersion_huge.gltf", "KHR_materials_dispersion", "dispersion", 1.0)):
        extra = {ext: {prop: static}}
        if ext == "KHR_materials_dispersion":
            extra["KHR_materials_volume"] = {"thicknessFactor": 1.0}
        d = transmission_doc(glass(extra))
        t_in = d.add(f32([0.0, 1.0, 2.0]), "SCALAR", 3, minmax=([0.0], [2.0]))
        t_out = d.add(f32([static, 3e38, 3e38]), "SCALAR", 3)
        d.doc["animations"] = [{"name": prop, "samplers": [{"input": t_in, "output": t_out, "interpolation": "STEP"}],
                                "channels": [{"sampler": 0, "target": {"path": "pointer", "extensions": {
                                    "KHR_animation_pointer": {"pointer": f"/materials/0/extensions/{ext}/{prop}"}}}}]}]
        files[name] = d.use("KHR_animation_pointer").bytes()
    # slab_diffuse_transmission / slab_transmission / slab_occluded: a closed slab (a front quad at z = 0 facing +Z and a
    # back quad at z = -0.5 facing -Z, single-sided) that transmits all light, and in slab_occluded an opaque quad at
    # z = -1.5. A light behind it (shining along +Z) meets the back quad first, so a shadow map that holds the slab shadows
    # the light that the front quad transmits.
    diffuse = {"KHR_materials_diffuse_transmission": {"diffuseTransmissionFactor": 1.0}}
    for name, ext, occluded in (("slab_diffuse_transmission.gltf", diffuse, False),
                                ("slab_transmission.gltf", {"KHR_materials_transmission": {"transmissionFactor": 1.0}},
                                 False),
                                ("slab_occluded.gltf", diffuse, True)):
        d = transmission_doc({"name": "slab", "extensions": ext, "pbrMetallicRoughness": {
            "baseColorFactor": [1.0, 1.0, 1.0, 1.0], "metallicFactor": 0.0, "roughnessFactor": 0.5}}, backdrop=occluded)
        d.doc["nodes"] = [{"name": "front", "mesh": 0},
                          {"name": "back", "mesh": 0, "translation": [0.0, 0.0, -0.5], "rotation": [0.0, 1.0, 0.0, 0.0]}]
        if occluded:
            d.doc["nodes"].append({"name": "occluder", "mesh": 1, "translation": [0.0, 0.0, -1.5]})
        d.doc["scenes"] = [{"nodes": list(range(len(d.doc["nodes"])))}]
        files[name] = d.bytes()
    # slab_occluder_factor: slab_occluded (the last document above) whose occluder has the extension with factor 0, so it
    # is opaque, and an animation that sets the factor to 1 at t = 1.
    # slab_occluder_transmission0: the same document with a static transmissionFactor of 0 on the occluder.
    s = copy.deepcopy(d)
    s.doc["materials"][1]["extensions"] = {"KHR_materials_transmission": {"transmissionFactor": 0.0}}
    files["slab_occluder_transmission0.gltf"] = s.use("KHR_materials_transmission").bytes()
    d.doc["materials"][1]["extensions"] = {"KHR_materials_diffuse_transmission": {"diffuseTransmissionFactor": 0.0}}
    t_in = d.add(f32([0.0, 1.0, 2.0]), "SCALAR", 3, minmax=([0.0], [2.0]))
    t_out = d.add(f32([0.0, 1.0, 1.0]), "SCALAR", 3)
    d.doc["animations"] = [{"name": "factor", "samplers": [{"input": t_in, "output": t_out, "interpolation": "STEP"}],
                            "channels": [{"sampler": 0, "target": {"path": "pointer", "extensions": {
                                "KHR_animation_pointer": {"pointer": "/materials/1/extensions/"
                                                          "KHR_materials_diffuse_transmission/"
                                                          "diffuseTransmissionFactor"}}}}]}]
    files["slab_occluder_factor.gltf"] = d.use("KHR_animation_pointer").bytes()
    return files


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if a committed fixture is stale or missing")
    args = ap.parse_args(argv)
    files = fixtures()
    if args.check:
        stale = [rel for rel, data in files.items() if not (OUT / rel).is_file() or (OUT / rel).read_bytes() != data]
        extra = sorted(str(p.relative_to(OUT)).replace("\\", "/") for p in OUT.rglob("*")
                       if p.is_file() and str(p.relative_to(OUT)).replace("\\", "/") not in files)
        if stale or extra:
            print("make_f06_assets: stale or missing: " + ", ".join(stale) +
                  (("; not generated: " + ", ".join(extra)) if extra else "") +
                  " (run python scripts/make_f06_assets.py)", file=sys.stderr)
            return 1
        print(f"make_f06_assets: {len(files)} fixtures up to date")
        return 0
    for rel, data in files.items():
        p = OUT / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    print(f"make_f06_assets: wrote {len(files)} files under {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
