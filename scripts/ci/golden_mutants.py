#!/usr/bin/env python3
"""The proof that a golden rule with "cvars" still finds a wrong render (plan F12 Task 12).

    python3 scripts/ci/golden_mutants.py --build-dir build/linux-clang --out-dir golden-out/mutants

Such a rule of tests/golden/f12/lavapipe.json takes a freedom of the drivers out of a case and ignores the differences of one
step. So each case is rendered here as the rule renders it, and once more per setting of MUTANTS, which stands for a fault of
the renderer. Compared as the rule compares it (its reference, its "ignoreOneStep", the threshold that the case has everywhere),
the first render has to pass and every mutant has to fail. The numbers are an annotation of the job.
Exit code: 0 ok, 1 a mutant is not noticed or a render failed, 2 usage or IO error, or another adapter than that of the rules.
"""
from __future__ import annotations

import argparse
import fnmatch
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import golden_lavapipe as lavapipe  # noqa: E402

run_golden = lavapipe.run_golden
TITLE = "golden mutants"
MUTANTS = {"f08:sg.0.vulkan": ["r.Exposure=1.05", "r.Shadow.Enable=1", "r.Lighting.Specular=1", "r.Upscale.Filter=Bilinear",
                               "r.ScreenPercentage=52", "r.AO.Mode=SSAO"]}


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(prog="golden_mutants.py", allow_abbrev=False)
    ap.add_argument("--build-dir", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--config", default="Debug")
    args = ap.parse_args(argv)
    out_dir = Path(args.out_dir).resolve()
    rules_file = lavapipe.RULES["vulkan"] if isinstance(lavapipe.RULES, dict) else lavapipe.RULES
    try:
        out_dir.mkdir(parents=True, exist_ok=True)
        glob, phases = run_golden.load_adapter_overrides(rules_file)
        headless = run_golden.find_exe(Path(args.build_dir), "apps/headless", "headless", args.config)
        golden = run_golden.find_exe(Path(args.build_dir), "tools/golden", "golden", args.config)
        adapter = str((run_golden.dump_caps(headless, out_dir, "vulkan") or {}).get("adapterName", "unavailable"))
        if not fnmatch.fnmatchcase(adapter, glob):
            raise run_golden.DriverError(f"the adapter is '{adapter}', not {glob}")
        rules = {f"{phase}:{name}": rule for phase, r in phases.items() for name, rule in r.items() if "cvars" in rule}
    except (OSError, ValueError, run_golden.DriverError) as e:
        print(f"golden_mutants: {e}", file=sys.stderr)
        return 2

    lines, errors = [], []
    for key, rule in rules.items():
        phase, _, name = key.partition(":")
        manifest = run_golden.manifest_path(run_golden.GOLDEN_DIR, phase)
        case = next(c for c in run_golden.load_manifest(manifest)["cases"] if c["name"] == name)
        pins = run_golden.load_pins(run_golden.PINS_FILE, added=True) if phase in run_golden.PINNED_PHASES else []
        own = case.get("thresholdFlip", run_golden.GOLDEN_DEFAULT_FLIP)
        texts = []
        for i, mutant in enumerate([None, *MUTANTS.get(key, [])]):
            png = out_dir / f"{name}.{i}.png"
            cvars = pins + case.get("cvars", []) + rule["cvars"] + ([mutant] if mutant else [])
            render = run_golden.render_case(headless, {**case, "cvars": cvars}, png)
            if render.failure:
                errors.append(f"{key}: {mutant or 'no mutant'}: {render.failure}: {render.stderr[-300:]}")
                continue
            flip = lavapipe.mean_flip(golden, png, manifest.parent / rule["ref"], ignore_one_step=rule.get("ignoreOneStep", False))
            if flip is None:
                errors.append(f"{key}: {mutant or 'no mutant'}: golden cannot compare the images")
            elif mutant is None:
                texts.append(f"{key}: {flip:.5f} as the rule renders it (threshold {own})")
                if flip > own:
                    errors.append(f"{key}: the render without a mutant fails: {flip:.5f} of {own}")
            else:
                texts.append(f"{mutant} {flip:.5f}")
                if flip <= own:
                    errors.append(f"{key}: {mutant} is not noticed: {flip:.5f} of {own}")
        if len(MUTANTS.get(key, [])) < 3:
            errors.append(f"{key}: a rule with \"cvars\" needs at least three mutants here")
        lines.append("; ".join(texts))
    if lines:
        print("\n".join(lavapipe.annotations("notice", TITLE, lines)[:4]))
    if errors:
        print("\n".join(lavapipe.annotations("error", TITLE, errors)[:4]))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace", line_buffering=True)
    sys.exit(main(sys.argv[1:]))
