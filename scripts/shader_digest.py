"""The digest of the compiled shaders (plan F10 Task 2): proves that a change left the existing outputs as they were.

Usage:
    python scripts/shader_digest.py --dir <library out> [--targets spirv,dxbc,dxil] --write <digest.json>
    python scripts/shader_digest.py --dir <library out> [--targets spirv,dxbc,dxil] --check <digest.json>

<library out> is the output directory of scripts/compile_shaders.py --library (<build>/shaders). summary.json says which
outputs belong to it, so files of an earlier build do not count. Per output, named <shader>/<target>/<key>/<entry>:
    blob         SHA-256 of the file
    reflection   SHA-256 of the canonical JSON (sorted, no white space) of the fields in FIELDS. A field that a later phase
                 adds is left out, so it is no change; a different value of a known field is one.

--write    replaces the digests of --targets in the file and keeps those of its other targets
--check    prints every changed or missing output, then "<n> checked (<target> <n>, ...), <c> changed, <m> missing,
           <a> added". An output without a digest is "added" and no failure
--targets  default spirv,dxbc,dxil: what the shader build of every Windows tree makes. msl is not among them: compile it
           with `compile_shaders.py --library shaders/library.json --targets msl --out <dir>`, then name it here

Exit codes: 0 ok, 1 something changed or is missing, 2 usage / IO / no digest or no output of a target. Stdlib only.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import sys
from pathlib import Path

DEFAULT_TARGETS = "spirv,dxbc,dxil"
COMPILED = ("ok", "pendingCi")  # compile_shaders.py: pendingCi = compiled, validated by the macOS job only (msl)
# The reflection of shaderc before plan F10 (tools/shaderc/Reflection.cpp toJson, main.cpp).
FIELDS = {"stage", "entry", "target", "pushConstants", "renderTargets", "dxbcPath", "shaderModel", "resources", "vertexInputs"}
RESOURCE_FIELDS = {"name", "kind", "space", "index", "arraySize", "sizeBytes", "targetBinding"}


class DigestError(Exception):
    pass


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def canonical_reflection(raw: bytes) -> bytes:
    j = json.loads(raw)
    j = {k: v for k, v in j.items() if k in FIELDS}
    j["resources"] = [{k: v for k, v in r.items() if k in RESOURCE_FIELDS} for r in j["resources"]]
    return json.dumps(j, sort_keys=True, separators=(",", ":"), ensure_ascii=True).encode("ascii")


def digests(lib: Path, targets: list[str]) -> dict[str, dict[str, list[str]]]:
    """{target: {name: [blob SHA-256, reflection SHA-256]}} of the compiled outputs in `lib`."""
    path = lib / "summary.json"
    out: dict[str, dict[str, list[str]]] = {t: {} for t in targets}
    try:
        for it in json.loads(path.read_text(encoding="utf-8"))["items"]:
            if it["target"] not in out or it["status"] not in COMPILED:
                continue
            path = lib / it["output"]
            blob = path.read_bytes()
            path = path.with_name(path.name[: -len(path.suffix)] + ".refl.json")
            name = f"{it['shader']}/{it['target']}/{it['key']}/{it['entry']}"
            out[it["target"]][name] = [sha256(blob), sha256(canonical_reflection(path.read_bytes()))]
    except OSError as e:
        raise DigestError(f"cannot read {e.filename}: {e.strerror}") from e
    except (ValueError, KeyError, TypeError, AttributeError) as e:
        raise DigestError(f"{path}: malformed: {e!r}") from e
    if empty := [t for t in targets if not out[t]]:
        raise DigestError(f"{lib}: no output of: {', '.join(empty)}")
    return out


def read_file(path: Path) -> dict[str, dict[str, list[str]]]:
    try:
        targets = json.loads(path.read_text(encoding="utf-8"))["targets"]
        if not isinstance(targets, dict):
            raise ValueError("'targets' is not an object")
        return targets
    except OSError as e:
        raise DigestError(f"cannot read {path}: {e.strerror}") from e
    except (ValueError, KeyError, TypeError) as e:
        raise DigestError(f"{path}: malformed: {e!r}") from e


def write_file(path: Path, targets: dict[str, dict[str, list[str]]]) -> None:
    """One line per output, so a diff names what changed."""
    blocks = []
    for t in sorted(targets):
        lines = [f"      {json.dumps(n)}: {json.dumps(targets[t][n])}" for n in sorted(targets[t])]
        blocks.append(f"    {json.dumps(t)}: {{\n" + ",\n".join(lines) + "\n    }")
    text = ('{\n  "comment": "scripts/shader_digest.py: <shader>/<target>/<key>/<entry>: [blob, reflection] SHA-256",\n'
            '  "targets": {\n' + ",\n".join(blocks) + "\n  }\n}\n")
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_bytes(text.encode("utf-8"))
    os.replace(tmp, path)


def check(want: dict[str, dict[str, list[str]]], got: dict[str, dict[str, list[str]]]) -> int:
    changed = missing = added = 0
    for t in sorted(got):
        for name in sorted(want[t].keys() | got[t].keys()):
            if name not in want[t]:
                added += 1
            elif name not in got[t]:
                missing += 1
                print(f"missing: {name}")
            elif want[t][name] != got[t][name]:
                changed += 1
                parts = [p for p, a, b in zip(("blob", "reflection"), want[t][name], got[t][name]) if a != b]
                print(f"changed: {name} ({', '.join(parts)})")
    if rest := sorted(want.keys() - got.keys()):
        print(f"not checked: {', '.join(rest)} (name it with --targets)")
    per = ", ".join(f"{t} {len(want[t])}" for t in sorted(got))
    print(f"shader_digest: {sum(len(want[t]) for t in got)} checked ({per}), {changed} changed, {missing} missing, "
          f"{added} added")
    return 1 if changed or missing else 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="shader_digest.py", allow_abbrev=False)
    ap.add_argument("--dir", required=True, type=Path, help="output directory of compile_shaders.py --library")
    ap.add_argument("--targets", default=DEFAULT_TARGETS, help=f"comma-separated (default {DEFAULT_TARGETS})")
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--write", type=Path, metavar="FILE")
    mode.add_argument("--check", type=Path, metavar="FILE")
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    targets = [t for t in args.targets.split(",") if t]
    try:
        if not targets:
            raise DigestError("--targets is empty")
        if args.check:
            want = read_file(args.check)
            if unknown := [t for t in targets if t not in want]:
                raise DigestError(f"{args.check}: no digests for: {', '.join(unknown)}")
            return check(want, digests(args.dir, targets))
        got = digests(args.dir, targets)
        write_file(args.write, {**(read_file(args.write) if args.write.exists() else {}), **got})
        print(f"shader_digest: wrote {', '.join(f'{t} {len(got[t])}' for t in targets)} -> {args.write}")
        return 0
    except DigestError as e:
        print(f"shader_digest: {e}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
