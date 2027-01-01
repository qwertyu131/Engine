"""Pack the loose shader library into one versioned .shaderpack per runtime target (plan F5 Task 4, spec 5.4).

Usage:
    python scripts/pack_shaders.py --in <library out> --out <dir> [--targets spirv,dxbc,dxil]

Reads <library out>/summary.json (scripts/compile_shaders.py --library) and, for every item with status "ok" of a
listed target, the blob <library out>/<output> and its reflection (<output> with ".refl.json"). Writes
<out>/<target>.shaderpack (temp file + rename) with the entries sorted by (shader, entry, key), so the bytes are
reproducible, and prints "pack <target>: <entries> entries, <keys> keys, <bytes> bytes" (keys = distinct
(shader, key) pairs of the target, for information), then "budget <target>: max <N> keys (<shader>) <= 64": the largest
key count of one shader of the target and that shader (the first by name on a tie; plan F6 Task 1, F5 carry-over).

msl: shaderc writes text that only Apple's compiler checks (status "pendingCi"). The blob is <name>.metallib next to
<name>.metal, made on macOS by scripts/build_metallib.py; without it the run exits 2.

Budget (spec K-A): at most 64 permutation keys per shader per target; over it the run exits 1 with
"<target> <shader>: <n> permutation keys > 64 (K-A)" and writes nothing for that target.

Format v1, little-endian (engine/rhi/ShaderPack.h reads it with bounds checks):
    header (32 bytes)  magic "ENGSPACK", u32 version = 1, u32 entryCount, u32 target (0 spirv, 1 dxbc,
                       2 dxil, 3 wgsl, 4 glsl-es300, 5 glsl-es320, 6 msl: new values of the v1 field),
                       u32 stringTableOffset, u64 fileSize
    entries (48 bytes each, sorted by (shader, entry, key))
                       u32 shaderName, u32 entryName, u32 keyName   offsets into the string table (from its start)
                       u32 stage (0 vs, 1 fs, 2 cs), u64 blobOffset, u64 blobSize, u64 reflOffset, u32 reflSize,
                       u32 reserved = 0                               (offsets from the file start)
    string table       at stringTableOffset = 32 + 48 * entryCount: NUL-terminated UTF-8 names (<= 255 bytes each,
                       each distinct name once, in first-use order); it ends where the first entry's data starts
    data               per entry, 8-byte aligned (zero padding before it): the blob, then its reflection JSON
                       (reflOffset = blobOffset + blobSize), then the FNV-1a 64 of blob + reflection (u64)
    Limits: entryCount <= 4096; every region inside fileSize; entry data regions do not overlap; (shader, entry, key)
    unique.

Exit codes: 0 ok, 1 budget exceeded, 2 usage / IO / malformed summary. Stdlib only.
"""
from __future__ import annotations

import argparse
import json
import os
import struct
import sys
from dataclasses import dataclass
from pathlib import Path

MAGIC = b"ENGSPACK"
VERSION = 1
HEADER = struct.Struct("<8sIIIIQ")  # 32 bytes
ENTRY = struct.Struct("<IIIIQQQII")  # 48 bytes
# = engine/rhi/ShaderLibrary.cpp shaderTargets()
TARGETS = {"spirv": 0, "dxbc": 1, "dxil": 2, "wgsl": 3, "glsl-es300": 4, "glsl-es320": 5, "msl": 6}
STAGES = {"vs": 0, "fs": 1, "cs": 2}
MAX_ENTRIES = 4096
MAX_NAME = 255
MAX_KEYS_PER_SHADER = 64
FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3

assert HEADER.size == 32 and ENTRY.size == 48


