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
Stdlib only.
"""
from __future__ import annotations

import argparse
import importlib.util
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


def fixtures() -> dict[Path, bytes]:
    out = {OUT / "bad" / n: b for n, b in bad_fixtures().items()}
    out.update({OUT / "ini" / n: b for n, b in ini_fixtures().items()})
    out.update({OUT / "bad" / n: b for n, b in pack_fixtures().items()})
    out[OUT / "pack" / "tiny.shaderpack"] = tiny_pack()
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
