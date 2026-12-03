"""F5 settings test fixtures (plan F5 Task 2; Task 4 the .shaderpack ones; Task 5 adds its own) under tests/assets/f05/.

Usage:
    python scripts/make_f05_assets.py            # (re)writes every fixture
    python scripts/make_f05_assets.py --check    # exit 1 if a committed fixture differs from what this writes

Layout:
    bad/*.ini  hostile ini input (plan F5 Review Focus 1, tests/unit/settings/test_ini.cpp). The cvars they name are
               registered by the test itself: r.Test.Int (int 0..10, default 1), r.Test.Str (string), r.Test.ReadOnly
               (bool, ReadOnly). Every file is byte-exact (.gitattributes: -text): BOM, CRLF, NUL and invalid UTF-8
               must reach the parser unchanged.
                 bom.ini                 UTF-8 BOM, then a valid [SystemSettings] line (BOM stripped)
                 crlf.ini                CRLF line ends (accepted)
                 no_final_newline.ini    last line without a newline (applied)
                 nul_byte.ini                 a NUL byte on line 2 (file rejected: Error{2} "NUL byte")
                 bad_utf8.ini            0xC3 0x28 on line 2 (file rejected: Error{2} "invalid UTF-8")
                 unterminated_section.ini  "[SystemSettings" without ']' (warning at :1; its lines are skipped)
                 key_without_equals.ini  "r.Test.Int" alone (warning at :2)
                 duplicate_keys.ini      r.Test.Int twice (last wins, warning at :3)
                 unknown_cvar.ini        r.No.Such.CVar (deferred: CVarRegistry::deferredNames lists it with file:2)
                 out_of_range.ini        r.Test.Int=999 (clamped to 10, warning at :2)
                 readonly.ini            r.Test.ReadOnly=1 (rejected, warning at :2)
                 long_line.ini           a 10 000-character line (over 4096 bytes: warning at :2, ignored)
               The 2 MiB file is not committed: test_ini.cpp writes it into a temp directory (over 1 MiB: Error{2}).
    pack/tiny.shaderpack   a valid v1 pack (scripts/pack_shaders.py build_pack, target spirv) of two fake entries:
                 tiny.VSMain default (stage vs) and tiny.PSMain default (stage fs), blobs b"VSBLOB01" x 2 / b"PSBLOB01" x 2
                 with minimal reflection JSON. tests/unit/rhi/test_shader_pack.cpp opens it and sweeps byte flips.
    bad/*.shaderpack  hostile packs derived from it (plan F5 Review Focus 1; each must give Error{2}):
                 truncated_header      the first 20 bytes                         "truncated header"
                 truncated             the first half                             "file size"
                 bad_magic             "ENGSPACX"                                 "bad magic"
                 bad_version           version 2                                  "unsupported version 2"
                 bad_target            target 7                                   "unknown target 7"
                 offset_past_end       entry 0 blobOffset = fileSize + 8          "past the end"
                 size_past_end         entry 0 blobSize = 2^63                    "past the end"
                 overlap               entry 1's data region = entry 0's          "overlap"
                 count_2_31            entryCount = 2^31                          "entry count 2147483648 > 4096"
                 name_unterminated     no NUL anywhere in the string table        "not NUL-terminated"
                 name_too_long         a 300-byte shader name                     "longer than 255 bytes"
                 duplicate             two tiny.VSMain default entries            "duplicate entry"
                 checksum              one blob byte flipped                      "checksum mismatch"
                 reserved              entry 0 reserved = 1                       "reserved"
    ini/*.ini  valid ini layers for the headless / golden cases:
                 user.ini        [SystemSettings] r.Shadow.MapResolution=1024 (headless.cli.dump_cvars: --ini)
                 shadow_low.ini  [SystemSettings] sg.ShadowQuality=0 (plan F5 Task 6: sameAs the --sg ShadowQuality=0
                                 render)
    reference_scene.gltf  the K-E reference scene (spec 14 K-E, plan F5 Task 5): Sponza (scale 0.008, its own root
                 node) + 10 Fox copies at scale 0.01 on the atrium floor (y = -0.02, the floor's top under the atrium
                 centre) in a 5 x 2 grid (x = -4 .. 4 step 2, z = -1 / +1), each playing its own Survey copy (the
                 default set: 10 animations, no two target the same node) + 64 KHR_lights_punctual point lights in an
                 8 x 8 grid at 1.5 m (x = -10.5 .. 10.5 step 3, z = -2.8 .. 2.8 step 0.8; colours cycling over 4
                 values; intensity 4 cd, range 6) + 1 directional light (the f03.t08 sun: direction 0.2, -1, 0.25,
                 intensity 3) + glTF camera 0: perspective yfov 1.0, znear 0.1, zfar 100, at (-11, 1.7, 0) looking
                 along +X down the atrium at eye height. Buffers and images by relative URI into
                 ../glTF-Sample-Assets/Models/{Sponza,Fox}/glTF/ (read here: the two documents are merged and every
                 index is remapped).
Stdlib only.
"""
from __future__ import annotations

