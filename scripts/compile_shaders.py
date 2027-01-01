"""Compile every glTF PBR permutation for every target and validate it (plan F1 Task 4).

Usage:
    python scripts/compile_shaders.py --out build/shaders [--jobs N] [--shaderc <shaderc.exe>]
                                      [--permutations shaders/pbr/permutations.json]
                                      [--dxbc-path direct|cross]
    python scripts/compile_shaders.py --library shaders/library.json --targets spirv,dxbc,dxil
                                      --out build/<preset>/shaders [--jobs N] [--shaderc <shaderc.exe>]
                                      [--msl-platform macos|ios]

For every (target, define set, entry) of shaders/pbr/permutations.json, runs
    shaderc compile --src <source> --entry <e> --stage <s> --target <t> --define K=V... --out <dir> --validate
with one output directory per target and define set: <out>/<target>/<key>/ (key e.g.
T2_SKIN1_MORPH0_UNLIT0_LAYER0_TRANS0_INST0: the axes only), so parallel jobs never write the same file. Defines are passed in
a canonical order (axes, then fixed ones) so the same permutation always produces the same command. Plan F6 Task 4:
"exclusive" pairs of axes are never both 1 (pbr: FG_UNLIT excludes the LAYER / TRANS feature groups).
"targetAxisOff" entries ({"target", "axis", "reason"}) build no define set with that axis at 1 for that target (plan F6
Task 5; no shader needs it since plan F10 Task 5). "targetDefines" entries ({"targets", "whenAny", "define"}, plan F10
Task 5) add the define "NAME=VALUE" to the define sets of those targets with one of the "whenAny" axes at 1, or to all of
them without "whenAny"; it is not in the key (pbr: the packed material slots of the web targets, which have 16 texture units). "tierAxisOff" entries ({"TIER",
"axis", "reason"}) build no define set with that axis at 1 for one tier of every target (plan F8 Task 7: no FG_INSTANCED
at T0).

Library mode (plan F2 Task 2; the CMake target `shaders`): --library lists permutation files (one per
shader); every shader is compiled into <out>/<shader>/<target>/<key>/ (shader = source file stem), the
layout engine/rhi ShaderLibrary reads. --targets keeps only the given targets (the RHI backends'). A
permutation file without a TIER axis has no tiers and the single key "default".
A dxbc target may list "dxbcPaths": ["cross", "direct"] (plan F2 Task 4): each path is compiled; the cross
output keeps the permutation key, the direct output gets the key "<key>-direct". A per-target path wins
over --dxbc-path.
A dxbc target of a shader WITHOUT a TIER axis may set "tier0Variant": true (plan F2 Task 7): it is also
compiled with TIER=0 (shaderc then emits SM 4.0, vs_4_0 / ps_4_0, for D3D11 FL10_x = T0) under the key
"<key>-t0" (cross path); the "<key>" output stays SM 5.0.
A glsl-es300 target of a shader WITHOUT a TIER axis is compiled with TIER=0 under the key "<key>-t0" only (plan F10
Task 2): every tier 0 device loads that key (engine/rhi ShaderLibrary.h tierKey), and ES 3.0 has no other tier.

Writes <out>/summary.json:
    {"total", "ok", "failed": [{"id", "target", "stage", "key", "error"}], "pendingCi": [id...], "msTotal",
     "msCompileSum", "shaderc", "dxbcPath", "items": [{"id", "target", "entry", "stage", "key", "defines",
     "status", "ms", "bytes", "output"}]}
    ok        = compiled and passed its validator;
    pendingCi = compiled, validation runs only on the macOS CI job (MSL, spec K2) - never counted as ok;
    failed    = compile or validation failure, or shaderc exit 2 (usage / tool missing);
    msTotal   = wall-clock time of the whole run; ms per item = wall-clock time of its shaderc process.

Hosts other than Windows: shaderc compiles spirv and msl only (plan F12 Task 3), so pass --targets there; the jobs of
any other target are "failed" items that name the reason.

Exit codes: 0 no failure, 1 any failure, 2 usage error / shaderc not found / invalid permutations file.
Stdlib only.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import itertools
import json
import os
import re
import subprocess
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable

REPO = Path(__file__).resolve().parents[1]
DEFAULT_PERMUTATIONS = REPO / "shaders" / "pbr" / "permutations.json"
TARGETS = ["dxil", "dxbc", "spirv", "msl", "glsl-es300", "glsl-es320", "wgsl"]  # shaderc order
# Spec K-A: <= 64 keys per shader per target; dxbc carries two tiers (T0 + T1, plan F2 Task 7), so 32 define sets per
# tier per target per stage, counted after the "exclusive" and "tierAxisOff" rules (pbr: T0 20, T1 / T2 30).
MAX_PER_TIER_PER_TARGET_PER_STAGE = 32
KEY_NAMES = {"TIER": "T", "FG_SKIN": "SKIN", "FG_MORPH": "MORPH", "FG_UNLIT": "UNLIT",
             "FG_CLEARCOAT_SHEEN_SPEC": "LAYER", "FG_TRANSMISSION_VOLUME": "TRANS",  # plan F6 Task 4
             "FG_INSTANCED": "INST"}  # plan F8 Task 7
RESULT_LINE = re.compile(r"-> (?P<path>.+?) \[(?P<status>passed|PENDING-CI)\]\s*$")

Runner = Callable[[list[str]], "tuple[int, str, str]"]


DEFAULT_KEY = "default"  # key of a shader without permutation axes
DXBC_PATHS = {"cross", "direct"}


@dataclass
class Job:
    target: str
    entry: str
    stage: str
    key: str
    defines: dict[str, str] = field(default_factory=dict)
    shader: str = ""  # source file stem
    source: Path | None = None
    library: bool = False  # library mode: id and output directory are prefixed with the shader name
    dxbc_path: str | None = None  # from the target's "dxbcPaths"; None = the run's --dxbc-path / shaderc default

    @property
    def id(self) -> str:
        base = f"{self.target}/{self.key}/{self.entry}"
        return f"{self.shader}/{base}" if self.library else base

    def out_dir(self, root: Path) -> Path:
        return (root / self.shader if self.library else root) / self.target / self.key


def load_permutations(path: Path) -> dict:
    perms = json.loads(Path(path).read_text(encoding="utf-8"))
    check_permutations(perms)
    return perms


def check_permutations(perms: dict) -> None:
    """Raises ValueError unless 'excluded' is exactly the complement of each target's 'tiers'.
    Without a TIER axis, targets carry no tiers and nothing is excluded. Plan F6 Task 4: every 'exclusive' entry is a
    pair of non-TIER axis names (define sets where both are 1 are not built)."""
    unknown = set(perms["targets"]) - set(TARGETS)
    if unknown:
        raise ValueError(f"unknown targets in permutations file: {sorted(unknown)}")
    for pair in perms.get("exclusive", []):
        if not isinstance(pair, list) or len(pair) != 2:
            raise ValueError(f"exclusive: {pair!r} is not a pair of axis names")
        for axis in pair:
            if axis not in perms["axes"]:
                raise ValueError(f"exclusive: unknown axis {axis}")
            if axis == "TIER":
                raise ValueError("exclusive: TIER cannot be exclusive (use 'tiers' / 'excluded')")
    for e in perms.get("targetAxisOff", []):
        if not isinstance(e, dict):
            raise ValueError(f"targetAxisOff: {e!r} is not an object")
        if e.get("target") not in perms["targets"]:
            raise ValueError(f"targetAxisOff: unknown target {e.get('target')}")
        if e.get("axis") not in perms["axes"]:
            raise ValueError(f"targetAxisOff: unknown axis {e.get('axis')}")
        if e["axis"] == "TIER":
            raise ValueError("targetAxisOff: TIER cannot be switched off (use 'tiers' / 'excluded')")
        if not isinstance(e.get("reason"), str) or not e["reason"]:
            raise ValueError(f"targetAxisOff: {e['target']} {e['axis']} needs a reason")
    for e in perms.get("targetDefines", []):
        if not isinstance(e, dict):
            raise ValueError(f"targetDefines: {e!r} is not an object")
        name, eq, value = str(e.get("define")).partition("=")
        if not name.isidentifier() or not eq or not value:
            raise ValueError(f"targetDefines: {e.get('define')!r} is not NAME=VALUE")
        if name in perms["axes"]:
            raise ValueError(f"targetDefines: {name} is an axis")
        for field_name in ("targets", "whenAny"):
            if field_name == "whenAny" and field_name not in e:
                continue  # every define set
            if not isinstance(e.get(field_name), list) or not e[field_name]:
                raise ValueError(f"targetDefines: {name} needs {field_name}")
        for target in e["targets"]:
            if target not in perms["targets"]:
                raise ValueError(f"targetDefines: unknown target {target}")
        for axis in e.get("whenAny", []):
            if axis not in perms["axes"]:
                raise ValueError(f"targetDefines: unknown axis {axis}")
            if axis == "TIER":
                raise ValueError("targetDefines: TIER is not an on / off axis")
    for e in perms.get("tierAxisOff", []):
        if not isinstance(e, dict):
            raise ValueError(f"tierAxisOff: {e!r} is not an object")
        if e.get("TIER") not in perms["axes"].get("TIER", []):
            raise ValueError(f"tierAxisOff: unknown TIER {e.get('TIER')}")
        if e.get("axis") not in perms["axes"]:
            raise ValueError(f"tierAxisOff: unknown axis {e.get('axis')}")
        if e["axis"] == "TIER":
            raise ValueError("tierAxisOff: TIER cannot be switched off (use 'tiers' / 'excluded')")
        if not isinstance(e.get("reason"), str) or not e["reason"]:
            raise ValueError(f"tierAxisOff: TIER {e['TIER']} {e['axis']} needs a reason")
    for target, spec in perms["targets"].items():
        paths = spec.get("dxbcPaths")
        if paths is None:
            continue
        if target != "dxbc":
            raise ValueError(f"{target}: 'dxbcPaths' is only valid for the dxbc target")
        if not paths or len(set(paths)) != len(paths) or not set(paths) <= DXBC_PATHS:
            raise ValueError(f"dxbc: 'dxbcPaths' must be distinct values of {sorted(DXBC_PATHS)}, got {paths}")
    for target, spec in perms["targets"].items():
        if "tier0Variant" not in spec:
            continue
        if target != "dxbc":
            raise ValueError(f"{target}: 'tier0Variant' is only valid for the dxbc target")
        if "TIER" in perms["axes"]:
            raise ValueError("dxbc: 'tier0Variant' is only valid without a TIER axis (list tier 0 in 'tiers')")
        if not isinstance(spec["tier0Variant"], bool):
            raise ValueError("dxbc: 'tier0Variant' must be true or false")
    if "TIER" not in perms["axes"]:
        if any(spec.get("tiers") for spec in perms["targets"].values()) or perms.get("excluded"):
            raise ValueError("'tiers' / 'excluded' need a TIER axis")
        return
    all_tiers = set(perms["axes"]["TIER"])
    per_tier = dict.fromkeys(all_tiers, 0)
    for values in itertools.product(*perms["axes"].values()):
        defines = {a: str(x) for a, x in zip(perms["axes"], values)}
        if not excluded_by_exclusive(perms, defines) and not excluded_for_tier(perms, defines):
            per_tier[int(defines["TIER"])] += 1
    for target, spec in perms["targets"].items():
        tiers = set(spec["tiers"])
        if not tiers <= all_tiers:
            raise ValueError(f"{target}: tiers {sorted(tiers - all_tiers)} are not on the TIER axis")
        excluded: set[int] = set()
        for e in perms.get("excluded", []):
            if e["target"] == target:
                excluded |= set(e["TIER"])
        if excluded & tiers or excluded | tiers != all_tiers:
            raise ValueError(f"{target}: 'excluded' TIER {sorted(excluded)} is not the complement of tiers "
                             f"{sorted(tiers)}")
        other = max((per_tier[t] for t in tiers), default=0)
        if other > MAX_PER_TIER_PER_TARGET_PER_STAGE:
            raise ValueError(f"{target}: {other} define sets per tier per stage > {MAX_PER_TIER_PER_TARGET_PER_STAGE}")


def excluded_by_exclusive(perms: dict, defines: dict[str, str]) -> bool:
    """Plan F6 Task 4: a define set with both axes of an 'exclusive' pair at 1 (FG_UNLIT excludes the lit groups)."""
    return any(defines.get(a) == "1" and defines.get(b) == "1" for a, b in perms.get("exclusive", []))


def excluded_for_target(perms: dict, target: str, defines: dict[str, str]) -> bool:
    """Plan F6 Task 5: a define set with a 'targetAxisOff' axis at 1 for `target`."""
    return any(e["target"] == target and defines.get(e["axis"]) == "1" for e in perms.get("targetAxisOff", []))


def excluded_for_tier(perms: dict, defines: dict[str, str]) -> bool:
    """Plan F8 Task 7: a define set with a 'tierAxisOff' axis at 1 at that tier."""
    return any(defines.get("TIER") == str(e["TIER"]) and defines.get(e["axis"]) == "1"
               for e in perms.get("tierAxisOff", []))


def target_defines(perms: dict, target: str, defines: dict[str, str]) -> dict[str, str]:
    """Plan F10 Task 5: the "targetDefines" of `target` for this define set."""
    return dict(e["define"].split("=", 1) for e in perms.get("targetDefines", [])
                if target in e["targets"] and ("whenAny" not in e or any(defines.get(a) == "1" for a in e["whenAny"])))


def permutation_key(defines: dict[str, str]) -> str:
    return "_".join(f"{KEY_NAMES[k]}{v}" for k, v in defines.items() if k in KEY_NAMES) or DEFAULT_KEY


def expand_jobs(perms: dict, targets: list[str] | None = None, library: bool = False) -> list[Job]:
    """Every (target, define set, entry), targets in shaderc order, define sets in axis order.
    `targets` filters the targets; `library` selects the <out>/<shader>/<target>/<key> layout."""
    axes = list(perms["axes"].items())
    src = (REPO / perms["source"]).resolve()  # "source" is repo-relative
    stem = src.stem
    jobs: list[Job] = []
    for target in [t for t in TARGETS if t in perms["targets"] and (targets is None or t in targets)]:
        tiers = set(perms["targets"][target].get("tiers", []))
        for values in itertools.product(*[v for _, v in axes]):
            defines = {k: str(v) for (k, _), v in zip(axes, values)}
            if "TIER" in defines and int(defines["TIER"]) not in tiers:
                continue
            if (excluded_by_exclusive(perms, defines) or excluded_for_target(perms, target, defines)
                    or excluded_for_tier(perms, defines)):
                continue
            key = permutation_key(defines)  # the axes only: a "fixed" define never names a key (plan F6 Task 4)
            defines.update({k: str(v) for k, v in perms.get("fixed", {}).items()})
            defines.update(target_defines(perms, target, defines))
            if target == "glsl-es300" and "TIER" not in perms["axes"]:
                t0 = {"TIER": "0", **defines}
                for e in perms["entries"]:
                    jobs.append(Job(target, e["entry"], e["stage"], f"{key}-t0", t0, stem, src, library))
                continue
            for path in perms["targets"][target].get("dxbcPaths", [None]):
                path_key = f"{key}-direct" if path == "direct" else key
                for e in perms["entries"]:
                    jobs.append(Job(target, e["entry"], e["stage"], path_key, dict(defines), stem, src, library, path))
            if perms["targets"][target].get("tier0Variant"):
                t0 = {"TIER": "0", **defines}
                for e in perms["entries"]:
                    jobs.append(Job(target, e["entry"], e["stage"], f"{key}-t0", t0, stem, src, library, "cross"))
    # Stable order: target (shaderc order), permutation key, entry.
    jobs.sort(key=lambda j: (TARGETS.index(j.target), j.key, j.entry))
    return jobs


def load_library(path: Path) -> list[dict]:
    """The permutation files listed by a library file ({"shaders": [repo-relative paths]})."""
    lib = json.loads(Path(path).read_text(encoding="utf-8"))
    return [load_permutations(REPO / rel) for rel in lib["shaders"]]


def default_shaderc(host: str = sys.platform, repo: Path = REPO) -> Path | None:
    """The newest shaderc in the build directory of the host's preset."""
    preset, exe = ("win-msvc", "shaderc.exe") if host == "win32" else ("linux-clang", "shaderc")
    candidates = [repo / "build" / preset / "tools" / "shaderc" / cfg / exe
                  for cfg in ("Release", "RelWithDebInfo", "Debug")]
    existing = [c for c in candidates if c.is_file()]
    return max(existing, key=lambda p: p.stat().st_mtime) if existing else None


