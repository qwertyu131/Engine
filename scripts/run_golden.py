"""Golden-image driver: headless render -> golden batch -> probes -> HTML report (plan F0 Task 5, F2 Task 5).

Usage:
    python scripts/run_golden.py --phase f02 --build-dir build/win-msvc [--config Debug] [--out-dir DIR]

Reads tests/golden/<phase>/cases.json (or, if absent, tests/golden/<phase>/manifest.json):
    {"phase": str, "cases": [ <render case> | <compare case> ... ]}

Render case (rendered by headless, compared against a reference PNG):
    "name": str,                       # plain file name, unique
    "backend": str, "scene": str,      # passed to headless --backend / --scene (a file path is repo-relative)
    "width": int, "height": int,
    "cvars": ["name=value", ...],      # optional, headless --cvar (CommandLine source)
    "bench": int,                      # optional, headless --bench N -> frameTimeMs = frame_ms_avg
    "expectedFail": str,               # optional (plan F3 Task 6, F4 Task 1): the reason a case still fails. Needs
                                       #   "set". Only an image / probe FAIL of a case whose headless exited 0 and
                                       #   wrote its PNG becomes XFAIL (not a run failure); a non-zero headless exit
                                       #   or a missing PNG stays FAIL "headless exited <N>"; a passing case is XPASS,
                                       #   which fails the run. At most floor(10 % of the render cases of its set)
                                       #   cases of a set may carry it (EXPECTED_FAIL_CAP), otherwise the run fails
    "set": str,                        # optional (plan F4 Task 1): the case set the expectedFail cap counts in
    "time": number,                    # optional (plan F4 Task 1): headless --time <seconds> (finite)
    "animations": "default" | "all" | "none" | [int, ...],   # optional: headless --animations (a list: i,j,...)
    "layers": [str, ...],              # optional (plan F4 Task 7): headless --layer <spec> per entry, bottom first
                                       #   (include/engine/LayerSpec.h syntax); exclusive with "animations"
    "d3d11FeatureLevel": "10_0" | "10_1" | "11_0" | "11_1",  # optional, backend d3d11 only:
                                       #   headless --d3d11-feature-level
    "gltfCamera": int,                 # optional (F4 Task 5 review): headless --gltf-camera <index> (>= 0), the
                                       #   asset's own camera at the case's time instead of the fit camera
    "pngChannels": 3 | 4,              # optional, headless --png-channels (3: an RGB render for an RGB reference,
                                       #   e.g. the Sample-Viewer references, whose canvas has no alpha)
    "ref": str,                        # reference PNG, relative to the manifest directory; exactly one of "ref",
                                       #   "hashOnly" and "sameAs" is needed ("ref" and "sameAs" may be together)
    "hashOnly": true,                  # (plan F16 Task 6) no reference image: the render's only check is its line in
                                       #   render_hashes.txt (and its probes / differsFrom). When the baseline is
                                       #   compared and has no line for the case: FAIL "no-hash"
    "thresholdFlip": number,           # optional (golden default 0.05)
    "thresholdReason": str,            # required when thresholdFlip is given (plan F2 Task 5)
    "out": str,                        # optional: headless --out, repo-relative (Review Focus 5:
                                       #   non-ASCII / spaced paths); default <out-dir>/render/<name>.png
    "sg": [str, ...],                  # optional (plan F5 Task 1): headless --sg <v> per entry ("2", "ShadowQuality=0")
    "ini": [str, ...],                 # optional (plan F5 Task 1): headless --ini <repo-relative path> per entry
    "variant": str,                    # optional (plan F6 Task 1): headless --variant <name|index> (a
                                       #   KHR_materials_variants name or index; the option arrives in F6 Task 8)
    "interact": str,                   # optional (plan F16 Task 6): headless --interact <repo-relative script>;
                                       #   exclusive with "animations", "layers", "time" and "bench"
    "differsFrom": {"case": str, "minMeanFlip": number > 0},   # optional (plan F5 Task 1): after both renders, mean
                                       #   FLIP(this, that case) >= minMeanFlip, else FAIL "renders equal to <case>"
                                       #   (computed by golden as a helper comparison "<name>.differsFrom")
    "sameAs": str,                     # optional (plan F5 Task 1): this render's sha256 equals that render case's,
                                       #   else FAIL "differs from <case>". Without "ref", golden compares it with
                                       #   that render (plan F16 Task 6)
    "probes": [ ... ]                  # optional absolute pixel checks on the render, each
                                       #   {"x", "y", "rgba": [r,g,b,a], "tol": int}  |max channel diff| <= tol
                                       #   {"x", "y", "darkerThan": {"x", "y"}, "margin": int}
                                       #        R+G+B at (x, y) + margin <= R+G+B at darkerThan
                                       #   {"x", "y", "darkerThan": {"x", "y"}, "ratio": number in (0, 1]}
                                       #        R+G+B at (x, y) <= ratio x R+G+B at darkerThan (plan F3 Task 7:
                                       #        a shadowed probe >= 40 % darker than a lit one = ratio 0.6)
                                       #   {"x", "y", "channelGreater": [a, b], "margin": int}
                                       #        channel a >= channel b + margin (0 R, 1 G, 2 B)
                                       #   plus free-form "name" / "kind"

Optional top-level "include": [path, ...] (plan F3 Task 7): manifests whose cases are appended, paths and their
"ref" values relative to the including / included file; case names stay unique across all of them.

Compare case (no render: one case's output against another's, e.g. Vulkan vs D3D11):
    "name": str, "test": <render case name>, "compareWith": <render case name>,
    "thresholdFlip": number, "thresholdReason": str

Writes into the output directory (default tests/golden/out/<phase>/):
    render/<name>.png     headless output (unless the case has "out")
    batch_manifest.json   manifest handed to `golden batch`
    <name>.diff.png       FLIP heatmaps (golden)
    results.json          golden results + per case "backend" / "backendPair", "scene", "probes"
    report.html           self-contained visual report (tools/golden/report.py)

Outputs of a previous run are deleted first, so a stale render can never mask a headless failure:
a case whose render fails shows up as FAIL / missing-test (and its probes fail).

Statuses (results.json "status"): PASS; FAIL; XFAIL (an expectedFail case's image / probe FAIL, its headless exited 0
and wrote the PNG); XPASS (an expectedFail case that passes: "passes although marked expectedFail: remove the mark").
A compare case's headless check covers both of its render cases. "set" and "expectedFail" may also be given on a
compare case (its mark counts in its set; the cap is 10 % of the set's render cases).

Render hash baseline (plan F5 Task 1): tests/golden/<phase>/render_hashes.txt, next to the manifest:
    # adapter: <DeviceCaps::adapterName>; vulkan <apiVersion>; d3d11 <apiVersion>; config <Debug|Release>; commit <sha>
    <sha256>  <case name>            one line per render case, sorted by name
The sha256 is of the PNG file headless wrote at default settings (no sg / ini change). When the file exists, every
listed render case whose headless succeeded is compared: a different sha256 is FAIL "render-changed" with the detail
"render changed vs baseline: <old> -> <new>" (never XFAIL, also on an expectedFail case). The device identity of this
run comes from `headless --backend <b> --dump-caps` once per backend (vulkan, d3d11); when it differs from the header
nothing is compared and the run prints "hash baseline not compared: adapter <header> != <this run>"; when --config
differs from the header's config: "hash baseline not compared: config <header> != <this run>". --update-hashes rewrites
the file from this run's renders (only in a commit whose worklist row gives the reason and the before / after values).

Exit code: 0 all PASS / XFAIL; 1 at least one FAIL or XPASS, or an expectedFail cap exceeded; 2 usage / IO error (also
when golden, the report or the manifest cannot be produced). Stdlib only.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
EXIT_ERROR = 2
CASE_NAME = re.compile(r"^[A-Za-z0-9_.-]+$")
EXPECTED_FAIL_CAP = 0.10  # plan F3 Task 6 / F4 Task 1: expected-fail cases <= 10 % of the render cases of their set
ANIMATION_WORDS = ("default", "all", "none")
D3D11_FEATURE_LEVELS = ("10_0", "10_1", "11_0", "11_1")
XPASS_MESSAGE = "passes although marked expectedFail: remove the mark"
# The FAIL reasons an expectedFail case may turn into XFAIL (plan F4 Task 1: an image or a probe FAIL only): golden's
# FLIP over the threshold and run_golden's failed probe. Anything else (missing render / reference, size mismatch, a
# headless failure) stays FAIL.
XFAIL_REASONS = ("over-threshold", "probe-failed")
FRAME_MS_AVG = re.compile(r"frame_ms_avg=([0-9.eE+-]+)")
HASH_FILE = "render_hashes.txt"
HASH_BACKENDS = ("vulkan", "d3d11")
HASH_HEADER = re.compile(r"^# adapter: (?P<adapter>.*); vulkan (?P<vulkan>[^;]*); d3d11 (?P<d3d11>[^;]*); "
                         r"config (?P<config>[^;]*); commit (?P<commit>\S*)$")
HASH_LINE = re.compile(r"^(?P<sha>[0-9a-f]{64})  (?P<name>[A-Za-z0-9_.-]+)$")


class DriverError(Exception):
    pass


def find_exe(build_dir: Path, subdir: str, name: str, config: str) -> Path:
    """Multi-config generators (VS, Ninja Multi-Config) put binaries in <subdir>/<config>/."""
    candidates = []
    for base in (build_dir / subdir / config, build_dir / subdir):
        for exe in (name + ".exe", name):
            candidates.append(base / exe)
    for c in candidates:
        if c.is_file():
            return c
    raise DriverError(f"cannot find '{name}' under {build_dir / subdir} (config {config}); build first")


def manifest_path(golden_dir: Path, phase: str) -> Path:
    """tests/golden/<phase>/cases.json, else manifest.json (phase f00)."""
    d = golden_dir / phase
    return d / "cases.json" if (d / "cases.json").is_file() else d / "manifest.json"


def _int(v) -> bool:
    return isinstance(v, int) and not isinstance(v, bool)


def _check_probe(name: str, i: int, p, w: int, h: int) -> None:
    where = f"case '{name}': probe {i}"
    if not isinstance(p, dict):
        raise DriverError(f"{where} must be an object")
    for key in ("x", "y"):
        if not _int(p.get(key)):
            raise DriverError(f"{where}: '{key}' must be an integer")
    if not (0 <= p["x"] < w and 0 <= p["y"] < h):
        raise DriverError(f"{where}: ({p['x']}, {p['y']}) is outside the {w}x{h} image")
    if "darkerThan" in p:
        o = p["darkerThan"]
        if not isinstance(o, dict) or not _int(o.get("x")) or not _int(o.get("y")) or \
                not (0 <= o["x"] < w and 0 <= o["y"] < h):
            raise DriverError(f"{where}: 'darkerThan' must be {{x, y}} inside the image")
        if "ratio" in p:
            r = p["ratio"]
            if not isinstance(r, (int, float)) or isinstance(r, bool) or not (0.0 < r <= 1.0) or "margin" in p:
                raise DriverError(f"{where}: 'ratio' must be a number in (0, 1] (and no 'margin' with it)")
            return
        if not _int(p.get("margin")) or p["margin"] < 0:
            raise DriverError(f"{where}: 'margin' must be an integer >= 0")
        return
    if "channelGreater" in p:
        cg = p["channelGreater"]
        if not isinstance(cg, list) or len(cg) != 2 or not all(_int(v) and 0 <= v <= 3 for v in cg) or cg[0] == cg[1]:
            raise DriverError(f"{where}: 'channelGreater' must be two different channel indices in [0, 3]")
        if not _int(p.get("margin")) or p["margin"] < 0:
            raise DriverError(f"{where}: 'margin' must be an integer >= 0")
        return
    rgba = p.get("rgba")
    if not isinstance(rgba, list) or len(rgba) != 4 or not all(_int(v) and 0 <= v <= 255 for v in rgba):
        raise DriverError(f"{where}: 'rgba' must be 4 integers in [0, 255]")
    if not _int(p.get("tol")) or p["tol"] < 0:
        raise DriverError(f"{where}: 'tol' must be an integer >= 0")


def _read_manifest(path: Path) -> dict:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise DriverError(f"cannot read manifest '{path}': {e}") from e
    if not isinstance(data, dict) or not isinstance(data.get("phase"), str) or not isinstance(data.get("cases"), list):
        raise DriverError(f"manifest '{path}' must be an object with string 'phase' and array 'cases'")
    return data


def load_manifest(path: Path) -> dict:
    data = _read_manifest(path)
    includes = data.get("include", [])
    if not isinstance(includes, list) or not all(isinstance(i, str) for i in includes):
        raise DriverError("'include' must be a list of manifest paths")
    for inc in includes:
        ipath = (path.parent / inc).resolve()
        sub = _read_manifest(ipath)
        for c in sub["cases"]:
            if isinstance(c, dict) and isinstance(c.get("ref"), str):
                c = dict(c)
                c["ref"] = os.path.relpath(ipath.parent / c["ref"], path.parent.resolve()).replace("\\", "/")
            data["cases"].append(c)
    seen = set()
    renders = set()
    compares = []
    for c in data["cases"]:
        if not isinstance(c, dict):
            raise DriverError("each case must be an object")
        name = c.get("name")
        if not isinstance(name, str) or not CASE_NAME.match(name) or name in (".", ".."):
            raise DriverError(f"invalid case name {name!r}")
        if name.lower() in seen:
            raise DriverError(f"duplicate case name '{name}'")
        seen.add(name.lower())
        thr = c.get("thresholdFlip")
        if thr is not None:
            if not isinstance(thr, (int, float)) or isinstance(thr, bool) or thr < 0:
                raise DriverError(f"case '{name}': 'thresholdFlip' must be a number >= 0")
            if "thresholdReason" in c and (not isinstance(c["thresholdReason"], str) or not c["thresholdReason"].strip()):
                raise DriverError(f"case '{name}': 'thresholdReason' must be a non-empty string")
        if "set" in c and (not isinstance(c["set"], str) or not CASE_NAME.match(c["set"])):
            raise DriverError(f"case '{name}': 'set' must be a case-set name ([A-Za-z0-9_.-]+)")
        if "expectedFail" in c:
            if not isinstance(c["expectedFail"], str) or not c["expectedFail"].strip():
                raise DriverError(f"case '{name}': 'expectedFail' must be a non-empty reason string")
            if "set" not in c:
                raise DriverError(f"case '{name}': 'expectedFail' needs a 'set' (the 10 % cap is per case set)")
        if "compareWith" in c:
            for key in ("sg", "ini", "differsFrom", "sameAs", "variant", "interact", "hashOnly"):
                if key in c:
                    raise DriverError(f"case '{name}': '{key}' is a render-case key (not for a compare case)")
            for key in ("test", "compareWith"):
                if not isinstance(c.get(key), str):
                    raise DriverError(f"case '{name}': '{key}' must be a case name")
            if thr is None or "thresholdReason" not in c:
                raise DriverError(f"case '{name}': a compare case needs 'thresholdFlip' and 'thresholdReason'")
            compares.append(c)
            continue
        for key in ("backend", "scene"):
            if not isinstance(c.get(key), str):
                raise DriverError(f"case '{name}': '{key}' must be a string")
        if "ref" in c or ("hashOnly" not in c and "sameAs" not in c):
            if not isinstance(c.get("ref"), str):
                raise DriverError(f"case '{name}': 'ref' must be a string")
        if "hashOnly" in c:  # plan F16 Task 6
            if c["hashOnly"] is not True:
                raise DriverError(f"case '{name}': 'hashOnly' must be true")
            for key in ("ref", "sameAs", "expectedFail"):
                if key in c:
                    raise DriverError(f"case '{name}': 'hashOnly' and '{key}' are exclusive")
        if "interact" in c:
            if not isinstance(c["interact"], str) or not c["interact"]:
                raise DriverError(f"case '{name}': 'interact' must be a script path")
            for key in ("animations", "layers", "time", "bench"):
                if key in c:
                    raise DriverError(f"case '{name}': 'interact' and '{key}' are exclusive")
        for key in ("width", "height"):
            if not _int(c.get(key)) or c[key] < 1:
                raise DriverError(f"case '{name}': '{key}' must be a positive integer")
        cvars = c.get("cvars", [])
        if not isinstance(cvars, list) or not all(isinstance(v, str) for v in cvars):
            raise DriverError(f"case '{name}': 'cvars' must be a list of 'name=value' strings")
        bench = c.get("bench")
        if bench is not None and (not _int(bench) or bench < 1):
            raise DriverError(f"case '{name}': 'bench' must be a positive integer")
        if "time" in c and (not isinstance(c["time"], (int, float)) or isinstance(c["time"], bool) or
                            not math.isfinite(c["time"])):
            raise DriverError(f"case '{name}': 'time' must be a finite number (seconds)")
        if "animations" in c:
            an = c["animations"]
            if isinstance(an, list):
                if not an or not all(_int(i) and i >= 0 for i in an):
                    raise DriverError(f"case '{name}': 'animations' must be \"default\", \"all\", \"none\" or a "
                                      f"non-empty list of animation indices >= 0")
            elif an not in ANIMATION_WORDS:
                raise DriverError(f"case '{name}': 'animations' must be \"default\", \"all\", \"none\" or a list "
                                  f"of animation indices")
        if "layers" in c:
            ly = c["layers"]
            if not isinstance(ly, list) or not ly or not all(isinstance(v, str) and v for v in ly):
                raise DriverError(f"case '{name}': 'layers' must be a non-empty list of --layer specs (strings)")
            if "animations" in c:
                raise DriverError(f"case '{name}': 'layers' and 'animations' are exclusive")
        if "d3d11FeatureLevel" in c:
            if c["d3d11FeatureLevel"] not in D3D11_FEATURE_LEVELS:
                raise DriverError(f"case '{name}': 'd3d11FeatureLevel' must be one of "
                                  f"{', '.join(D3D11_FEATURE_LEVELS)}")
            if c["backend"] != "d3d11":
                raise DriverError(f"case '{name}': 'd3d11FeatureLevel' needs backend d3d11")
        if "gltfCamera" in c and (not _int(c["gltfCamera"]) or c["gltfCamera"] < 0):
            raise DriverError(f"case '{name}': 'gltfCamera' must be an integer >= 0 (a camera index)")
        if "pngChannels" in c and c["pngChannels"] not in (3, 4):
            raise DriverError(f"case '{name}': 'pngChannels' must be 3 or 4")
        if "out" in c and (not isinstance(c["out"], str) or not c["out"].lower().endswith(".png")):
            raise DriverError(f"case '{name}': 'out' must be a repo-relative .png path")
        if "probes" in c:
            if not isinstance(c["probes"], list):
                raise DriverError(f"case '{name}': 'probes' must be a list")
            for i, p in enumerate(c["probes"]):
                _check_probe(name, i, p, c["width"], c["height"])
        if thr is not None and "thresholdReason" not in c:
            raise DriverError(f"case '{name}': 'thresholdFlip' needs a 'thresholdReason' (plan F2 Task 5)")
        for key in ("sg", "ini"):  # plan F5 Task 1
            if key in c:
                v = c[key]
                if not isinstance(v, list) or not v or not all(isinstance(x, str) and x for x in v):
                    raise DriverError(f"case '{name}': '{key}' must be a non-empty list of strings")
        if "differsFrom" in c:
            d = c["differsFrom"]
            mmf = d.get("minMeanFlip") if isinstance(d, dict) else None
            if not isinstance(d, dict) or not isinstance(d.get("case"), str) or \
                    not isinstance(mmf, (int, float)) or isinstance(mmf, bool) or not math.isfinite(mmf) or mmf <= 0:
                raise DriverError(f"case '{name}': 'differsFrom' must be {{\"case\": <render case>, "
                                  f"\"minMeanFlip\": <number > 0>}}")
        if "variant" in c and (not isinstance(c["variant"], str) or not c["variant"]):
            raise DriverError(f"case '{name}': 'variant' must be a non-empty string (a variant name or index)")
        if "sameAs" in c and (not isinstance(c["sameAs"], str) or not c["sameAs"]):
            raise DriverError(f"case '{name}': 'sameAs' must be a render case name")
        renders.add(name)
    for c in compares:
        for key in ("test", "compareWith"):
            if c[key] not in renders:
                raise DriverError(f"case '{c['name']}': {key} '{c[key]}' is not a render case")
    for c in data["cases"]:
        for key, other in (("differsFrom", (c.get("differsFrom") or {}).get("case")), ("sameAs", c.get("sameAs"))):
            if other is None:
                continue
            if other == c["name"]:
                raise DriverError(f"case '{c['name']}': {key} itself")
            if other not in renders:
                raise DriverError(f"case '{c['name']}': {key} '{other}' is not a render case")
            if key == "differsFrom" and f"{c['name']}{DIFFERS_SUFFIX}".lower() in seen:
                raise DriverError(f"case '{c['name']}': the name '{c['name']}.differsFrom' is taken (differsFrom helper)")
    return data


def apply_headless_status(results: dict, cases: list[dict], headless: dict[str, str | None]) -> None:
    """A render case whose headless exited non-zero or wrote no PNG (`headless[name]` = that reason) is FAIL
    "headless-failed" whatever golden said; a compare case is FAIL when either of its render cases is."""
    by_name = {c["name"]: c for c in cases}
    for case in results.get("cases", []):
        c = by_name.get(case.get("name"))
        if c is None:
            continue
        compare = "compareWith" in c
        names = [c["test"], c["compareWith"]] if compare else [c["name"]]
        why = [f"{n}: {headless[n]}" if compare else headless[n] for n in names if headless.get(n)]
        if why:
            case["status"] = "FAIL"
            case["reason"] = "headless-failed"
            case["detail"] = (case.get("detail") + "; " if case.get("detail") else "") + "; ".join(why)


def apply_expected_fail(results: dict, cases: list[dict]) -> int:
    """An image / probe FAIL (reason in XFAIL_REASONS) of an expectedFail case -> XFAIL (detail names the reason); any
    other FAIL (a headless failure, apply_headless_status; a missing reference; a size mismatch) stays FAIL; an
    expectedFail case that passes -> XPASS. Returns
    the number of cases that are neither PASS nor XFAIL (FAIL and XPASS fail the run)."""
    reasons = {c["name"]: c["expectedFail"] for c in cases if c.get("expectedFail")}
    for case in results.get("cases", []):
        why = reasons.get(case.get("name"))
        if why is None:
            continue
        if case.get("status") == "PASS":
            case["status"] = "XPASS"
            case["detail"] = (case.get("detail") + "; " if case.get("detail") else "") + f"{XPASS_MESSAGE} ({why})"
        elif case.get("reason") in XFAIL_REASONS:
            case["status"] = "XFAIL"
            case["detail"] = (case.get("detail") + "; " if case.get("detail") else "") + f"expected fail: {why}"
    return sum(1 for c in results.get("cases", []) if c.get("status") not in ("PASS", "XFAIL"))


def expected_fail_caps(cases: list[dict]) -> list[tuple[str, int, int, bool]]:
    """Per case set, sorted by name: (set, expectedFail cases of the set, cap = floor(10 % of the set's render
    cases), within the cap). Only sets that have at least one case."""
    sets: dict[str, list[int]] = {}
    for c in cases:
        if "set" not in c:
            continue
        counts = sets.setdefault(c["set"], [0, 0])
        counts[0] += 1 if c.get("expectedFail") else 0
        counts[1] += 0 if "compareWith" in c else 1
    out = []
    for name in sorted(sets):
        count, renders = sets[name]
        cap = int(renders * EXPECTED_FAIL_CAP + 1e-9)
        out.append((name, count, cap, count <= cap))
    return out


def case_output(case: dict, out_dir: Path) -> Path:
    """Where headless writes a render case's PNG."""
    if "out" in case:
        return (REPO / case["out"]).resolve()
    return out_dir / "render" / f"{case['name']}.png"