import argparse
import copy
import importlib.util
import json
import math
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "tests" / "assets" / "f05"
HEADER = b"; Written by scripts/make_f05_assets.py (plan F5 Task 2). Do not edit.\n"
LONG_LINE_CHARS = 10_000


def bad_fixtures() -> dict[str, bytes]:
    sys_ = b"[SystemSettings]\n"
    return {
        "bom.ini": b"\xef\xbb\xbf" + sys_ + b"r.Test.Int=4\n",
        "crlf.ini": b"[SystemSettings]\r\nr.Test.Int=5\r\nr.Test.Str=crlf value\r\n",
        "no_final_newline.ini": sys_ + b"r.Test.Int=6",
        "nul_byte.ini": sys_ + b"r.Test.Int=\x007\n",
        "bad_utf8.ini": sys_ + b"r.Test.Str=\xc3\x28\n",
        "unterminated_section.ini": b"[SystemSettings\nr.Test.Int=8\n",
        "key_without_equals.ini": sys_ + b"r.Test.Int\nr.Test.Str=after\n",
        "duplicate_keys.ini": sys_ + b"r.Test.Int=2\nr.Test.Int=3\n",
        "unknown_cvar.ini": sys_ + b"r.No.Such.CVar=1\nr.Test.Int=9\n",
        "out_of_range.ini": sys_ + b"r.Test.Int=999\n",
        "readonly.ini": sys_ + b"r.Test.ReadOnly=1\n",
        "long_line.ini": sys_ + b"r.Test.Str=" + b"x" * (LONG_LINE_CHARS - len(b"r.Test.Str=")) + b"\nr.Test.Int=7\n",
    }


def ini_fixtures() -> dict[str, bytes]:
    return {
        "user.ini": HEADER + b"[SystemSettings]\nr.Shadow.MapResolution=1024\n",
        "shadow_low.ini": HEADER + b"[SystemSettings]\nsg.ShadowQuality=0\n",
    }