def run_process(cmd: list[str]) -> tuple[int, str, str]:
    p = subprocess.run(cmd, capture_output=True)
    return p.returncode, p.stdout.decode("utf-8", "replace"), p.stderr.decode("utf-8", "replace")


def command(shaderc: Path, src: Path, job: Job, out: Path, dxbc_path: str | None,
            msl_platform: str | None = None) -> list[str]:
    cmd = [str(shaderc), "compile", "--src", str(src), "--entry", job.entry, "--stage", job.stage,
           "--target", job.target]
    for k, v in job.defines.items():
        cmd += ["--define", f"{k}={v}"]
    cmd += ["--out", str(out), "--validate"]
    path = job.dxbc_path or dxbc_path
    if path and job.target == "dxbc":
        cmd += ["--dxbc-path", path]
    if msl_platform and job.target == "msl":
        cmd += ["--msl-platform", msl_platform]
    return cmd


def run_job(runner: Runner, shaderc: Path, src: Path, job: Job, out_root: Path, dxbc_path: str | None,
            msl_platform: str | None = None) -> dict:
    out = job.out_dir(out_root)
    start = time.perf_counter()
    rc, stdout, stderr = runner(command(shaderc, src, job, out, dxbc_path, msl_platform))
    ms = (time.perf_counter() - start) * 1000.0
    item = {"id": job.id, "target": job.target, "entry": job.entry, "stage": job.stage, "key": job.key,
            "defines": job.defines, "ms": round(ms, 1)}
    if job.library:
        item["shader"] = job.shader
    if job.target == "dxbc":
        item["dxbcPath"] = job.dxbc_path or dxbc_path or "shaderc default"
    m = None
    for line in stdout.splitlines():
        m = RESULT_LINE.search(line) or m
    if rc == 0 and m:
        path = Path(m.group("path"))
        item["status"] = "pendingCi" if m.group("status") == "PENDING-CI" else "ok"
        item["bytes"] = path.stat().st_size if path.is_file() else None
        try:
            item["output"] = path.resolve().relative_to(out_root.resolve()).as_posix()
        except ValueError:
            item["output"] = str(path)
    else:
        item["status"] = "failed"
        reason = f"shaderc exit {rc}" if rc != 0 else "shaderc printed no validation status"
        item["error"] = (reason + ":\n" + (stderr + stdout).strip()).strip()
    return item