def clean_outputs(out_dir: Path, cases: list[dict]) -> None:
    """Removes only files this driver / golden / report produce (never the whole directory)."""
    shutil.rmtree(out_dir / "render", ignore_errors=True)
    for name in ("results.json", "report.html", "batch_manifest.json"):
        (out_dir / name).unlink(missing_ok=True)
    for c in cases:
        (out_dir / f"{c['name']}.diff.png").unlink(missing_ok=True)
        (out_dir / f"{c['name']}{DIFFERS_SUFFIX}.diff.png").unlink(missing_ok=True)
        if "out" in c:
            case_output(c, out_dir).unlink(missing_ok=True)


# --- PNG decoding (probes) -----------------------------------------------------------------------

def decode_png(data: bytes) -> tuple[int, int, bytes]:
    """(width, height, RGBA8 pixels) of an 8-bit RGBA or RGB, non-interlaced PNG (any row filter)."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    pos, idat, w, h, ch = 8, b"", 0, 0, 0
    while pos + 8 <= len(data):
        (n,) = struct.unpack(">I", data[pos:pos + 4])
        kind = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body[:13])
            if depth != 8 or interlace != 0 or ctype not in (2, 6):
                raise ValueError("only 8-bit RGB / RGBA non-interlaced PNGs are supported")
            ch = 4 if ctype == 6 else 3
        elif kind == b"IDAT":
            idat += body
        elif kind == b"IEND":
            break
        pos += 12 + n
    raw = zlib.decompress(idat)
    stride = w * ch
    out = bytearray()
    prev = bytearray(stride)
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - ch] if i >= ch else 0
            b = prev[i]
            c = prev[i - ch] if i >= ch else 0
            if f == 0:
                pred = 0
            elif f == 1:
                pred = a
            elif f == 2:
                pred = b
            elif f == 3:
                pred = (a + b) // 2
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
            else:
                raise ValueError(f"invalid PNG row filter {f}")
            line[i] = (line[i] + pred) & 0xFF
        if ch == 4:
            out += line
        else:
            for x in range(w):
                out += line[x * 3:x * 3 + 3] + b"\xff"
        prev = line
    return w, h, bytes(out)


def check_probes(w: int, h: int, px: bytes, probes: list[dict]) -> list[dict]:
    """Evaluates probes on an RGBA8 image; returns each probe with 'got' (+ 'gotOther') and 'pass'."""
    def at(x: int, y: int):
        if not (0 <= x < w and 0 <= y < h) or len(px) < w * h * 4:
            return None
        i = (y * w + x) * 4
        return list(px[i:i + 4])

    out = []
    for p in probes:
        r = dict(p)
        got = at(p["x"], p["y"])
        r["got"] = got
        if "darkerThan" in p:
            other = at(p["darkerThan"]["x"], p["darkerThan"]["y"])
            r["gotOther"] = other
            if "ratio" in p:
                r["pass"] = got is not None and other is not None and sum(got[:3]) <= p["ratio"] * sum(other[:3])
            else:
                r["pass"] = got is not None and other is not None and sum(got[:3]) + p["margin"] <= sum(other[:3])
        elif "channelGreater" in p:
            a, b = p["channelGreater"]
            r["pass"] = got is not None and got[a] >= got[b] + p["margin"]
        else:
            r["pass"] = got is not None and all(abs(got[c] - p["rgba"][c]) <= p["tol"] for c in range(4))
        out.append(r)
    return out


def merge_case_info(results: dict, extra: dict[str, dict]) -> int:
    """Adds `extra[name]` (backend / backendPair / scene / probes) to results.json cases; a case with a
    failed probe becomes FAIL / probe-failed. Returns the number of FAIL cases afterwards."""
    for case in results.get("cases", []):
        info = extra.get(case.get("name"), {})
        case.update(info)
        failed = [p for p in info.get("probes", []) if not p.get("pass")]
        if failed:
            msg = "; ".join(f"probe ({p['x']}, {p['y']}) {p.get('name', '')}: got {p.get('got')}".rstrip()
                            for p in failed)
            if case.get("status") == "PASS":
                case["status"] = "FAIL"
                case["reason"] = "probe-failed"
            case["detail"] = (case.get("detail") + "; " if case.get("detail") else "") + f"{len(failed)} probe(s) failed: {msg}"
    return sum(1 for c in results.get("cases", []) if c.get("status") != "PASS")


# --- render hash baseline (plan F5 Task 1) --------------------------------------------------------

def parse_hash_header(line: str) -> dict:
    m = HASH_HEADER.match(line.rstrip("\r\n"))
    if not m:
        raise DriverError(f"render hash header must be '# adapter: <name>; vulkan <v>; d3d11 <v>; config <c>; "
                          f"commit <sha>' (got {line.strip()!r})")
    return m.groupdict()


def format_hash_header(ident: dict, config: str, commit: str) -> str:
    return f"# adapter: {ident['adapter']}; vulkan {ident['vulkan']}; d3d11 {ident['d3d11']}; config {config}; " \
           f"commit {commit}"


def identity_text(h: dict) -> str:
    return f"{h['adapter']}; vulkan {h['vulkan']}; d3d11 {h['d3d11']}"


def read_hashes(path: Path) -> tuple[dict, dict[str, str]]:
    """(header fields, {case name: sha256}) of a render_hashes.txt. A malformed line is a DriverError naming
    <file>:<line>."""
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except (OSError, UnicodeDecodeError) as e:
        raise DriverError(f"cannot read '{path}': {e}") from e
    if not lines:
        raise DriverError(f"{path.name}:1: empty file (no header)")
    header = parse_hash_header(lines[0])
    hashes: dict[str, str] = {}
    for i, line in enumerate(lines[1:], start=2):
        if not line.strip():
            continue
        m = HASH_LINE.match(line)
        if not m:
            raise DriverError(f"{path.name}:{i}: expected '<sha256>  <case name>' (got {line!r})")
        if m["name"] in hashes:
            raise DriverError(f"{path.name}:{i}: duplicate case '{m['name']}'")
        hashes[m["name"]] = m["sha"]
    return header, hashes


def current_commit() -> str:
    """Short sha of the repository HEAD ("unknown" without git)."""
    try:
        p = subprocess.run(["git", "-C", str(REPO), "rev-parse", "--short", "HEAD"], capture_output=True, text=True,
                           encoding="utf-8", errors="replace")
    except OSError:
        return "unknown"
    return p.stdout.strip() if p.returncode == 0 and p.stdout.strip() else "unknown"


def device_identity(headless: Path, work: Path) -> dict:
    """{adapter, vulkan, d3d11} of this machine from `headless --backend <b> --dump-caps` (once per backend). A backend
    whose dump fails has the version "unavailable"; two different adapter names are joined with " | "."""
    names, versions = [], {}
    for b in HASH_BACKENDS:
        out = work / f"caps_{b}.json"
        out.unlink(missing_ok=True)
        proc = subprocess.run([str(headless), "--backend", b, "--dump-caps", str(out)], capture_output=True, text=True,
                              encoding="utf-8", errors="replace")
        try:
            caps = json.loads(out.read_text(encoding="utf-8")) if proc.returncode == 0 else None
        except (OSError, ValueError):
            caps = None
        if not isinstance(caps, dict):
            versions[b] = "unavailable"
            continue
        versions[b] = str(caps.get("apiVersion", "?"))
        name = str(caps.get("adapterName", "?"))
        if name not in names:
            names.append(name)
    return {"adapter": " | ".join(names) if names else "unavailable", **versions}


def file_sha256(path: Path) -> str | None:
    try:
        return hashlib.sha256(path.read_bytes()).hexdigest()
    except OSError:
        return None


def apply_hash_baseline(results: dict, baseline: dict[str, str], current: dict[str, str | None]) -> int:
    """Every case listed in `baseline` with a current sha256 that differs -> FAIL "render-changed" (detail names both
    hashes). Returns the number of renders compared."""
    compared = 0
    for case in results.get("cases", []):
        name = case.get("name")
        old, new = baseline.get(name), current.get(name)
        if old is None or new is None:
            continue
        compared += 1
        if old != new:
            case["status"] = "FAIL"
            case["reason"] = "render-changed"
            msg = f"render changed vs baseline: {old} -> {new}"
            case["detail"] = (case.get("detail") + "; " if case.get("detail") else "") + msg
            print(f"run_golden: case '{name}': {msg}", file=sys.stderr)
    return compared


def apply_hash_only(results: dict, cases: list[dict], baseline: dict[str, str]) -> None:
    """Plan F16 Task 6: a hashOnly case without a line in the compared baseline checks nothing: FAIL "no-hash"."""
    names = {c["name"] for c in cases if c.get("hashOnly")}
    for case in results.get("cases", []):
        name = case.get("name")
        if name in names and name not in baseline:
            case["status"] = "FAIL"
            case["reason"] = "no-hash"
            msg = f"hashOnly case without a line in {HASH_FILE}"
            case["detail"] = (case.get("detail") + "; " if case.get("detail") else "") + msg
            print(f"run_golden: case '{name}': {msg}", file=sys.stderr)


def scene_arg(case: dict) -> str:
    """headless --scene: a built-in scene as is, a file path relative to the repository root."""
    scene = case["scene"]
    if scene.startswith("builtin:") or Path(scene).is_absolute():
        return scene
    return str(REPO / scene)


def headless_command(headless: Path, case: dict, png: Path) -> list[str]:
    cmd = [str(headless), "--backend", case["backend"], "--scene", scene_arg(case),
           "--width", str(case["width"]), "--height", str(case["height"]), "--out", str(png)]
    for cv in case.get("cvars", []):
        cmd += ["--cvar", cv]
    if case.get("bench") is not None:
        cmd += ["--bench", str(case["bench"])]
    if case.get("pngChannels") is not None:
        cmd += ["--png-channels", str(case["pngChannels"])]
    if case.get("d3d11FeatureLevel") is not None:
        cmd += ["--d3d11-feature-level", case["d3d11FeatureLevel"]]
    if case.get("time") is not None:
        cmd += ["--time", repr(case["time"])]
    if case.get("animations") is not None:
        an = case["animations"]
        cmd += ["--animations", ",".join(str(i) for i in an) if isinstance(an, list) else an]
    if case.get("gltfCamera") is not None:
        cmd += ["--gltf-camera", str(case["gltfCamera"])]
    for spec in case.get("layers") or []:
        cmd += ["--layer", spec]
    for ini in case.get("ini") or []:  # plan F5 Task 1
        cmd += ["--ini", str(REPO / ini) if not Path(ini).is_absolute() else ini]
    for sg in case.get("sg") or []:
        cmd += ["--sg", sg]
    if case.get("variant") is not None:  # plan F6 Task 1
        cmd += ["--variant", case["variant"]]
    if case.get("interact") is not None:  # plan F16 Task 6
        cmd += ["--interact", str(REPO / case["interact"])]
    return cmd


DIFFERS_SUFFIX = ".differsFrom"


def apply_relations(results: dict, cases: list[dict], current: dict[str, str | None]) -> None:
    """Plan F5 Task 1: removes the "<name>.differsFrom" helper comparisons from results.json and applies "differsFrom"
    (FAIL "renders-equal" when the helper's mean FLIP < minMeanFlip) and "sameAs" (FAIL "differs-from" when the two
    sha256 differ). A case whose headless failed is left to apply_headless_status."""
    helpers = {}
    kept = []
    for case in results.get("cases", []):
        n = case.get("name", "")
        if n.endswith(DIFFERS_SUFFIX) and n[:-len(DIFFERS_SUFFIX)] in {c["name"] for c in cases if "differsFrom" in c}:
            helpers[n[:-len(DIFFERS_SUFFIX)]] = case
        else:
            kept.append(case)
    results["cases"] = kept

    def fail(case: dict, reason: str, msg: str) -> None:
        case["status"] = "FAIL"
        case["reason"] = reason
        case["detail"] = (case.get("detail") + "; " if case.get("detail") else "") + msg
        print(f"run_golden: case '{case['name']}': {msg}", file=sys.stderr)

    by_name = {c["name"]: c for c in cases}
    for case in kept:
        c = by_name.get(case.get("name"))
        if c is None:
            continue
        if "differsFrom" in c:
            other, need = c["differsFrom"]["case"], c["differsFrom"]["minMeanFlip"]
            flip = (helpers.get(c["name"]) or {}).get("flipMean")
            case["differsFromFlip"] = flip
            if current.get(c["name"]) is not None and current.get(other) is not None and \
                    (not isinstance(flip, (int, float)) or flip < need):
                fail(case, "renders-equal", f"renders equal to {other} (mean FLIP {flip} < {need})")
        if "sameAs" in c:
            a, b = current.get(c["name"]), current.get(c["sameAs"])
            if a is not None and b is not None and a != b:
                fail(case, "differs-from", f"differs from {c['sameAs']} (sha256 {a} != {b})")


def render_case(headless: Path, case: dict, png: Path) -> tuple[float | None, str | None]:
    """Runs headless for one case. Returns (frame_ms_avg when benchmarked, else None; None when headless exited 0 and
    wrote the PNG, else the failure: "headless exited <N>" / "headless wrote no PNG")."""
    cmd = headless_command(headless, case, png)
    proc = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    sys.stdout.write(proc.stdout or "")
    sys.stderr.write(proc.stderr or "")
    if proc.returncode != 0:
        print(f"run_golden: case '{case['name']}': headless exited {proc.returncode} (FAIL, also when expectedFail)",
              file=sys.stderr)
        return None, f"headless exited {proc.returncode}"
    if not png.is_file():
        print(f"run_golden: case '{case['name']}': headless exited 0 but wrote no PNG {png}", file=sys.stderr)
        return None, "headless wrote no PNG"
    m = FRAME_MS_AVG.search(proc.stdout or "")
    return (float(m.group(1)) if m else None), None


def read_rgba(png: Path) -> tuple[int, int, bytes]:
    try:
        return decode_png(png.read_bytes())
    except (OSError, ValueError, zlib.error, struct.error):
        return 0, 0, b""


def run(args: argparse.Namespace) -> int:
    build_dir = Path(args.build_dir)
    if not build_dir.is_absolute():
        build_dir = Path.cwd() / build_dir
    mpath = manifest_path(REPO / "tests" / "golden", args.phase)
    out_dir = Path(args.out_dir) if args.out_dir else REPO / "tests" / "golden" / "out" / args.phase
    out_dir = out_dir.resolve()

    manifest = load_manifest(mpath)
    cases = manifest["cases"]
    renders = {c["name"]: c for c in cases if "compareWith" not in c}
    headless = find_exe(build_dir, "apps/headless", "headless", args.config)
    golden = find_exe(build_dir, "tools/golden", "golden", args.config)

    out_dir.mkdir(parents=True, exist_ok=True)
    clean_outputs(out_dir, cases)
    (out_dir / "render").mkdir()

    # Render hash baseline (plan F5 Task 1): read before rendering so a malformed file fails early.
    update_hashes = bool(getattr(args, "update_hashes", False))
    hash_path = mpath.parent / HASH_FILE
    baseline: dict[str, str] | None = None
    ident: dict | None = None
    if hash_path.is_file() or update_hashes:
        ident = device_identity(headless, out_dir)
    if hash_path.is_file() and not update_hashes:
        header, hashes = read_hashes(hash_path)
        if identity_text(header) != identity_text(ident):
            print(f"hash baseline not compared: adapter {identity_text(header)} != {identity_text(ident)}")
        elif header["config"] != args.config:
            print(f"hash baseline not compared: config {header['config']} != {args.config}")
        else:
            baseline = hashes
    elif not update_hashes:
        print(f"run_golden: hash baseline: none ({hash_path} does not exist)")

    frame_ms: dict[str, float | None] = {}
    headless_failed: dict[str, str | None] = {}
    extra: dict[str, dict] = {}
    for case in renders.values():
        png = case_output(case, out_dir)
        png.parent.mkdir(parents=True, exist_ok=True)
        frame_ms[case["name"]], headless_failed[case["name"]] = render_case(headless, case, png)
        info: dict = {"backend": case["backend"], "scene": case["scene"]}
        if case.get("probes"):
            info["probes"] = check_probes(*read_rgba(png), case["probes"])
        extra[case["name"]] = info

    batch_cases = []
    for case in cases:
        if "compareWith" in case:
            a, b = renders[case["test"]], renders[case["compareWith"]]
            bc = {"name": case["name"], "test": str(case_output(a, out_dir)), "ref": str(case_output(b, out_dir)),
                  "frameTimeMs": None}
            extra[case["name"]] = {"backendPair": f"{a['backend']} vs {b['backend']}", "scene": a["scene"],
                                   "compare": f"{a['name']} vs {b['name']}"}
        else:
            png = case_output(case, out_dir)
            test = f"render/{case['name']}.png" if "out" not in case else str(png)
            if "ref" in case:
                ref = (mpath.parent / case["ref"]).resolve()
            else:  # plan F16 Task 6: the sameAs render, or (hashOnly) the render itself
                ref = case_output(renders[case.get("sameAs", case["name"])], out_dir)
            bc = {"name": case["name"], "test": test, "ref": str(ref),
                  "frameTimeMs": frame_ms[case["name"]]}
        if case.get("thresholdFlip") is not None:
            bc["thresholdFlip"] = case["thresholdFlip"]
        if case.get("thresholdReason"):
            extra.setdefault(case["name"], {})["thresholdReason"] = case["thresholdReason"]
        batch_cases.append(bc)
        if "differsFrom" in case:  # plan F5 Task 1: the mean FLIP of the pair, read back by apply_relations
            other = renders[case["differsFrom"]["case"]]
            batch_cases.append({"name": case["name"] + DIFFERS_SUFFIX, "test": str(case_output(case, out_dir)),
                                "ref": str(case_output(other, out_dir)), "frameTimeMs": None, "thresholdFlip": 1.0})

    batch_manifest = out_dir / "batch_manifest.json"
    batch_manifest.write_text(json.dumps({"phase": manifest["phase"], "cases": batch_cases}, indent=2,
                                         ensure_ascii=False) + "\n", encoding="utf-8")

    proc = subprocess.run([str(golden), "batch", "--manifest", str(batch_manifest), "--out", str(out_dir)],
                          capture_output=True, text=True, encoding="utf-8", errors="replace")
    sys.stdout.write(proc.stdout)
    sys.stderr.write(proc.stderr)
    golden_rc = proc.returncode
    results = out_dir / "results.json"
    if golden_rc not in (0, 1) or not results.is_file():
        print(f"run_golden: golden batch failed (exit {golden_rc})", file=sys.stderr)
        return EXIT_ERROR

    try:
        res = json.loads(results.read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        print(f"run_golden: cannot read {results}: {e}", file=sys.stderr)
        return EXIT_ERROR
    current = {name: (None if headless_failed.get(name) else file_sha256(case_output(c, out_dir)))
               for name, c in renders.items()}
    apply_relations(res, cases, current)
    merge_case_info(res, extra)
    apply_headless_status(res, cases, headless_failed)
    if baseline is not None:
        n = apply_hash_baseline(res, baseline, current)
        apply_hash_only(res, cases, baseline)
        missing = sorted(set(baseline) - set(renders))
        print(f"run_golden: hash baseline: {n} render(s) compared ({hash_path.name}, {len(baseline)} listed"
              + (f"; not in the manifest: {', '.join(missing)}" if missing else "") + ")")
    if update_hashes:
        lines = [format_hash_header(ident, args.config, current_commit())]
        skipped = sorted(n for n, sha in current.items() if sha is None)
        lines += [f"{current[n]}  {n}" for n in sorted(current) if current[n] is not None]
        hash_path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
        print(f"run_golden: wrote {hash_path} ({len(lines) - 1} renders)"
              + (f"; not written (headless failed): {', '.join(skipped)}" if skipped else ""))
    failed = apply_expected_fail(res, cases)
    results.write_text(json.dumps(res, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    for c in res.get("cases", []):
        for p in c.get("probes", []):
            if not p.get("pass"):
                print(f"run_golden: case '{c['name']}': probe ({p['x']}, {p['y']}) {p.get('name', '')} FAILED: "
                      f"got {p.get('got')}" + (f" vs {p.get('gotOther')}" if "gotOther" in p else
                                               f", channelGreater {p['channelGreater']} margin {p['margin']}"
                                               if "channelGreater" in p else
                                               f", expected {p.get('rgba')} +-{p.get('tol')}"), file=sys.stderr)
    rc = 1 if failed else 0
    if golden_rc == 1 and failed:
        rc = 1
    for c in res.get("cases", []):
        if c.get("status") == "XPASS":
            print(f"run_golden: case '{c['name']}': {XPASS_MESSAGE}", file=sys.stderr)
    for set_name, xf_count, xf_cap, xf_ok in expected_fail_caps(cases):
        print(f"run_golden: expectedFail cap: {set_name} {xf_count}/{xf_cap} (10 % of the set's render cases)")
        if not xf_ok:
            print(f"run_golden: set {set_name}: {xf_count} expected-fail cases exceed the cap of {xf_cap}",
                  file=sys.stderr)
            rc = 1

    report = out_dir / "report.html"
    rep = subprocess.run([sys.executable, str(REPO / "tools" / "golden" / "report.py"),
                          "--results", str(results), "--out", str(report)],
                         capture_output=True, text=True, encoding="utf-8", errors="replace")
    sys.stdout.write(rep.stdout)
    sys.stderr.write(rep.stderr)
    if rep.returncode != 0 or not report.is_file():
        print(f"run_golden: report generation failed (exit {rep.returncode})", file=sys.stderr)
        return EXIT_ERROR

    print(f"run_golden: phase {manifest['phase']}: {'PASS' if rc == 0 else 'FAIL'}; report: {report}")
    return rc


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--phase", required=True, help="phase id, e.g. f02 (reads tests/golden/<phase>/cases.json)")
    ap.add_argument("--build-dir", required=True, help="CMake binary dir, e.g. build/win-msvc")
    ap.add_argument("--config", default="Debug", help="build configuration (default Debug)")
    ap.add_argument("--out-dir", help="output directory (default tests/golden/out/<phase>)")
    ap.add_argument("--update-hashes", action="store_true",
                    help="rewrite tests/golden/<phase>/render_hashes.txt from this run's renders (plan F5 Task 1)")
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return EXIT_ERROR if e.code else 0
    if not CASE_NAME.match(args.phase):
        print(f"run_golden: invalid phase '{args.phase}'", file=sys.stderr)
        return EXIT_ERROR
    try:
        return run(args)
    except DriverError as e:
        print(f"run_golden: {e}", file=sys.stderr)
        return EXIT_ERROR
    except OSError as e:
        print(f"run_golden: IO error: {e}", file=sys.stderr)
        return EXIT_ERROR


if __name__ == "__main__":
    sys.exit(main())
