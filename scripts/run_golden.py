"""Golden-image driver: headless render -> golden batch -> probes -> HTML report (plan F0 Task 5, F2 Task 5).

Usage:
    python scripts/run_golden.py --phase f02 --build-dir build/win-msvc [--config Debug] [--out-dir DIR] [--jobs N]
                                 [--mirror d3d12 [--partner-dir DIR]] [--update-hashes]
                                 [--backends B[,B...]] [--only GLOB]... [--adapter-overrides FILE]
    python scripts/run_golden.py --phase f02 --build-dir build/win-msvc --mirror webgpu|webgl2|gles
                                 [--runner native|firefox] [--web-build-dir DIR] ...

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
    "frames": int,                     # optional (plan F8 Task 4): headless --frames <n>: render n frames, write the last;
                                       #   exclusive with "bench" and "interact"
    "timeStep": number,                # optional, with "frames": headless --time-step <seconds> between them (default 0:
                                       #   a still scene)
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
                                       #   exclusive with "animations", "layers", "time", "bench" and "frames"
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

--jobs N (plan F7 Task 4): N headless processes at a time (default 1). Output, results and report do not depend on N. A
"bench" case runs alone, after the others.

Pins (plan F8 Task 1): the phases before f08 (PINNED_PHASES), their mirrors and the mirrors' partner renders get the cvars of
tests/golden/f08/pins.json (both lists) before the case's own "cvars", so a case that sets one of them itself wins. They
switch the F8 effects off, whatever the defaults are. --no-pins leaves them out (a look at the defaults; never with
--update-hashes).

Mirror (plan F7 Task 4): --mirror d3d12 runs the d3d12 mirror of --phase instead of its own cases. The cases come from the
phase's committed manifest, which is not edited; tests/golden/f07/mirror.json configures them:
    {"phase": "f07", "backend": "d3d12", "phases": [str, ...],
     "consistency": {"d3d11": {"thresholdFlip", "thresholdReason"}, "vulkan": {...}},
     "overrides": {"<mirrored case or pair name>": {"thresholdFlip"?, "thresholdReason"?, "probes"?}}}
  - The token vulkan / d3d11 of a case name becomes d3d12; cases with the same result are twins. The d3d11 twin is the
    source of the mirrored case (the vulkan one if there is no d3d11 twin); thresholdFlip is the larger twin value.
    A case name without a token gets the suffix ".d3d12".
    "sameAs" / "differsFrom" name the mirrored case, "out" gets the same token replacement, "set" and "expectedFail" stay
    (the cap counts the mirrored set).
  - Compare cases are not mirrored. d3d11FeatureLevel cases are not either (T0; d3d12 is T2): the run prints their count.
  - Each twin is a partner of the mirrored case: the pair "<d3d12 name>_vs_<partner backend>" compares the two renders
    with the "consistency" bound of the partner's backend. The partner renders come from --partner-dir (the output
    directory of a finished normal run of the phase; a partner case with its own "out" is read from that repo path,
    where the normal run wrote it), or are rendered into this run's output directory.
  - A partner PNG must be the accepted one: when its sha256 is not the one in the phase's render_hashes.txt, the pair is
    FAIL "partner-not-baseline". Partners rendered by this run on another adapter / API version / config than the header's
    are not checked, and the run says so.
  - An override changes one mirrored case or pair (of any phase of "phases"); a name that matches nothing is exit 2. The
    bound of a case against its reference can only be lowered, a pair's bound may be raised with its thresholdReason.
  - A raised pair bound is checked against the case's own twins: the run compares its Vulkan render with its D3D11 render,
    and the pair is FAIL "override-not-allowed" when that mean FLIP is not over the "consistency" bound, or when the
    override is above that mean FLIP + 0.002. A pair of a case with one twin cannot be raised (exit 2).
  - Hashes: tests/golden/f07/render_hashes.<phase>.txt, header "# adapter: <a>; d3d12 <apiVersion>; config <c>; commit
    <sha>", d3d12 renders only. Default output directory: tests/golden/out/f07-<phase>.

Part of a phase (plan F12 Task 8; not with --update-hashes or --mirror):
  - --backends vulkan[,d3d11] keeps the render cases of these backends, --only <glob> (may be repeated) those whose name
    matches one of the globs; a compare case stays when both of its renders do. What is left out is named in the output and
    in results.json ("notRun": count, "notRunCases": names). Exit 2: no case is left, a glob matches nothing, or a case's
    "sameAs" / "differsFrom" case is left out. The expectedFail cap still counts the whole set (of these backends).
  - With one of these options a hashOnly case without probes and "differsFrom", whose baseline is not compared, is RENDERED
    ("rendered, not compared"): no failure, and no PASS either.
  - --adapter-overrides <file> changes the FLIP rule of cases on one adapter, e.g. tests/golden/f12/lavapipe.json:
        {"comment": str, "adapter": <glob>, "smoke": ["<phase>:<render case>", ...],   # smoke: scripts/ci/golden_lavapipe.py
         "overrides": {"<phase>:<render case>": {"measuredFlip", "thresholdReason", "ignoreOneStep": true}
                                              | {"measuredFlip", "thresholdReason", "thresholdFlip"}
                                              | {"measuredFlip", "thresholdReason", "ref", "refReason"}
                                              | {"measuredFlip", "thresholdReason", "ref", "refReason", "cvars", "cvarsReason"}}}
    An override counts only when the adapterName of the case's backend matches the glob. measuredFlip (the mean FLIP of the
    render as it is) is over the case's own threshold, and thresholdReason names the cause.
    "ignoreOneStep" is for a cause that is rounding: the threshold stays the case's own, and the mean FLIP that counts is the
    one of the render with the reference's pixel wherever no channel differs by more than one step of 255
    (render/<name>.withoutOneStep.png). results.json then has "flipWithoutOneStep" and "oneStepShare" (of the pixels), and
    "flipMean" is still the mean FLIP of the render as it is; the run prints all three.
    "thresholdFlip" is for proven larger differences: a wider threshold, at most measuredFlip + 0.002. Not both.
    "ref" compares the case with another committed reference (relative to the manifest directory, as the "ref" of a case), for a
    case whose own reference shows another driver; "refReason" says why. It goes alone or with one of the two others. The file
    has to exist and to be another one than the case's own; the threshold stays. results.json then has "refReason".
    "cvars" (["<name>=<value>", ...], after those of the case) takes something that the API leaves to the driver out of the
    render, and "cvarsReason" says what. Only with a "ref" that was rendered with the same settings; measuredFlip is then the mean
    FLIP of these two. The threshold stays. results.json then has "adapterCvars" and "cvarsReason".

Web mirrors (plan F10 Task 15): --mirror webgpu | webgl2 | gles, configured by tests/golden/f10/mirror_<backend>.json. The
rules of the d3d12 mirror hold, except:
  - "consistency" names the partners: d3d11, vulkan or both (webgl2: d3d11). A twin that it does not name gives no pair; the
    run names the cases without a pair.
  - webgl2 mirrors the cases with d3d11FeatureLevel 10_0 and no other, and its partner is that very render.
  - --runner firefox (default for webgpu and webgl2) renders the cases of the mirror with tools/webtest/webheadless.mjs: one
    Firefox for all cases, one after the other, headless of --web-build-dir (default build/web-<backend>) with the shader
    packs of --build-dir. --runner native is headless of --build-dir. The partners are always native.
  - A Firefox that ends fails the case that it was rendering, and is started once more. When it ends again, or does not come
    back with the same adapter, the rest of the cases fail.
  - The report of the browser stands in results.json ("browser"). A first report without a hardware adapter, and a runner
    that exits 77, are exit 2: nothing is rendered.
  - Hashes (from Firefox only): tests/golden/f10/render_hashes.<backend>.<phase>.txt, header "# adapter: <WebGL2 renderer>;
    <backend> <Firefox version>, <mode>; config Release; commit <sha>". Default output directory:
    tests/golden/out/f10-<backend>-<phase>.

Metal (plan F13 Task 8): --backends metal runs the Vulkan cases of the phase on Metal, under the names of --mirror (vulkan
becomes metal, a name without a token gets ".metal"). Each one has the reference, threshold and probes of its Vulkan case; when
that reference is an own one of Vulkan (*.vulkan.png) and the case has a D3D11 twin, those of the twin. No hashes and no pairs.
With --partner-dir (the output of a finished run on Windows) the mean FLIP to its Vulkan render is printed and is
"flipVsVulkan" in results.json: a report, never a verdict.

Exit code: 0 all PASS / XFAIL / RENDERED; 1 at least one FAIL or XPASS, or an expectedFail cap exceeded; 2 usage / IO error (also
when golden, the report or the manifest cannot be produced). Stdlib only.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import contextlib
import dataclasses
import fnmatch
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
GOLDEN_DIR = REPO / "tests" / "golden"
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
HASH_BACKENDS = ("vulkan", "d3d11")  # of a phase's own render_hashes.txt; a mirror file lists its one backend
MIRROR_BACKENDS = ("d3d12", "webgpu", "webgl2", "gles")
MIRROR_CONFIG = Path("f07") / "mirror.json"
MIRRORED_LEVEL = {"webgl2": "10_0"}  # the d3d11FeatureLevel of the cases that a mirror takes; default: the cases without one
FIREFOX_MIRRORS = ("webgpu", "webgl2")
SOFTWARE_RENDERER = re.compile(r"Basic Render|WARP|SwiftShader|llvmpipe|softpipe|software", re.I)  # tools/webtest/probe.mjs
BACKEND_TOKEN = re.compile(r"(?<![A-Za-z0-9])(?:vulkan|d3d11)(?![A-Za-z0-9])")
GOLDEN_DEFAULT_FLIP = 0.05  # golden's threshold of a case without thresholdFlip
# Plan F8 Task 1: the renders of these phases were accepted without the F8 effects and stay without them.
PINS_FILE = GOLDEN_DIR / "f08" / "pins.json"
PINNED_PHASES = ("f02", "f03", "f04", "f05", "f06", "f06b", "f06n", "f07", "f16")
HASH_LINE = re.compile(r"^(?P<sha>[0-9a-f]{64})  (?P<name>[A-Za-z0-9_.-]+)$")


class DriverError(Exception):
    pass


def load_pins(path: Path, added: bool) -> list[str]:
    """The "name=value" cvars of tests/golden/f08/pins.json: the legacy list, then (added) the cvars F8 registers, which an
    older binary does not know. Other readers of the file: tests/viewer/run_viewer.py, scripts/bench_compare.py,
    tests/golden/CMakeLists.txt, tests/unit/renderer/RendererTestMain.h."""
    try:
        doc = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise DriverError(f"cannot read '{path}': {e}") from e
    if not isinstance(doc, dict) or not set(doc) <= {"comment", "legacy", "added"}:
        raise DriverError(f"'{path}': expected an object with 'legacy' and 'added'")
    seen: set[str] = set()
    for key in ("legacy", "added"):
        pins = doc.get(key)
        if not isinstance(pins, list) or (key == "legacy" and not pins):
            raise DriverError(f"'{path}': '{key}' must be a list of 'name=value' strings")
        for pin in pins:
            name = pin.partition("=")[0] if isinstance(pin, str) and "=" in pin else ""
            if not name or name in seen:
                raise DriverError(f"'{path}': '{key}': bad or repeated pin {pin!r}")
            seen.add(name)
    return doc["legacy"] + (doc["added"] if added else [])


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


def _read_json(path: Path):
    try:
        return json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise DriverError(f"cannot read '{path}': {e}") from e


def _read_manifest(path: Path) -> dict:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise DriverError(f"cannot read manifest '{path}': {e}") from e
    if not isinstance(data, dict) or not isinstance(data.get("phase"), str) or not isinstance(data.get("cases"), list):
        raise DriverError(f"manifest '{path}' must be an object with string 'phase' and array 'cases'")
    return data


def load_manifest(path: Path) -> dict:
    """The manifest with its includes merged, every case checked."""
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
    check_cases(data["cases"])
    return data


def check_cases(cases: list) -> None:
    seen = set()
    renders = set()
    compares = []
    for c in cases:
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
            for key in ("sg", "ini", "differsFrom", "sameAs", "variant", "interact", "hashOnly", "frames", "timeStep"):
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
            for key in ("animations", "layers", "time", "bench", "frames"):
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
        if "frames" in c:
            if not _int(c["frames"]) or c["frames"] < 1:
                raise DriverError(f"case '{name}': 'frames' must be a positive integer")
            if "bench" in c:
                raise DriverError(f"case '{name}': 'frames' and 'bench' are exclusive")
        if "timeStep" in c:
            v = c["timeStep"]
            if not isinstance(v, (int, float)) or isinstance(v, bool) or not math.isfinite(v):
                raise DriverError(f"case '{name}': 'timeStep' must be a finite number (seconds)")
            if "frames" not in c:
                raise DriverError(f"case '{name}': 'timeStep' needs 'frames'")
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
    for c in cases:
        for key, other in (("differsFrom", (c.get("differsFrom") or {}).get("case")), ("sameAs", c.get("sameAs"))):
            if other is None:
                continue
            if other == c["name"]:
                raise DriverError(f"case '{c['name']}': {key} itself")
            if other not in renders:
                raise DriverError(f"case '{c['name']}': {key} '{other}' is not a render case")
            if key == "differsFrom" and f"{c['name']}{DIFFERS_SUFFIX}".lower() in seen:
                raise DriverError(f"case '{c['name']}': the name '{c['name']}.differsFrom' is taken (differsFrom helper)")


# --- d3d12 mirror (plan F7 Task 4) ----------------------------------------------------------------

@dataclasses.dataclass
class Mirror:
    """The mirrored cases of one phase: `cases` (d3d12 render cases and their pairs, as load_manifest returns them), the
    `partners` (the phase's own vulkan / d3d11 render cases, by name), the names of the `skipped` T0 cases and the pairs
    whose bound an override raised (`raised`: name -> the "consistency" bound). A web mirror (plan F10 Task 15): `skipped` are
    the render cases that it does not take, and `cases` can lack a pair."""
    phase: str
    cases: list[dict]
    partners: dict[str, dict]
    skipped: list[str]
    raised: dict[str, float] = dataclasses.field(default_factory=dict)


def mirror_cases(cases: list[dict], backend: str, consistency: dict) -> Mirror:
    """Derives the `backend` cases of a manifest's `cases` (rules: module docstring)."""
    def renamed(text: str) -> str:
        return BACKEND_TOKEN.sub(backend, text)

    def renamed_case(name: str) -> str:
        return renamed(name) if BACKEND_TOKEN.search(name) else f"{name}.{backend}"

    def flip(case: dict) -> float:
        return case.get("thresholdFlip", GOLDEN_DEFAULT_FLIP)

    level = MIRRORED_LEVEL.get(backend)
    skipped = [c["name"] for c in cases if "compareWith" not in c and c.get("d3d11FeatureLevel") != level]
    twins: dict[str, list[dict]] = {}
    for c in cases:
        if "compareWith" not in c and c.get("d3d11FeatureLevel") == level:
            twins.setdefault(renamed_case(c["name"]), []).append(c)
    out: list[dict] = []
    partners: dict[str, dict] = {}
    for name, group in twins.items():
        group = sorted(group, key=lambda c: c["backend"])  # d3d11 before vulkan
        if name in (c["name"] for c in group) or len({c["backend"] for c in group}) != len(group) or \
                not all(c["backend"] in HASH_BACKENDS for c in group):
            raise DriverError(f"mirror: cannot derive one {backend} case from {', '.join(c['name'] for c in group)}")
        case = {**group[0], "name": name, "backend": backend}
        for key in ("thresholdFlip", "thresholdReason", "d3d11FeatureLevel"):
            case.pop(key, None)
        widest = max(group, key=flip)
        for key in ("thresholdFlip", "thresholdReason"):
            if key in widest:
                case[key] = widest[key]
        if "out" in case:
            case["out"] = renamed(case["out"])
        if "sameAs" in case:
            case["sameAs"] = renamed_case(case["sameAs"])
        if "differsFrom" in case:
            case["differsFrom"] = {**case["differsFrom"], "case": renamed_case(case["differsFrom"]["case"])}
        out.append(case)
        for c in (c for c in group if c["backend"] in consistency):
            partners[c["name"]] = c
            out.append({"name": f"{name}_vs_{c['backend']}", "test": name, "compareWith": c["name"],
                        **consistency[c["backend"]]})
    return Mirror("", out, partners, skipped)


def apply_override(case: dict, override: dict) -> None:
    where = f"mirror: override '{case['name']}'"
    if not isinstance(override, dict):
        raise DriverError(f"{where} must be an object")
    for key in override:
        if key not in ("thresholdFlip", "thresholdReason", "probes"):
            raise DriverError(f"{where}: unknown key '{key}'")
    if "thresholdFlip" in override:
        if not isinstance(override.get("thresholdReason"), str) or not override["thresholdReason"].strip():
            raise DriverError(f"{where}: 'thresholdFlip' needs a 'thresholdReason'")
        if "compareWith" not in case and isinstance(override["thresholdFlip"], (int, float)) and \
                override["thresholdFlip"] > case.get("thresholdFlip", GOLDEN_DEFAULT_FLIP):
            raise DriverError(f"{where}: thresholdFlip {override['thresholdFlip']} is above the larger twin value "
                              f"{case.get('thresholdFlip', GOLDEN_DEFAULT_FLIP)}")
    if "probes" in override and "compareWith" in case:
        raise DriverError(f"{where}: 'probes' is a render-case key (not for a pair)")
    case.update(override)


def mirror_partners(backend: str, consistency, path: Path) -> tuple[str, ...]:
    """The backends that "consistency" has to name: both for d3d12, the named ones for a web mirror (at least one)."""
    if backend == "d3d12" or not isinstance(consistency, dict) or not consistency:
        return HASH_BACKENDS
    allowed = ("d3d11",) if backend in MIRRORED_LEVEL else HASH_BACKENDS
    for name in consistency:
        if name not in allowed:
            raise DriverError(f"'{path}': 'consistency': unknown partner '{name}' ({', '.join(allowed)})")
    return tuple(consistency)


def load_mirror(backend: str, phase: str) -> Mirror:
    """The mirror of `phase` as tests/golden/f07/mirror.json (d3d12) or f10/mirror_<backend>.json configures it."""
    path = GOLDEN_DIR / (MIRROR_CONFIG if backend == "d3d12" else Path("f10") / f"mirror_{backend}.json")
    try:
        cfg = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise DriverError(f"cannot read '{path}': {e}") from e
    if not isinstance(cfg, dict) or cfg.get("backend") != backend or not isinstance(cfg.get("phase"), str):
        raise DriverError(f"'{path}': expected an object with 'phase' and \"backend\": \"{backend}\"")
    phases, consistency, overrides = cfg.get("phases"), cfg.get("consistency"), cfg.get("overrides", {})
    if not isinstance(phases, list) or not all(isinstance(p, str) and CASE_NAME.match(p) for p in phases):
        raise DriverError(f"'{path}': 'phases' must be a list of phase ids")
    if phase not in phases:
        raise DriverError(f"'{path}': phase '{phase}' is not in 'phases'")
    known = mirror_partners(backend, consistency, path)
    if not isinstance(consistency, dict) or set(consistency) != set(known) or \
            not all(isinstance(v, dict) and set(v) == {"thresholdFlip", "thresholdReason"}
                    for v in consistency.values()):
        raise DriverError(f"'{path}': 'consistency' needs thresholdFlip and thresholdReason for "
                          f"{', '.join(known)}")
    if not isinstance(overrides, dict):
        raise DriverError(f"'{path}': 'overrides' must be an object")
    # Every phase is derived, so an override that no longer matches anything is found by any run.
    mirrors = {p: mirror_cases(load_manifest(manifest_path(GOLDEN_DIR, p))["cases"], backend, consistency)
               for p in phases}
    for name, override in overrides.items():
        targets = [(m, c) for m in mirrors.values() for c in m.cases if c["name"] == name]
        if not targets:
            raise DriverError(f"'{path}': override '{name}' matches no mirrored case or pair")
        for m, c in targets:
            bound = c.get("thresholdFlip")
            apply_override(c, override)
            if "compareWith" in c and isinstance(c["thresholdFlip"], (int, float)) and c["thresholdFlip"] > bound:
                if sum(p.get("test") == c["test"] for p in m.cases) != 2:
                    raise DriverError(f"'{path}': override '{name}': the case has no Vulkan and D3D11 twins to compare, so "
                                      "its bound cannot be raised")
                m.raised[name] = bound
    mirror = mirrors[phase]
    mirror.phase = cfg["phase"]
    if not mirror.cases:
        raise DriverError(f"'{path}': phase '{phase}' has no case to mirror")
    check_cases(mirror.cases + list(mirror.partners.values()))
    return mirror


def mirror_names(mirror: Mirror, backend: str, phase: str) -> tuple[str, str]:
    """(phase name of the results and the output directory, file name of the hashes). f10 has three mirrors of a phase."""
    if backend == "d3d12":
        return f"{mirror.phase}-{phase}", f"render_hashes.{phase}.txt"
    return f"{mirror.phase}-{backend}-{phase}", f"render_hashes.{backend}.{phase}.txt"


def mirror_summary(mirror: Mirror, backend: str, phase: str) -> str:
    renders = [c["name"] for c in mirror.cases if "compareWith" not in c]
    pairs = {c["test"] for c in mirror.cases if "compareWith" in c}
    text = f"mirror {backend} of {phase}: {len(renders)} case(s), {len(mirror.cases) - len(renders)} pair(s); "
    if backend == "d3d12":
        return text + f"{len(mirror.skipped)} d3d11FeatureLevel case(s) skipped (T0; {backend} is T2)"
    only = f"d3d11FeatureLevel {MIRRORED_LEVEL[backend]}" if backend in MIRRORED_LEVEL else "no d3d11FeatureLevel"
    alone = [n for n in renders if n not in pairs]
    return text + f"{len(mirror.skipped)} case(s) skipped (taken: {only}); {len(alone)} case(s) without a partner" + \
        (f": {', '.join(alone)}" if alone else "")


def apply_raised_pairs(results: dict, pairs: list[dict], raised: dict[str, float]) -> None:
    """Removes the "<pair>.twins" helper comparisons (Vulkan vs D3D11 render of the pair's case) from results.json and
    applies the rule for a raised pair bound (module docstring): FAIL "override-not-allowed"."""
    helpers = {n + TWINS_SUFFIX: n for n in raised}
    twins = {helpers[c["name"]]: c.get("flipMean") for c in results.get("cases", []) if c.get("name") in helpers}
    results["cases"] = [c for c in results.get("cases", []) if c.get("name") not in helpers]
    override = {c["name"]: c["thresholdFlip"] for c in pairs if c["name"] in raised}
    for case in results["cases"]:
        name = case.get("name")
        if name not in raised:
            continue
        flip, bound = twins.get(name), raised[name]
        case["twinsFlip"] = flip
        if not isinstance(flip, (int, float)):
            msg = "the mean FLIP of the case's Vulkan and D3D11 renders is unknown"
        elif not flip > bound:
            msg = f"the case's own Vulkan vs D3D11 mean FLIP {flip:g} is not over the bound {bound:g}"
        elif override[name] > flip + OVERRIDE_MARGIN + 1e-9:  # 1e-9: decimal values in binary
            msg = f"{override[name]:g} is above the case's own Vulkan vs D3D11 mean FLIP {flip:g} + {OVERRIDE_MARGIN:g}"
        else:
            continue
        msg = "override not allowed: " + msg
        case["status"] = "FAIL"
        case["reason"] = "override-not-allowed"
        case["detail"] = (case.get("detail") + "; " if case.get("detail") else "") + msg
        print(f"run_golden: case '{name}': {msg}", file=sys.stderr)


def apply_partner_baseline(results: dict, pairs: list[dict], renders: dict[str, str | None],
                           baseline: dict[str, str]) -> None:
    """A pair whose partner render is not the phase's accepted one (sha256 in render_hashes.txt) proves nothing: FAIL
    "partner-not-baseline"."""
    partner_of = {c["name"]: c["compareWith"] for c in pairs}
    for case in results.get("cases", []):
        partner = partner_of.get(case.get("name"))
        if partner is None or (renders[partner] is not None and renders[partner] == baseline.get(partner)):
            continue
        case["status"] = "FAIL"
        case["reason"] = "partner-not-baseline"
        msg = f"partner {partner} is not the baseline render: {renders[partner] or 'no render'} != " \
              f"{baseline.get(partner, 'not listed')}"
        case["detail"] = (case.get("detail") + "; " if case.get("detail") else "") + msg
        print(f"run_golden: case '{case['name']}': {msg}", file=sys.stderr)


# --- the Vulkan cases on Metal (plan F13 Task 8) --------------------------------------------------

def metal_cases(cases: list[dict]) -> tuple[list[dict], dict[str, str]]:
    """(the metal cases of a manifest's `cases`, {metal case: its vulkan case}); rules: module docstring."""
    def renamed(name: str, backend: str = "metal") -> str:
        return BACKEND_TOKEN.sub(backend, name) if BACKEND_TOKEN.search(name) else f"{name}.{backend}"

    by_name = {c["name"]: c for c in cases}
    out, sources = [], {}
    for c in cases:
        if c.get("backend") != "vulkan":
            continue
        case = {**c, "name": renamed(c["name"]), "backend": "metal"}
        twin = by_name.get(renamed(c["name"], "d3d11"), {})
        if c.get("ref", "").endswith(".vulkan.png") and "ref" in twin:
            case.update({k: twin[k] for k in ("ref", "thresholdFlip", "thresholdReason") if k in twin})
        if "out" in case:
            case["out"] = BACKEND_TOKEN.sub("metal", case["out"])
        if "sameAs" in case:
            case["sameAs"] = renamed(case["sameAs"])
        if "differsFrom" in case:
            case["differsFrom"] = {**case["differsFrom"], "case": renamed(case["differsFrom"]["case"])}
        out.append(case)
        sources[case["name"]] = c["name"]
    return out, sources


def apply_partner_report(results: dict, sources: dict[str, str]) -> None:
    """Moves the mean FLIP of the "<name>.partner" helper comparisons into "flipVsVulkan" of their cases. No verdict."""
    helpers = {c["name"]: c for c in results.get("cases", []) if c.get("name", "").endswith(PARTNER_SUFFIX)
               and c["name"][:-len(PARTNER_SUFFIX)] in sources}
    results["cases"] = [c for c in results.get("cases", []) if c.get("name") not in helpers]
    for case in results["cases"]:
        flip = helpers.get(case.get("name", "") + PARTNER_SUFFIX, {}).get("flipMean")
        if flip is not None:
            case["flipVsVulkan"] = flip
            print(f"run_golden: report only: {case['name']} against the vulkan render of --partner-dir: mean FLIP {flip:.5f}")


# --- part of a phase, thresholds of one adapter (plan F12 Task 8) -----------------------------------

def filter_cases(cases: list[dict], backends: list[str] | None, only: list[str]) -> list[dict]:
    """The cases of a run with --backends / --only (rules: module docstring)."""
    known = {c["backend"] for c in cases if "compareWith" not in c}
    for b in backends or []:
        if b not in known | set(HASH_BACKENDS):
            raise DriverError(f"--backends '{b}': no case of the phase has this backend ({', '.join(sorted(known))})")
    keep = {c["name"] for c in cases if "compareWith" not in c and (backends is None or c["backend"] in backends)}
    if only:
        for glob in only:
            if not any(fnmatch.fnmatchcase(n, glob) for n in keep):
                raise DriverError(f"--only '{glob}' matches no render case")
        keep = {n for n in keep if any(fnmatch.fnmatchcase(n, g) for g in only)}
    if not keep:
        raise DriverError(f"--backends {','.join(backends or [])}: no case left to run")
    out = [c for c in cases if ({c["test"], c["compareWith"]} <= keep if "compareWith" in c else c["name"] in keep)]
    for c in out:
        for key, other in (("differsFrom", (c.get("differsFrom") or {}).get("case")), ("sameAs", c.get("sameAs"))):
            if other is not None and other not in keep:
                raise DriverError(f"case '{c['name']}': its {key} case '{other}' is not in this run")
    return out


def load_adapter_overrides(path: Path) -> tuple[str, dict[str, dict[str, dict]]]:
    """(adapter glob, {phase: {render case: override}}) of an --adapter-overrides file, every entry checked."""
    doc = _read_json(path)
    if not isinstance(doc, dict) or set(doc) != {"comment", "adapter", "smoke", "overrides"} or \
            not isinstance(doc["adapter"], str) or not doc["adapter"] or not isinstance(doc["smoke"], list) or \
            not isinstance(doc["overrides"], dict):
        raise DriverError(f"'{path}': expected an object with 'comment', 'adapter', 'smoke' (list) and 'overrides' (object)")
    phases: dict[str, dict[str, dict]] = {}
    out: dict[str, dict[str, dict]] = {}
    for key in [*doc["smoke"], *doc["overrides"]]:
        phase, _, name = key.partition(":") if isinstance(key, str) else ("", "", "")
        if not CASE_NAME.match(phase) or not name:
            raise DriverError(f"'{path}': {key!r} is not '<phase>:<render case>'")
        if phase not in phases:
            manifest = load_manifest(manifest_path(GOLDEN_DIR, phase))["cases"]
            phases[phase] = {c["name"]: c for c in [*manifest, *metal_cases(manifest)[0]] if "compareWith" not in c}
        if name not in phases[phase]:
            raise DriverError(f"'{path}': '{key}' is not a render case")
    for key, o in doc["overrides"].items():
        phase, _, name = key.partition(":")
        where = f"'{path}': override '{key}'"
        if not isinstance(o, dict) or not set(o) <= {"ignoreOneStep", "thresholdFlip", "ref", "refReason", "cvars", "cvarsReason",
                                                     "measuredFlip", "thresholdReason"}:
            raise DriverError(f"{where}: only ignoreOneStep, thresholdFlip, ref, refReason, cvars, cvarsReason, measuredFlip and "
                              f"thresholdReason are known (got {o!r})")
        if "ignoreOneStep" in o:
            if o["ignoreOneStep"] is not True:
                raise DriverError(f"{where}: 'ignoreOneStep' must be true")
            if "thresholdFlip" in o:
                raise DriverError(f"{where}: 'ignoreOneStep' and 'thresholdFlip' exclude each other")
        if "ref" in o:
            check_override_ref(o, phases[phase][name], manifest_path(GOLDEN_DIR, phase).parent, where)
        elif "refReason" in o:
            raise DriverError(f"{where}: 'refReason' needs a 'ref'")
        check_override_cvars(o, where)
        for number in ("measuredFlip",) if "thresholdFlip" not in o and ("ignoreOneStep" in o or "ref" in o) else \
                ("thresholdFlip", "measuredFlip"):
            v = o.get(number)
            if not isinstance(v, (int, float)) or isinstance(v, bool) or not math.isfinite(v):
                raise DriverError(f"{where}: '{number}' must be a number")
        if not isinstance(o.get("thresholdReason"), str) or not o["thresholdReason"].strip():
            raise DriverError(f"{where}: needs a 'thresholdReason' (the cause of the difference)")
        own = phases[phase][name].get("thresholdFlip", GOLDEN_DEFAULT_FLIP)
        if o["measuredFlip"] <= own:
            raise DriverError(f"{where}: measuredFlip {o['measuredFlip']} is not over the case's own threshold {own}")
        if o.get("thresholdFlip", 0.0) > o["measuredFlip"] + OVERRIDE_MARGIN + 1e-9:  # 1e-9: decimal values in binary
            raise DriverError(f"{where}: thresholdFlip {o['thresholdFlip']} is above measuredFlip + {OVERRIDE_MARGIN}")
        out.setdefault(phase, {})[name] = o
    return doc["adapter"], out


def check_override_ref(override: dict, case: dict, base: Path, where: str) -> None:
    """The "ref" of an override: another existing image than the case's own reference, and a reason for it."""
    ref = override["ref"]
    if not isinstance(ref, str):
        raise DriverError(f"{where}: 'ref' must be a string")
    if not isinstance(override.get("refReason"), str) or not override["refReason"].strip():
        raise DriverError(f"{where}: 'ref' needs a 'refReason'")
    if "ref" not in case:
        raise DriverError(f"{where}: 'ref': the case has no reference")
    if (base / ref).resolve() == (base / case["ref"]).resolve():
        raise DriverError(f"{where}: '{ref}' is the case's own reference")
    if not (base / ref).is_file():
        raise DriverError(f"{where}: the reference '{ref}' does not exist")


def check_override_cvars(override: dict, where: str) -> None:
    """The "cvars" of an override: settings, a reason for them, and a "ref" that was rendered with them."""
    if "cvars" not in override:
        if "cvarsReason" in override:
            raise DriverError(f"{where}: 'cvarsReason' needs 'cvars'")
        return
    cvars = override["cvars"]
    if not isinstance(cvars, list) or not cvars or not all(isinstance(v, str) and re.fullmatch(r"[^=\s]+=\S.*", v) for v in cvars):
        raise DriverError(f"{where}: 'cvars' must be a list of '<name>=<value>'")
    if not isinstance(override.get("cvarsReason"), str) or not override["cvarsReason"].strip():
        raise DriverError(f"{where}: 'cvars' needs a 'cvarsReason'")
    if "ref" not in override:
        raise DriverError(f"{where}: 'cvars' needs a 'ref' that was rendered with them")


def apply_adapter_overrides(cases: list[dict], glob: str, overrides: dict[str, dict], adapters: dict[str, str]) -> set[str]:
    """Applies the overrides to the cases whose backend runs on an adapter that matches `glob`: a wider threshold, another
    reference and more cvars are set in the case, the names of the cases with "ignoreOneStep" are returned."""
    ignore: set[str] = set()
    for b, adapter in adapters.items():
        if not fnmatch.fnmatchcase(adapter, glob):
            print(f"run_golden: {b}: adapter overrides not used: {adapter} is not {glob}")
            continue
        used = []
        for c in cases:
            if c.get("backend") == b and c["name"] in overrides:
                o = overrides[c["name"]]
                c["thresholdReason"] = o["thresholdReason"]
                if "thresholdFlip" in o:
                    c["thresholdFlip"] = o["thresholdFlip"]
                if "ignoreOneStep" in o:
                    ignore.add(c["name"])
                if "ref" in o:
                    print(f"run_golden: case '{c['name']}': compared with {o['ref']} instead of {c['ref']}: {o['refReason']}")
                    c.update(ref=o["ref"], refReason=o["refReason"])
                if "cvars" in o:
                    print(f"run_golden: case '{c['name']}': rendered with {' '.join(o['cvars'])}: {o['cvarsReason']}")
                    c.update(cvars=c.get("cvars", []) + o["cvars"], adapterCvars=o["cvars"], cvarsReason=o["cvarsReason"])
                used.append(c["name"])
        print(f"run_golden: {b}: adapter overrides: {len(used)} used on {adapter}" + (f": {', '.join(used)}" if used else ""))
    return ignore


def without_one_step(test: bytes, ref: bytes) -> tuple[bytes, float]:
    """(RGBA8 `test` with the reference's pixel wherever no channel differs by more than one step of 255, the share of the
    pixels that were replaced)."""
    out, replaced = bytearray(test), 0
    for p in range(0, len(test), 4):
        if test[p:p + 4] != ref[p:p + 4] and all(abs(test[p + c] - ref[p + c]) <= 1 for c in range(4)):
            out[p:p + 4] = ref[p:p + 4]
            replaced += 1
    return bytes(out), replaced / max(1, len(test) // 4)


def write_without_one_step(test: Path, ref: Path, out: Path) -> float | None:
    """Writes `test` without its one-step differences to `out` (the channels of `test`) and returns their share. None when an
    image is missing or the sizes differ: golden fails such a case itself."""
    (w, h, a), (rw, rh, b) = read_rgba(test), read_rgba(ref)
    if (w, h) != (rw, rh) or not a:
        return None
    pixels, share = without_one_step(a, b)
    channels = {2: 3, 6: 4}[test.read_bytes()[25]]  # IHDR colour type; golden compares equal channel counts only
    if channels == 3:
        pixels = b"".join(pixels[p:p + 3] for p in range(0, len(pixels), 4))
    out.write_bytes(encode_png(w, h, pixels, channels))
    return share


def apply_one_step(results: dict, shares: dict[str, float]) -> None:
    """Removes the "<name>.withoutOneStep" helper comparisons and gives their verdict to the cases of `shares`. A case that
    failed for another reason than its mean FLIP (no image, another size) keeps that."""
    helpers = {c["name"]: c for c in results.get("cases", []) if c.get("name", "").endswith(ONE_STEP_SUFFIX)
               and c["name"][:-len(ONE_STEP_SUFFIX)] in shares}
    results["cases"] = [c for c in results.get("cases", []) if c.get("name") not in helpers]
    for case in results["cases"]:
        name = case.get("name")
        if name not in shares or case.get("reason") not in ("ok", "over-threshold"):
            continue
        rest = helpers.get(name + ONE_STEP_SUFFIX) or {"status": "FAIL", "reason": "no-result", "flipMean": None}
        case.update(status=rest["status"], reason=rest["reason"], flipWithoutOneStep=rest["flipMean"], oneStepShare=shares[name])
        without = "no value" if rest["flipMean"] is None else f"{rest['flipMean']:.5f}"
        case["detail"] = (f"one-step differences ignored: {shares[name]:.2%} of the pixels; mean FLIP {case['flipMean']:.5f} with "
                          f"them, {without} without, threshold {case.get('thresholdFlip')}").replace("%", " %", 1)
        print(f"run_golden: case '{name}': {case['detail']}")


def apply_rendered_only(results: dict, cases: list[dict]) -> None:
    """A hashOnly case that nothing was compared for: PASS -> RENDERED."""
    names = {c["name"] for c in cases if c.get("hashOnly") and not c.get("probes") and "differsFrom" not in c}
    done = [c for c in results.get("cases", []) if c.get("name") in names and c.get("status") == "PASS"]
    for case in done:
        case.update(status="RENDERED", reason="no-comparison", detail="rendered, not compared")
    if done:
        print(f"run_golden: rendered, not compared: {len(done)} ({', '.join(c['name'] for c in done)})")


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
    return sum(1 for c in results.get("cases", []) if c.get("status") not in ("PASS", "XFAIL", "RENDERED"))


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
        (out_dir / f"{c['name']}{TWINS_SUFFIX}.diff.png").unlink(missing_ok=True)
        (out_dir / f"{c['name']}{ONE_STEP_SUFFIX}.diff.png").unlink(missing_ok=True)
        if "out" in c:
            case_output(c, out_dir).unlink(missing_ok=True)


# --- PNG decoding (probes) and encoding (renders without their one-step differences) --------------

def encode_png(w: int, h: int, px: bytes, channels: int) -> bytes:
    """An 8-bit gray (1), RGB (3) or RGBA (4) PNG."""
    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    raw = b"".join(b"\0" + px[y * w * channels:(y + 1) * w * channels] for y in range(h))
    header = struct.pack(">IIBBBBB", w, h, 8, {1: 0, 3: 2, 4: 6}[channels], 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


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

def parse_hash_header(line: str, backends: tuple[str, ...] = HASH_BACKENDS) -> dict:
    """{adapter, <backend>: <version> ..., config, commit}; the file's backends in their fixed order."""
    versions = "".join(rf"{b} (?P<{b}>[^;]*); " for b in backends)
    m = re.match(rf"^# adapter: (?P<adapter>.*); {versions}config (?P<config>[^;]*); commit (?P<commit>\S*)$",
                 line.rstrip("\r\n"))
    if not m:
        raise DriverError(f"render hash header must be '# adapter: <name>; {'; '.join(f'{b} <v>' for b in backends)}; "
                          f"config <c>; commit <sha>' (got {line.strip()!r})")
    return m.groupdict()


def identity_text(h: dict, backends: tuple[str, ...] = HASH_BACKENDS) -> str:
    return "; ".join([h["adapter"]] + [f"{b} {h[b]}" for b in backends])


def format_hash_header(ident: dict, config: str, commit: str, backends: tuple[str, ...] = HASH_BACKENDS) -> str:
    return f"# adapter: {identity_text(ident, backends)}; config {config}; commit {commit}"


def baseline_mismatch(header: dict, ident: dict, config: str, backends: tuple[str, ...]) -> str | None:
    """Why the hashes of `header` cannot be compared with this run's renders; None = they can."""
    if identity_text(header, backends) != identity_text(ident, backends):
        return f"adapter {identity_text(header, backends)} != {identity_text(ident, backends)}"
    if header["config"] != config:
        return f"config {header['config']} != {config}"
    return None


def read_hashes(path: Path, backends: tuple[str, ...] = HASH_BACKENDS) -> tuple[dict, dict[str, str]]:
    """(header fields, {case name: sha256}) of a render_hashes.txt. A malformed line is a DriverError naming
    <file>:<line>."""
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except (OSError, UnicodeDecodeError) as e:
        raise DriverError(f"cannot read '{path}': {e}") from e
    if not lines:
        raise DriverError(f"{path.name}:1: empty file (no header)")
    header = parse_hash_header(lines[0], backends)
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


def dump_caps(headless: Path, work: Path, backend: str) -> dict | None:
    """The DeviceCaps of `headless --backend <b> --dump-caps`; None when that fails."""
    out = work / f"caps_{backend}.json"
    out.unlink(missing_ok=True)
    proc = subprocess.run([str(headless), "--backend", backend, "--dump-caps", str(out)], capture_output=True, text=True,
                          encoding="utf-8", errors="replace")
    try:
        caps = json.loads(out.read_text(encoding="utf-8")) if proc.returncode == 0 else None
    except (OSError, ValueError):
        caps = None
    return caps if isinstance(caps, dict) else None


def device_identity(headless: Path, work: Path, backends: tuple[str, ...] = HASH_BACKENDS) -> dict:
    """{adapter, <backend>: <version> ...} of this machine from `headless --backend <b> --dump-caps` (once per backend). A backend
    whose dump fails has the version "unavailable"; two different adapter names are joined with " | "."""
    names, versions = [], {}
    for b in backends:
        caps = dump_caps(headless, work, b)
        if caps is None:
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
    if case.get("frames") is not None:  # plan F8 Task 4
        cmd += ["--frames", str(case["frames"])]
    if case.get("timeStep") is not None:
        cmd += ["--time-step", repr(case["timeStep"])]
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
TWINS_SUFFIX = ".twins"
ONE_STEP_SUFFIX = ".withoutOneStep"
PARTNER_SUFFIX = ".partner"
OVERRIDE_MARGIN = 0.002  # plan F7 Global Constraints: a pair override is at most the twins' mean FLIP + this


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


@dataclasses.dataclass
class Render:
    frame_ms: float | None  # frame_ms_avg of a "bench" case
    failure: str | None     # None when headless exited 0 and wrote the PNG, else "headless exited <N>" / "... no PNG"
    stdout: str
    stderr: str


def render_case(headless: Path, case: dict, png: Path) -> Render:
    """Runs headless for one case. Prints nothing: the caller prints the output in case order."""
    proc = subprocess.run(headless_command(headless, case, png), capture_output=True, text=True, encoding="utf-8",
                          errors="replace")
    return render_result(case, png, proc.returncode, proc.stdout or "", proc.stderr or "")


def render_result(case: dict, png: Path, code: int, out: str, err: str) -> Render:
    if code != 0:
        why = f"headless exited {code}"
        return Render(None, why, out, err + f"run_golden: case '{case['name']}': {why} (FAIL, also when expectedFail)\n")
    if not png.is_file():
        return Render(None, "headless wrote no PNG", out,
                      err + f"run_golden: case '{case['name']}': headless exited 0 but wrote no PNG {png}\n")
    m = FRAME_MS_AVG.search(out)
    return Render(float(m.group(1)) if m else None, None, out, err)


def render_all(headless: Path, cases: list[dict], pngs: dict[str, Path], jobs: int) -> dict[str, Render]:
    """Renders `cases`, `jobs` at a time ("bench" cases alone, after the others). The output appears in case order."""
    for c in cases:
        pngs[c["name"]].parent.mkdir(parents=True, exist_ok=True)
    renders: dict[str, Render] = {}
    alone = [c for c in cases if c.get("bench") is not None]
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = [(c["name"], pool.submit(render_case, headless, c, pngs[c["name"]])) for c in cases if c not in alone]
        for name, future in futures:
            renders[name] = future.result()
            sys.stdout.write(renders[name].stdout)
            sys.stderr.write(renders[name].stderr)
    for c in alone:
        r = renders[c["name"]] = render_case(headless, c, pngs[c["name"]])
        sys.stdout.write(r.stdout)
        sys.stderr.write(r.stderr)
    return renders


# --- cases in the browser (plan F10 Task 15) --------------------------------------------------------

def browser_command(backend: str, module: Path) -> list[str]:
    return ["node", str(REPO / "tools" / "webtest" / "webheadless.mjs"), "--serve", "--backend", backend,
            "--module", str(module)]


def check_browser_report(report, backend: str) -> str | None:
    """None: the report names the browser and a hardware adapter; else what is wrong. An unknown value is wrong."""
    if not isinstance(report, dict):
        return "there is none"
    if report.get("backend") != backend:
        return f"it is about {report.get('backend')!r}, not {backend}"
    for key in ("firefox", "mode", "renderer"):  # renderer: the WebGL2 string names the GPU for webgpu too (D9)
        if not isinstance(report.get(key), str) or not report[key]:
            return f"no '{key}'"
    if SOFTWARE_RENDERER.search(report["renderer"]):
        return f"software renderer: {report['renderer']}"
    if backend == "webgpu" and report.get("isFallbackAdapter") is not False:
        return f"no hardware adapter (isFallbackAdapter {report.get('isFallbackAdapter')!r})"
    return None


class BrowserRunner:
    """tools/webtest/webheadless.mjs --serve: one JSON object per line. Its first line is {"report": ...} or {"skipped":
    reason}; then each request {"args": [headless arguments]} has the answer {"code", "stdout", "stderr", "ended"}. "ended"
    = Firefox is gone (with the reason), and so is the runner."""
    CONFIG = "Release"  # the only configuration of a web build

    def __init__(self, backend: str, module: Path, shader_dir: Path):
        self.backend, self.module, self.shader_dir = backend, module, shader_dir
        self.proc: subprocess.Popen | None = None
        self.report: dict = {}
        self.ended: str | None = None  # why the last browser is gone
        self.dead: str | None = None   # why no further case can run
        self.starts = 0

    def __enter__(self) -> "BrowserRunner":
        return self

    def __exit__(self, *_) -> None:
        self.close()

    def close(self) -> None:
        if self.proc:
            for pipe in (self.proc.stdin, self.proc.stdout):
                try:
                    pipe.close()  # the end of its input: the runner closes Firefox and exits
                except OSError:
                    pass
            self.proc.wait()
            self.proc = None

    def _read(self) -> dict | None:
        try:
            answer = json.loads(self.proc.stdout.readline())
        except ValueError:  # also "": the runner ended
            return None
        return answer if isinstance(answer, dict) else None

    def start(self) -> None:
        """Starts a browser and checks its report; DriverError when no case can run in it."""
        self.starts += 1
        self.ended = None
        self.proc = subprocess.Popen(browser_command(self.backend, self.module), stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, text=True, encoding="utf-8", errors="replace")
        first = self._read() or {}
        report = first.get("report")
        if "skipped" in first:
            why = f"browser: skipped: {first['skipped']}"
        elif bad := check_browser_report(report, self.backend):
            why = f"browser report: {bad}"
        elif self.report and self.identity(report) != self.identity(self.report):
            why = f"browser report: {self.identity(report)} after the restart, not {self.identity(self.report)}"
        else:
            self.report = report
            return
        self.close()
        raise DriverError(why)

    def identity(self, report: dict) -> dict:
        """The fields of the hash header."""
        return {"adapter": report["renderer"], self.backend: f"{report['firefox']}, {report['mode']}"}

    def render(self, case: dict, png: Path) -> Render:
        if self.ended and not self.dead:
            if self.starts >= 2:
                self.dead = f"the browser ended twice, the last time: {self.ended}"
            else:
                print(f"run_golden: starting the browser once more ({self.ended})", file=sys.stderr)
                try:
                    self.start()
                except (DriverError, OSError) as e:
                    self.dead = str(e)
        if self.dead:
            why = f"not run: {self.dead}"
            return Render(None, why, "", f"run_golden: case '{case['name']}': {why}\n")
        args = headless_command(Path("headless"), case, png)[1:] + ["--shader-dir", str(self.shader_dir)]
        try:
            self.proc.stdin.write(json.dumps({"args": args}) + "\n")
            self.proc.stdin.flush()
            answer = self._read()
        except OSError:
            answer = None
        if answer is None or not _int(answer.get("code")):
            answer = {"ended": "the runner ended without an answer"}
        out, err = str(answer.get("stdout") or ""), str(answer.get("stderr") or "")
        if answer.get("ended"):
            self.ended = str(answer["ended"])
            self.close()
            return Render(None, self.ended, out, err + f"run_golden: case '{case['name']}': {self.ended}\n")
        return render_result(case, png, answer["code"], out, err)

    def render_all(self, cases: list[dict], pngs: dict[str, Path]) -> dict[str, Render]:
        renders = {}
        for c in cases:
            png = pngs[c["name"]]
            png.parent.mkdir(parents=True, exist_ok=True)
            r = renders[c["name"]] = self.render(c, png)
            sys.stdout.write(r.stdout)
            sys.stderr.write(r.stderr)
        return renders


def runner_error(args: argparse.Namespace) -> str | None:
    """Sets args.runner to its default. Returns what is wrong with the options of the web mirrors."""
    args.runner = args.runner or ("firefox" if args.mirror in FIREFOX_MIRRORS else "native")
    if args.runner == "firefox" and args.mirror not in FIREFOX_MIRRORS:
        return f"--runner firefox needs --mirror {' or '.join(FIREFOX_MIRRORS)}"
    if args.runner == "native" and args.mirror == "webgl2":
        return "webgl2 runs in Firefox only"
    if args.runner == "native" and args.web_build_dir:
        return "--web-build-dir needs --runner firefox"
    if args.runner == "native" and args.mirror == "webgpu" and args.update_hashes:
        return "the hashes of --mirror webgpu come from Firefox (--update-hashes --runner native)"
    return None


def browser_runner(args: argparse.Namespace):
    """The context of run(): a BrowserRunner that is not started yet, or None for the native runner."""
    if args.runner != "firefox":
        return contextlib.nullcontext()
    module = Path(args.web_build_dir or REPO / "build" / f"web-{args.mirror}").resolve() / "apps" / "headless" / "headless.js"
    if not module.is_file():
        raise DriverError(f"cannot find '{module}'; build the target headless of the web build first (docs/web.md)")
    return BrowserRunner(args.mirror, module, Path(args.build_dir).resolve() / "shaders")


def read_rgba(png: Path) -> tuple[int, int, bytes]:
    try:
        return decode_png(png.read_bytes())
    except (OSError, ValueError, zlib.error, struct.error):
        return 0, 0, b""


def run(args: argparse.Namespace, browser: BrowserRunner | None = None) -> int:
    build_dir = Path(args.build_dir)
    if not build_dir.is_absolute():
        build_dir = Path.cwd() / build_dir
    mirror_backend = getattr(args, "mirror", None)
    partner_dir = getattr(args, "partner_dir", None)
    mpath = manifest_path(GOLDEN_DIR, args.phase)
    if mirror_backend:
        mirror = load_mirror(mirror_backend, args.phase)
        phase, hash_name = mirror_names(mirror, mirror_backend, args.phase)
        backends = (mirror_backend,)
        cases, partners, raised = mirror.cases, mirror.partners, mirror.raised
        hash_path = GOLDEN_DIR / mirror.phase / hash_name
    else:
        manifest = load_manifest(mpath)
        phase, backends = manifest["phase"], HASH_BACKENDS
        cases, partners, raised = manifest["cases"], {}, {}
        hash_path = mpath.parent / HASH_FILE
    only, overrides = getattr(args, "only", None) or [], getattr(args, "adapter_overrides", None)
    chosen = args.backends.split(",") if getattr(args, "backends", None) else None
    metal = "metal" in (chosen or [])
    vulkan_names: dict[str, str] = {}
    if metal:
        if len(chosen) > 1:
            raise DriverError("--backends: metal runs alone (its cases are the Vulkan cases of the phase)")
        cases, vulkan_names = metal_cases(cases)
        check_cases(cases)
    partial = bool(chosen or only or overrides)
    order = [c["name"] for c in cases]
    in_manifest = set(order)
    not_run: list[str] = []
    cap_cases = cases
    if partial:
        adapter_glob, adapter_overrides = load_adapter_overrides(Path(overrides)) if overrides else ("", {})
        cap_cases = filter_cases(cases, chosen, [])
        cases = filter_cases(cases, chosen, only)
        not_run = sorted(in_manifest - {c["name"] for c in cases}, key=order.index)
        print(f"run_golden: notRun: {len(not_run)}" + (f" ({', '.join(not_run)})" if not_run else ""))
    if args.phase in PINNED_PHASES and not getattr(args, "no_pins", False):
        pins = load_pins(PINS_FILE, added=True)
        for c in [*cases, *partners.values()]:
            if "compareWith" not in c:
                c["cvars"] = pins + c.get("cvars", [])  # CommandLine: the last value of a cvar wins
        print(f"run_golden: pins: {' '.join(pins)}")
    default_out = GOLDEN_DIR / "out" / (phase if mirror_backend else args.phase)
    out_dir = (Path(args.out_dir) if args.out_dir else default_out).resolve()
    if partner_dir is not None:
        partner_dir = Path(partner_dir).resolve()
        if partner_dir == out_dir:
            raise DriverError(f"--partner-dir '{partner_dir}' is the output directory of this run")
        if not partner_dir.is_dir():
            raise DriverError(f"--partner-dir '{partner_dir}' is not a directory")
    renders = {c["name"]: c for c in cases if "compareWith" not in c}
    pairs = [c for c in cases if "compareWith" in c]
    if mirror_backend:
        print(f"run_golden: {mirror_summary(mirror, mirror_backend, args.phase)}")
    headless = find_exe(build_dir, "apps/headless", "headless", args.config)
    golden = find_exe(build_dir, "tools/golden", "golden", args.config)

    out_dir.mkdir(parents=True, exist_ok=True)
    clean_outputs(out_dir, cases)
    (out_dir / "render").mkdir()
    ignore_one_step: set[str] = set()
    if overrides:
        adapters = {b: str((dump_caps(headless, out_dir, b) or {}).get("adapterName", "unavailable"))
                    for b in sorted({c["backend"] for c in renders.values()})}
        ignore_one_step = apply_adapter_overrides(cases, adapter_glob, adapter_overrides.get(args.phase, {}), adapters)
    if browser:
        browser.start()
        print(f"run_golden: browser: {'; '.join(browser.identity(browser.report).values())}")
    config = browser.CONFIG if browser else args.config

    # Render hash baselines (plan F5 Task 1): read before rendering so a malformed file fails early.
    update_hashes = bool(getattr(args, "update_hashes", False))
    baseline: dict[str, str] | None = None
    ident: dict | None = None
    has_hashes = hash_path.is_file() and not metal
    if has_hashes or update_hashes:
        ident = browser.identity(browser.report) if browser else device_identity(headless, out_dir, backends)
    if has_hashes and not update_hashes:
        header, hashes = read_hashes(hash_path, backends)
        if why := baseline_mismatch(header, ident, config, backends):
            print(f"hash baseline not compared: {why}")
        else:
            baseline = hashes
    elif not update_hashes and not metal:
        print(f"run_golden: hash baseline: none ({hash_path} does not exist)")
    partner_baseline: dict[str, str] | None = None
    if partners:
        header, hashes = read_hashes(mpath.parent / HASH_FILE)
        why = None if partner_dir else baseline_mismatch(header, device_identity(headless, out_dir), args.config,
                                                         HASH_BACKENDS)
        if why:
            print(f"run_golden: partner renders not compared with their baseline: {why}")
        else:
            partner_baseline = hashes

    # Where each render is. A partner's "out" belongs to the normal run, so this run renders it under its plain name.
    pngs = {name: case_output(c, out_dir) for name, c in renders.items()}
    for name, c in partners.items():
        pngs[name] = case_output(c, partner_dir) if partner_dir else out_dir / "render" / f"{name}.png"
    native = [] if browser else list(renders.values())
    outcome = render_all(headless, native + ([] if partner_dir else list(partners.values())), pngs, getattr(args, "jobs", 1))
    if browser:
        outcome |= browser.render_all(list(renders.values()), pngs)
    headless_failed = {name: r.failure for name, r in outcome.items()}
    extra: dict[str, dict] = {}
    for case in renders.values():
        info: dict = {"backend": case["backend"], "scene": case["scene"]}
        if case.get("probes"):
            info["probes"] = check_probes(*read_rgba(pngs[case["name"]]), case["probes"])
        extra[case["name"]] = info

    batch_cases = []
    one_step_shares: dict[str, float] = {}
    for case in cases:
        if "compareWith" in case:
            a, b = renders[case["test"]], (renders | partners)[case["compareWith"]]
            bc = {"name": case["name"], "test": str(pngs[a["name"]]), "ref": str(pngs[b["name"]]),
                  "frameTimeMs": None}
            extra[case["name"]] = {"backendPair": f"{a['backend']} vs {b['backend']}", "scene": a["scene"],
                                   "compare": f"{a['name']} vs {b['name']}"}
        else:
            test = f"render/{case['name']}.png" if "out" not in case else str(pngs[case["name"]])
            if "ref" in case:
                ref = (mpath.parent / case["ref"]).resolve()
            else:  # plan F16 Task 6: the sameAs render, or (hashOnly) the render itself
                ref = pngs[case.get("sameAs", case["name"])]
            bc = {"name": case["name"], "test": test, "ref": str(ref), "frameTimeMs": outcome[case["name"]].frame_ms}
        if case.get("thresholdFlip") is not None:
            bc["thresholdFlip"] = case["thresholdFlip"]
        if case.get("thresholdReason"):
            extra.setdefault(case["name"], {})["thresholdReason"] = case["thresholdReason"]
        if case.get("refReason"):
            extra.setdefault(case["name"], {})["refReason"] = case["refReason"]
        if case.get("adapterCvars"):
            extra.setdefault(case["name"], {}).update(adapterCvars=case["adapterCvars"], cvarsReason=case["cvarsReason"])
        batch_cases.append(bc)
        if case["name"] in ignore_one_step:  # read back by apply_one_step
            filtered = out_dir / "render" / f"{case['name']}{ONE_STEP_SUFFIX}.png"
            share = write_without_one_step(pngs[case["name"]], Path(bc["ref"]), filtered)
            if share is not None:
                one_step_shares[case["name"]] = share
                batch_cases.append({**bc, "name": case["name"] + ONE_STEP_SUFFIX, "test": str(filtered), "frameTimeMs": None})
        if "differsFrom" in case:  # plan F5 Task 1: the mean FLIP of the pair, read back by apply_relations
            batch_cases.append({"name": case["name"] + DIFFERS_SUFFIX, "test": str(pngs[case["name"]]),
                                "ref": str(pngs[case["differsFrom"]["case"]]), "frameTimeMs": None, "thresholdFlip": 1.0})

        if metal and partner_dir and (partner := partner_dir / "render" / f"{vulkan_names[case['name']]}.png").is_file():
            batch_cases.append({"name": case["name"] + PARTNER_SUFFIX, "test": str(pngs[case["name"]]), "ref": str(partner),
                                "frameTimeMs": None, "thresholdFlip": 1.0})  # read back by apply_partner_report

    for pair in (c for c in pairs if c["name"] in raised):  # the case's own twins, read back by apply_raised_pairs
        a, b = (str(pngs[c["compareWith"]]) for c in pairs if c["test"] == pair["test"])
        batch_cases.append({"name": pair["name"] + TWINS_SUFFIX, "test": a, "ref": b, "frameTimeMs": None,
                            "thresholdFlip": 1.0})

    batch_manifest = out_dir / "batch_manifest.json"
    batch_manifest.write_text(json.dumps({"phase": phase, "cases": batch_cases}, indent=2,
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
    current = {name: (None if headless_failed.get(name) else file_sha256(pngs[name])) for name in renders}
    apply_partner_report(res, vulkan_names)
    apply_one_step(res, one_step_shares)
    apply_relations(res, cases, current)
    apply_raised_pairs(res, pairs, raised)
    merge_case_info(res, extra)
    if partner_baseline is not None:
        apply_partner_baseline(res, pairs, {name: file_sha256(pngs[name]) for name in partners}, partner_baseline)
    apply_headless_status(res, cases, headless_failed)
    if baseline is not None:
        n = apply_hash_baseline(res, baseline, current)
        apply_hash_only(res, cases, baseline)
        missing = sorted(set(baseline) - in_manifest)
        print(f"run_golden: hash baseline: {n} render(s) compared ({hash_path.name}, {len(baseline)} listed"
              + (f"; not in the manifest: {', '.join(missing)}" if missing else "") + ")")
    elif partial:
        apply_rendered_only(res, cases)
    if browser:
        res["browser"] = browser.report
        if update_hashes and browser.dead:
            print(f"run_golden: {hash_path} not written: {browser.dead}", file=sys.stderr)
            update_hashes = False
    if update_hashes:
        lines = [format_hash_header(ident, config, current_commit(), backends)]
        skipped = sorted(n for n, sha in current.items() if sha is None)
        lines += [f"{current[n]}  {n}" for n in sorted(current) if current[n] is not None]
        hash_path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
        print(f"run_golden: wrote {hash_path} ({len(lines) - 1} renders)"
              + (f"; not written (headless failed): {', '.join(skipped)}" if skipped else ""))
    failed = apply_expected_fail(res, cases)
    if partial:
        res["notRun"], res["notRunCases"] = len(not_run), not_run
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
    for set_name, xf_count, xf_cap, xf_ok in expected_fail_caps(cap_cases):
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

    print(f"run_golden: phase {phase}: {'PASS' if rc == 0 else 'FAIL'}; report: {report}")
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
                    help="rewrite the render hash file (tests/golden/<phase>/render_hashes.txt; with --mirror d3d12 "
                         "tests/golden/f07/render_hashes.<phase>.txt) from this run's renders (plan F5 Task 1)")
    ap.add_argument("--mirror", choices=MIRROR_BACKENDS, help="run this backend's mirror of the phase (plan F7 Task 4)")
    ap.add_argument("--runner", choices=("native", "firefox"), help="with --mirror: where the mirrored cases run (default: "
                                                                    "firefox for webgpu and webgl2; plan F10 Task 15)")
    ap.add_argument("--web-build-dir", help="with --runner firefox: the web build whose headless runs (default "
                                            "build/web-<backend>); --build-dir is the host build with the shader packs")
    ap.add_argument("--partner-dir", help="with --mirror: output directory of a finished normal run of the phase, whose "
                                          "vulkan / d3d11 renders are the partners (default: render them); with --backends metal: "
                                          "its vulkan renders are compared too, as a report")
    ap.add_argument("--jobs", type=int, default=1, help="headless processes in parallel (default 1)")
    ap.add_argument("--no-pins", action="store_true",
                    help="render with the engine's default cvars (plan F8 Task 1): the pins of tests/golden/f08/pins.json "
                         "are not passed, so renders may differ from the baseline")
    ap.add_argument("--backends", help="only the render cases of these backends (comma-separated), e.g. vulkan; "
                                       "metal: the vulkan cases of the phase on Metal")
    ap.add_argument("--only", action="append", default=[], metavar="GLOB",
                    help="only the render cases whose name matches (may be repeated)")
    ap.add_argument("--adapter-overrides", metavar="FILE",
                    help="thresholds for one adapter, e.g. tests/golden/f12/lavapipe.json; ignored on every other one")
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return EXIT_ERROR if e.code else 0
    if not CASE_NAME.match(args.phase):
        print(f"run_golden: invalid phase '{args.phase}'", file=sys.stderr)
        return EXIT_ERROR
    if args.jobs < 1:
        print("run_golden: --jobs must be >= 1", file=sys.stderr)
        return EXIT_ERROR
    if args.no_pins and args.update_hashes:
        print("run_golden: --no-pins renders are never a baseline (--update-hashes)", file=sys.stderr)
        return EXIT_ERROR
    if args.backends or args.only or args.adapter_overrides:
        for option, given in (("--update-hashes", args.update_hashes), ("--mirror", args.mirror)):
            if given:
                print(f"run_golden: --backends, --only and --adapter-overrides exclude {option}", file=sys.stderr)
                return EXIT_ERROR
    if args.partner_dir is not None and not args.mirror and args.backends != "metal":
        print("run_golden: --partner-dir needs --mirror or --backends metal", file=sys.stderr)
        return EXIT_ERROR
    if why := runner_error(args):
        print(f"run_golden: {why}", file=sys.stderr)
        return EXIT_ERROR
    try:
        with browser_runner(args) as browser:
            return run(args, browser)
    except DriverError as e:
        print(f"run_golden: {e}", file=sys.stderr)
        return EXIT_ERROR
    except OSError as e:
        print(f"run_golden: IO error: {e}", file=sys.stderr)
        return EXIT_ERROR


if __name__ == "__main__":
    sys.exit(main())