def fnv1a64(data: bytes) -> int:
    h = FNV_OFFSET
    for b in data:
        h ^= b
        h = (h * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
    return h


@dataclass(frozen=True)
class Entry:
    shader: str
    entry: str
    key: str
    stage: int
    blob: bytes
    refl: bytes

    def sort_key(self) -> tuple[bytes, bytes, bytes]:
        return (self.shader.encode(), self.entry.encode(), self.key.encode())


class PackError(Exception):
    pass


def build_pack(target: str, entries: list[Entry], *, validate: bool = True) -> bytes:
    """The .shaderpack bytes of `entries` (sorted here). validate=False lets make_f05_assets.py write hostile names."""
    if target not in TARGETS:
        raise PackError(f"unknown target '{target}'")
    ordered = sorted(entries, key=Entry.sort_key)
    if validate:
        if len(ordered) > MAX_ENTRIES:
            raise PackError(f"{len(ordered)} entries > {MAX_ENTRIES}")
        for a, b in zip(ordered, ordered[1:]):
            if a.sort_key() == b.sort_key():
                raise PackError(f"duplicate entry {a.shader}.{a.entry} {a.key}")
    strings = bytearray()
    offsets: dict[str, int] = {}

    def name(s: str) -> int:
        if s not in offsets:
            raw = s.encode("utf-8")
            if validate and (len(raw) > MAX_NAME or b"\0" in raw or not raw):
                raise PackError(f"bad name '{s[:40]}'")
            offsets[s] = len(strings)
            strings.extend(raw + b"\0")
        return offsets[s]

    name_refs = [(name(e.shader), name(e.entry), name(e.key)) for e in ordered]
    string_table = HEADER.size + ENTRY.size * len(ordered)
    pos = string_table + len(strings)
    data = bytearray()
    records = []
    for e, (sn, en, kn) in zip(ordered, name_refs):
        pad = (-pos) % 8
        data.extend(b"\0" * pad)
        pos += pad
        blob_off = pos
        refl_off = blob_off + len(e.blob)
        data.extend(e.blob)
        data.extend(e.refl)
        data.extend(struct.pack("<Q", fnv1a64(e.blob + e.refl)))
        pos = refl_off + len(e.refl) + 8
        records.append(ENTRY.pack(sn, en, kn, e.stage, blob_off, len(e.blob), refl_off, len(e.refl), 0))
    file_size = pos
    out = bytearray(HEADER.pack(MAGIC, VERSION, len(ordered), TARGETS[target], string_table, file_size))
    for r in records:
        out.extend(r)
    out.extend(strings)
    out.extend(data)
    assert len(out) == file_size
    return bytes(out)


def library_entries(lib: Path, target: str) -> list[Entry]:
    summary_path = lib / "summary.json"
    try:
        summary = json.loads(summary_path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise PackError(f"cannot read {summary_path}: {e}") from e
    items = summary.get("items")
    if not isinstance(items, list):
        raise PackError(f"{summary_path}: no 'items' list")
    compiled = "pendingCi" if target == "msl" else "ok"
    out = []
    for it in items:
        if not isinstance(it, dict) or it.get("target") != target or it.get("status") != compiled:
            continue
        try:
            blob_path = lib / it["output"]
            refl_path = blob_path.with_name(blob_path.name[: -len(blob_path.suffix)] + ".refl.json")
            stage = STAGES[it["stage"]]
            if target == "msl":
                blob_path = blob_path.with_suffix(".metallib")
                if not blob_path.is_file():
                    raise PackError(f"{blob_path.relative_to(lib).as_posix()} missing: run scripts/build_metallib.py on macOS")
            out.append(Entry(it["shader"], it["entry"], it["key"], stage, blob_path.read_bytes(), refl_path.read_bytes()))
        except (KeyError, TypeError) as e:
            raise PackError(f"{summary_path}: malformed item {it.get('id', '?')}: {e}") from e
        except OSError as e:
            raise PackError(f"cannot read {e.filename}: {e.strerror}") from e
    return out


def budget_errors(target: str, entries: list[Entry]) -> list[str]:
    keys: dict[str, set[str]] = {}
    for e in entries:
        keys.setdefault(e.shader, set()).add(e.key)
    return [f"{target} {shader}: {len(k)} permutation keys > {MAX_KEYS_PER_SHADER} (K-A)"
            for shader, k in sorted(keys.items()) if len(k) > MAX_KEYS_PER_SHADER]


def budget_line(target: str, entries: list[Entry]) -> str:
    keys: dict[str, set[str]] = {}
    for e in entries:
        keys.setdefault(e.shader, set()).add(e.key)
    shader, n = max(sorted(keys.items()), key=lambda kv: len(kv[1]), default=("-", set()))
    return f"budget {target}: max {len(n)} keys ({shader}) <= {MAX_KEYS_PER_SHADER}"


def write_atomic(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, path)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--in", dest="inp", required=True, help="the compile_shaders.py --library output directory")
    ap.add_argument("--out", required=True, help="directory for <target>.shaderpack")
    ap.add_argument("--targets", default="spirv,dxbc,dxil", help=f"comma-separated runtime targets ({', '.join(TARGETS)})")
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    targets = [t for t in args.targets.split(",") if t]
    bad = [t for t in targets if t not in TARGETS]
    if bad or not targets:
        print(f"pack_shaders: unknown target(s) {', '.join(bad) or '(none)'}; expected {', '.join(TARGETS)}", file=sys.stderr)
        return 2
    status = 0
    for target in targets:
        try:
            entries = library_entries(Path(args.inp), target)
        except PackError as e:
            print(f"pack_shaders: {e}", file=sys.stderr)
            return 2
        errors = budget_errors(target, entries)
        if errors:
            for msg in errors:
                print(msg, file=sys.stderr)
            status = 1
            continue
        try:
            data = build_pack(target, entries)
        except PackError as e:
            print(f"pack_shaders: {target}: {e}", file=sys.stderr)
            return 2
        write_atomic(Path(args.out) / f"{target}.shaderpack", data)
        keys = len({(e.shader, e.key) for e in entries})
        print(f"pack {target}: {len(entries)} entries, {keys} keys, {len(data)} bytes")
        print(budget_line(target, entries))
    return status


if __name__ == "__main__":
    sys.exit(main())
