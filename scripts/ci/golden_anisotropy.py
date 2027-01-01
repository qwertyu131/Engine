#!/usr/bin/env python3
"""The proof for the wider golden thresholds on lavapipe (plan F12 Task 8): anisotropic filtering is the cause.

    python3 scripts/ci/golden_anisotropy.py --build-dir build/linux-clang --out-dir golden-out/anisotropy
    python scripts/ci/golden_anisotropy.py --build-dir build/win-msvc --out-dir build/f12/anisotropy --write-inputs

The API leaves the footprint of an anisotropic filter to the driver, so two correct drivers give different pixels. The cases are
those with a "thresholdFlip" or "cvars" in tests/golden/f12/lavapipe.json. Each is rendered here twice, as the case is (up to 16 samples, by its quality level) and with
r.Texture.MaxAnisotropy=1, and compared with the same two renders of the RTX 3070 Ti, which are the inputs of this script:
tests/golden/f12/anisotropy/<case>.a16.png and .a1.png, with inputs.json (adapter, commit, sha256). --write-inputs makes them
again on this adapter. --case <phase>:<case> (may be repeated) adds a case that has no rule yet, to find its cause.

The cause holds for a case when, without the filter, less than half as many pixels differ by more than 2 of 255 and the mean FLIP
between the two adapters is not over the threshold that the case has everywhere (without the one-step differences when the rule
of the case ignores them). Run on the adapter of the inputs, the script
checks that they are still what it renders. The numbers are an annotation of the job.
Exit code: 0 ok, 1 the cause does not hold or a render failed, 2 usage or IO error.
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import golden_lavapipe as lavapipe  # noqa: E402

run_golden = lavapipe.run_golden
INPUTS = run_golden.GOLDEN_DIR / "f12" / "anisotropy"
SETTINGS = {"16": [], "1": ["r.Texture.MaxAnisotropy=1"]}
TITLE = "anisotropic filtering"


def wider_cases(rules: dict) -> list[str]:
    return [key for key, override in rules["overrides"].items() if "thresholdFlip" in override or "cvars" in override]


def one_step_cases(rules: dict) -> list[str]:
    return [key for key, override in rules["overrides"].items() if "ignoreOneStep" in override]


def load_case(key: str) -> dict:
    phase, _, name = key.partition(":")
    manifest = run_golden.load_manifest(run_golden.manifest_path(run_golden.GOLDEN_DIR, phase))
    case = next(c for c in manifest["cases"] if c["name"] == name)
    pins = run_golden.load_pins(run_golden.PINS_FILE, added=True) if phase in run_golden.PINNED_PHASES else []
    return {**case, "cvars": pins + case.get("cvars", [])}


def larger_than_two(a: Path, b: Path) -> tuple[int, int]:
    """(pixels with a channel that differs by more than 2, all pixels)."""
    (w, h, x), (_, _, y) = (run_golden.decode_png(p.read_bytes()) for p in (a, b))
    count = sum(x[p:p + 4] != y[p:p + 4] and any(abs(x[p + c] - y[p + c]) > 2 for c in range(4)) for p in range(0, len(x), 4))
    return count, w * h


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(prog="golden_anisotropy.py", allow_abbrev=False)
    ap.add_argument("--build-dir", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--config", default="Debug")
    ap.add_argument("--write-inputs", action="store_true")
    ap.add_argument("--case", action="append", default=[], metavar="<phase>:<case>")
    args = ap.parse_args(argv)
    out_dir = Path(args.out_dir).resolve()
    try:
        out_dir.mkdir(parents=True, exist_ok=True)
        rules = json.loads(lavapipe.RULES["vulkan"].read_text(encoding="utf-8"))
        cases = {key: load_case(key) for key in wider_cases(rules) + args.case}
        headless = run_golden.find_exe(Path(args.build_dir), "apps/headless", "headless", args.config)
        golden = run_golden.find_exe(Path(args.build_dir), "tools/golden", "golden", args.config)
        inputs = None if args.write_inputs else json.loads((INPUTS / "inputs.json").read_text(encoding="utf-8"))
    except (OSError, ValueError, run_golden.DriverError) as e:
        print(f"golden_anisotropy: {e}", file=sys.stderr)
        return 2
    caps = run_golden.dump_caps(headless, out_dir, "vulkan") or {}
    adapter = str(caps.get("adapterName", "unavailable"))

    lines, errors = [], []
    for key, case in cases.items():
        texts, pixels, flips = [], {}, {}
        for value, cvars in SETTINGS.items():
            name = f"{case['name']}.a{value}.png"
            render = run_golden.render_case(headless, {**case, "cvars": case["cvars"] + cvars}, out_dir / name)
            if render.failure:
                errors.append(f"{key}: {name}: {render.failure}: {render.stderr[-300:]}")
                continue
            if args.write_inputs:
                INPUTS.mkdir(parents=True, exist_ok=True)
                (INPUTS / name).write_bytes((out_dir / name).read_bytes())
                continue
            pixels[value], total = larger_than_two(out_dir / name, INPUTS / name)
            flip, rest = (lavapipe.mean_flip(golden, out_dir / name, INPUTS / name, ignore_one_step=i) for i in (False, True))
            flips[value] = rest if key in one_step_cases(rules) else flip
            if flip is None or rest is None:
                errors.append(f"{key}: {name}: golden cannot compare the images")
                continue
            texts.append(f"{'r.Texture.MaxAnisotropy=1' if cvars else 'as the case is'}: mean FLIP {flip:.5f} ({rest:.5f} without "
                         f"one-step differences), {pixels[value]} pixels of {total} differ by more than 2")
            if adapter == inputs["adapter"] and (out_dir / name).read_bytes() != (INPUTS / name).read_bytes():
                errors.append(f"{key}: {name}: the render of {adapter} differs from its input")
        if len(texts) < 2:
            continue
        own = case.get("thresholdFlip", run_golden.GOLDEN_DEFAULT_FLIP)
        lines.append(f"{key}: {' | '.join(texts)} (own threshold {own})")
        if adapter != inputs["adapter"] and (2 * pixels["1"] >= pixels["16"] or flips["1"] > own):
            errors.append(f"{key}: the filter is not the cause: {' | '.join(texts)} (own threshold {own})")

    if args.write_inputs and not errors:
        doc = {"comment": "Inputs of scripts/ci/golden_anisotropy.py --write-inputs: the cases with a wider threshold in ../lavapipe.json, "
                          "as they are (a16) and with r.Texture.MaxAnisotropy=1 (a1).",
               "adapter": adapter, "apiVersion": caps.get("apiVersion"), "commit": run_golden.current_commit(),
               "sha256": {p.name: run_golden.file_sha256(p) for p in sorted(INPUTS.glob("*.png"))}}
        (INPUTS / "inputs.json").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8", newline="\n")
        print(f"golden_anisotropy: wrote {len(doc['sha256'])} images of {adapter}")
    if lines:
        head = f"{adapter} against {inputs['adapter']} (tests/golden/f12/anisotropy, commit {inputs['commit'][:7]})"
        print("\n".join(lavapipe.annotations("notice", TITLE, [head, *lines])[:4]))
    if errors:
        print("\n".join(lavapipe.annotations("error", TITLE, errors)[:4]))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace", line_buffering=True)
    sys.exit(main(sys.argv[1:]))