def _pack_module():
    if "pack_shaders" in sys.modules:
        return sys.modules["pack_shaders"]
    spec = importlib.util.spec_from_file_location("pack_shaders", REPO / "scripts" / "pack_shaders.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["pack_shaders"] = mod
    spec.loader.exec_module(mod)
    return mod


def _tiny_entry(entry: str, stage: str, blob: bytes, shader: str = "tiny"):
    ps = _pack_module()
    refl = ('{"stage": "%s", "entry": "%s", "target": "spirv", "resources": [], "vertexInputs": []}'
            % (stage, entry)).encode()
    return ps.Entry(shader, entry, "default", ps.STAGES[stage], blob, refl)


def tiny_pack() -> bytes:
    ps = _pack_module()
    return ps.build_pack("spirv", [_tiny_entry("VSMain", "vs", b"VSBLOB01" * 2),
                                   _tiny_entry("PSMain", "fs", b"PSBLOB01" * 2)])


def pack_fixtures() -> dict[str, bytes]:
    ps = _pack_module()
    base = tiny_pack()
    header, entry = ps.HEADER, ps.ENTRY
    magic, version, count, target, sto, size = header.unpack_from(base, 0)

    def with_header(**kw) -> bytes:
        v = dict(magic=magic, version=version, count=count, target=target, sto=sto, size=size)
        v.update(kw)
        return header.pack(v["magic"], v["version"], v["count"], v["target"], v["sto"], v["size"]) + base[32:]

    def with_entry(data: bytes, i: int, **kw) -> bytes:
        names = ("sn", "en", "kn", "stage", "bo", "bs", "ro", "rs", "res")
        v = dict(zip(names, entry.unpack_from(data, 32 + 48 * i)))
        v.update(kw)
        b = bytearray(data)
        entry.pack_into(b, 32 + 48 * i, *(v[n] for n in names))
        return bytes(b)

    e0 = dict(zip(("sn", "en", "kn", "stage", "bo", "bs", "ro", "rs", "res"), entry.unpack_from(base, 32)))
    # Overlap: two entries with identical data (names differ), entry 1 pointed at entry 0's region (checksum still fine).
    same = ps.build_pack("spirv", [_tiny_entry("VSMain", "vs", b"SAMEBLOB" * 2),
                                   _tiny_entry("VSMain", "vs", b"SAMEBLOB" * 2, shader="twin")])
    s0 = dict(zip(("sn", "en", "kn", "stage", "bo", "bs", "ro", "rs", "res"), entry.unpack_from(same, 32)))
    overlap = with_entry(same, 1, bo=s0["bo"], ro=s0["ro"])
    # No NUL in the string table (and no zero padding before the first blob): every name runs into the data.
    first_blob = min(entry.unpack_from(base, 32 + 48 * i)[4] for i in range(count))
    unterminated = bytearray(base)
    for k in range(sto, first_blob):
        if unterminated[k] == 0:
            unterminated[k] = ord("x")
    checksum = bytearray(base)
    checksum[e0["bo"] + 3] ^= 0x01
    return {
        "truncated_header.shaderpack": base[:20],
        "truncated.shaderpack": base[: len(base) // 2],
        "bad_magic.shaderpack": with_header(magic=b"ENGSPACX"),
        "bad_version.shaderpack": with_header(version=2),
        "bad_target.shaderpack": with_header(target=7),
        "offset_past_end.shaderpack": with_entry(base, 0, bo=size + 8),
        "size_past_end.shaderpack": with_entry(base, 0, bs=1 << 63),
        "overlap.shaderpack": overlap,
        "count_2_31.shaderpack": with_header(count=1 << 31),
        "name_unterminated.shaderpack": bytes(unterminated),
        "name_too_long.shaderpack": ps.build_pack(
            "spirv", [_tiny_entry("VSMain", "vs", b"VSBLOB01", shader="s" * 300)], validate=False),
        "duplicate.shaderpack": ps.build_pack(
            "spirv", [_tiny_entry("VSMain", "vs", b"VSBLOB01"), _tiny_entry("VSMain", "vs", b"VSBLOB02")],
            validate=False),
        "checksum.shaderpack": bytes(checksum),
        "reserved.shaderpack": with_entry(base, 0, res=1),
    }


SAMPLE_MODELS = REPO / "tests" / "assets" / "glTF-Sample-Assets" / "Models"
FLOOR_Y = -0.02  # Sponza's atrium floor top under (0, 0) / (5, 1) / (-6, -1.5) (triangle hits, worklist f05.t05)
LIGHT_COLORS = [[1.0, 0.8, 0.6], [0.6, 0.8, 1.0], [1.0, 0.6, 0.6], [0.7, 1.0, 0.7]]


def _quat_from_to(a: tuple, b: tuple) -> list[float]:
    """Shortest-arc unit quaternion (x, y, z, w) rotating unit vector a onto unit vector b (not opposite)."""
    c = (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
    w = 1.0 + sum(x * y for x, y in zip(a, b))
    n = math.sqrt(sum(x * x for x in c) + w * w)
    return [c[0] / n, c[1] / n, c[2] / n, w / n]


def reference_scene() -> bytes:
    """The K-E reference scene (module docstring). Sponza's document is the base; Fox's arrays are appended with every
    index shifted by Sponza's counts, then each copy's 26 nodes, skin and Survey animation are added."""
    sponza = json.loads((SAMPLE_MODELS / "Sponza" / "glTF" / "Sponza.gltf").read_text(encoding="utf-8"))
    fox = json.loads((SAMPLE_MODELS / "Fox" / "glTF" / "Fox.gltf").read_text(encoding="utf-8"))
    doc: dict = {"asset": {"version": "2.0", "generator": "scripts/make_f05_assets.py",
                           "copyright": "Sponza: " + sponza["asset"].get("copyright", "Crytek / McGuire / glTF-Sample-Assets")
                           + "; Fox: " + fox["asset"].get("copyright", "glTF-Sample-Assets")},
                 "extensionsUsed": ["KHR_lights_punctual"], "scene": 0, "scenes": [{"nodes": []}]}
    keys = ("accessors", "bufferViews", "buffers", "images", "materials", "meshes", "samplers", "textures")
    for k in keys:
        doc[k] = copy.deepcopy(sponza.get(k, []))
    sponza_dir, fox_dir = "../glTF-Sample-Assets/Models/Sponza/glTF/", "../glTF-Sample-Assets/Models/Fox/glTF/"
    for b in doc["buffers"]:
        b["uri"] = sponza_dir + b["uri"]
    for i in doc["images"]:
        i["uri"] = sponza_dir + i["uri"]
    off = {k: len(doc[k]) for k in keys}
    f = copy.deepcopy(fox)
    for a in f["accessors"]:
        a["bufferView"] += off["bufferViews"]
    for v in f["bufferViews"]:
        v["buffer"] += off["buffers"]
    for b in f["buffers"]:
        b["uri"] = fox_dir + b["uri"]
    for i in f["images"]:
        i["uri"] = fox_dir + i["uri"]
    for t in f["textures"]:
        t["source"] += off["images"]
        if "sampler" in t:
            t["sampler"] += off["samplers"]

    def shift_texture_infos(o):
        if isinstance(o, dict):
            for key, val in o.items():
                if key.endswith("Texture") and isinstance(val, dict) and "index" in val:
                    val["index"] += off["textures"]
                shift_texture_infos(val)
        elif isinstance(o, list):
            for val in o:
                shift_texture_infos(val)

    for m in f["materials"]:
        shift_texture_infos(m)
    for m in f["meshes"]:
        for p in m["primitives"]:
            p["attributes"] = {k: v + off["accessors"] for k, v in p["attributes"].items()}
            if "indices" in p:
                p["indices"] += off["accessors"]
            if "material" in p:
                p["material"] += off["materials"]
            for t in p.get("targets", []):
                for k in t:
                    t[k] += off["accessors"]
    for k in keys:
        doc[k] += f.get(k, [])
    # Nodes: Sponza's (scene root 0), then 10 Fox copies, then the lights, then the camera.
    doc["nodes"] = copy.deepcopy(sponza["nodes"])
    for n in doc["nodes"]:
        if "children" in n or "skin" in n or "camera" in n:
            raise ValueError("Sponza layout changed: a node with children / skin / camera")
    doc["scenes"][0]["nodes"] += sponza["scenes"][0]["nodes"]
    doc["skins"], doc["animations"] = [], []
    per = len(fox["nodes"])
    roots = fox["scenes"][0]["nodes"]  # the joint hierarchy root and the skinned mesh node, both untransformed
    assert all(not any(k in fox["nodes"][r] for k in ("matrix", "translation", "rotation", "scale")) for r in roots)
    survey = fox["animations"][0]
    assert survey["name"] == "Survey"
    for k in range(10):
        base = len(doc["nodes"])
        x, z = (k % 5 - 2) * 2.0, (k // 5 - 0.5) * 2.0
        for i, n in enumerate(fox["nodes"]):
            c = copy.deepcopy(n)
            if i in roots:  # a skinned mesh ignores its node's transform: the joint root carries the place and scale
                c["translation"] = [x, FLOOR_Y, z]
                c["scale"] = [0.01, 0.01, 0.01]
                doc["scenes"][0]["nodes"].append(base + i)
            if "name" in c:
                c["name"] = f"{c['name']}_c{k}"
            if "children" in c:
                c["children"] = [base + ch for ch in c["children"]]
            if "mesh" in c:
                c["mesh"] += off["meshes"]
            if "skin" in c:
                c["skin"] = k
            doc["nodes"].append(c)
        skin = copy.deepcopy(fox["skins"][0])
        skin["joints"] = [base + j for j in skin["joints"]]
        skin["inverseBindMatrices"] += off["accessors"]
        if "skeleton" in skin:
            skin["skeleton"] += base
        doc["skins"].append(skin)
        doc["animations"].append({
            "name": f"Survey_c{k}",
            "samplers": [dict(s, input=s["input"] + off["accessors"], output=s["output"] + off["accessors"])
                         for s in survey["samplers"]],
            "channels": [{"sampler": c["sampler"], "target": dict(c["target"], node=base + c["target"]["node"])}
                         for c in survey["channels"]]})
    lights = []
    for i in range(8):
        for j in range(8):
            li = len(lights)
            lights.append({"name": f"point_{i}_{j}", "type": "point", "color": LIGHT_COLORS[li % 4],
                           "intensity": 4.0, "range": 6.0})
            doc["nodes"].append({"name": f"point_{i}_{j}", "translation": [-10.5 + 3.0 * i, 1.5, -2.8 + 0.8 * j],
                                 "extensions": {"KHR_lights_punctual": {"light": li}}})
            doc["scenes"][0]["nodes"].append(len(doc["nodes"]) - 1)
    sun_dir = (0.2, -1.0, 0.25)
    norm = math.sqrt(sum(v * v for v in sun_dir))
    lights.append({"name": "sun", "type": "directional", "color": [1.0, 1.0, 1.0], "intensity": 3.0})
    doc["nodes"].append({"name": "sun", "rotation": _quat_from_to((0.0, 0.0, -1.0), tuple(v / norm for v in sun_dir)),
                         "extensions": {"KHR_lights_punctual": {"light": len(lights) - 1}}})
    doc["scenes"][0]["nodes"].append(len(doc["nodes"]) - 1)
    doc["extensions"] = {"KHR_lights_punctual": {"lights": lights}}
    yaw = math.radians(-90.0)  # -Z (the view direction) rotated about +Y by -90 deg = +X
    doc["cameras"] = [{"name": "atrium", "type": "perspective",
                       "perspective": {"yfov": 1.0, "znear": 0.1, "zfar": 100.0}}]
    doc["nodes"].append({"name": "camera", "camera": 0, "translation": [-11.0, 1.7, 0.0],
                         "rotation": [0.0, math.sin(yaw / 2), 0.0, math.cos(yaw / 2)]})
    doc["scenes"][0]["nodes"].append(len(doc["nodes"]) - 1)
    return (json.dumps(doc, indent=1, ensure_ascii=False) + "\n").encode("utf-8")


def fixtures() -> dict[Path, bytes]:
    out = {OUT / "bad" / n: b for n, b in bad_fixtures().items()}
    out.update({OUT / "ini" / n: b for n, b in ini_fixtures().items()})
    out.update({OUT / "bad" / n: b for n, b in pack_fixtures().items()})
    out[OUT / "pack" / "tiny.shaderpack"] = tiny_pack()
    out[OUT / "reference_scene.gltf"] = reference_scene()  # plan F5 Task 5
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if a committed fixture is stale or missing")
    args = ap.parse_args(argv)
    stale = []
    for path, data in fixtures().items():
        if args.check:
            if not path.is_file() or path.read_bytes() != data:
                stale.append(str(path.relative_to(REPO)))
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    if stale:
        print("make_f05_assets: stale or missing: " + ", ".join(stale), file=sys.stderr)
        return 1
    print(f"make_f05_assets: {len(fixtures())} fixtures {'up to date' if args.check else 'written'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