def main(argv: list[str] | None = None, runner: Runner = run_process) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", required=True, type=Path, help="output directory (created)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--shaderc", type=Path, help="shaderc executable (default: newest build/win-msvc one, "
                                                 "build/linux-clang on Linux)")
    ap.add_argument("--permutations", type=Path, default=DEFAULT_PERMUTATIONS)
    ap.add_argument("--dxbc-path", choices=["direct", "cross"], help="passed to shaderc for the dxbc target")
    ap.add_argument("--msl-platform", choices=["macos", "ios"], help="passed to shaderc for the msl target (default macos)")
    ap.add_argument("--library", type=Path, help="library file: compile every listed shader into "
                                                 "<out>/<shader>/<target>/<key>/ (overrides --permutations)")
    ap.add_argument("--targets", help="comma-separated targets to keep (default: all of each file)")
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0

    shaderc = args.shaderc or default_shaderc()
    if shaderc is None or not Path(shaderc).is_file():
        print("compile_shaders: tool not found: shaderc (build the 'shaderc' target, or pass --shaderc)",
              file=sys.stderr)
        return 2
    targets = None
    if args.targets:
        targets = [t.strip() for t in args.targets.split(",") if t.strip()]
        bad = [t for t in targets if t not in TARGETS]
        if bad:
            print(f"compile_shaders: unknown target(s) {bad}; known: {', '.join(TARGETS)}", file=sys.stderr)
            return 2
    library = args.library is not None
    source_file = args.library if library else args.permutations
    try:
        all_perms = load_library(args.library) if library else [load_permutations(args.permutations)]
    except (OSError, ValueError, KeyError) as e:
        print(f"compile_shaders: invalid {'library' if library else 'permutations'} file '{source_file}': {e}",
              file=sys.stderr)
        return 2
    jobs = [j for perms in all_perms for j in expand_jobs(perms, targets, library)]
    out_root: Path = args.out
    out_root.mkdir(parents=True, exist_ok=True)

    start = time.perf_counter()
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        items = list(pool.map(lambda j: run_job(runner, Path(shaderc), j.source, j, out_root, args.dxbc_path,
                                                args.msl_platform), jobs))
    ms_total = (time.perf_counter() - start) * 1000.0

    failed = [{"id": i["id"], "target": i["target"], "stage": i["stage"], "key": i["key"], "error": i["error"]}
              for i in items if i["status"] == "failed"]
    summary = {
        "total": len(items),
        "ok": sum(1 for i in items if i["status"] == "ok"),
        "failed": failed,
        "pendingCi": [i["id"] for i in items if i["status"] == "pendingCi"],
        "msTotal": round(ms_total, 1),
        "msCompileSum": round(sum(i["ms"] for i in items), 1),
        "shaderc": str(shaderc),
        "dxbcPath": args.dxbc_path or "shaderc default",
        "library": str(args.library) if library else None,
        "items": items,
    }
    (out_root / "summary.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    for f in failed:
        print(f"FAILED {f['id']}: {f['error']}", file=sys.stderr)
    print(f"compile_shaders: total {summary['total']}, ok {summary['ok']}, failed {len(failed)}, "
          f"pendingCi {len(summary['pendingCi'])}, {summary['msTotal'] / 1000.0:.1f} s -> {out_root / 'summary.json'}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
