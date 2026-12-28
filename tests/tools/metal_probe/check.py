#!/usr/bin/env python3
"""Judges the JSON object that metal_probe prints (plan F13 Task 2).

    check.py probe.json --require device,triangle,compute   exit 1 with one line per missing or wrong check
    check.py probe.json --annotate "probe macos-26"         the JSON as ::notice lines, readable without a login
    check.py runs.json  --gate                              gate variant R or C from the committed results

A required check only counts when the Metal API validation layer was active in its process.
"PASS (paravirtual, CI)" is a result on the virtual GPU of a hosted runner; it says nothing about Apple hardware.
"""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "scripts"))
from ci_annotate_failures import MAX_CHARS, escape  # noqa: E402

MAX_NOTICES = 10  # GitHub keeps 10 notices per step

# The values that main.mm must have read back.
EXPECTED = {
    "device": {},
    "triangle": {"centre": [255, 51, 102, 255], "corner": [0, 0, 255, 255]},
    "depth_clear": {"iterations": 20, "wrongBlit": 0, "wrongShader": 0},
    "sample": {"textures": 30, "samplers": 16, "wrong": 0},
    "compute": {"values": 1024, "wrong": 0},
}
GATE_RUNS = 3


def problems(probe, required):
    """One line per required check that is missing, did not end normally or has a wrong value."""
    out = []
    for name in required:
        record = probe.get("checks", {}).get(name)
        if record is None:
            out.append(f"missing: {name}")
            continue
        result = record.get("result") or {}
        last_line = (record.get("stderr") or "").strip().split("\n")[-1]
        if record.get("timedOut"):
            out.append(f"{name}: timed out")
        elif record.get("signal"):
            out.append(f"{name}: ended by signal {record['signal']}: {last_line}")
        elif record.get("exit") != 0:
            out.append(f"{name}: exit code {record.get('exit')}: {result.get('error') or last_line}")
        else:
            out += [f"{name}: {key} is {result.get(key)}, expected {value}"
                    for key, value in EXPECTED[name].items() if result.get(key) != value]
            families = result.get("families", {})
            if name == "device" and not (families.get("Mac2") or families.get("Apple4")):
                out.append(f"device: '{result.get('name')}' has neither family Mac2 nor Apple4")
            if "Debug" not in str(result.get("deviceClass")):
                out.append(f"{name}: the API validation layer was not active (device class '{result.get('deviceClass')}')")
    return out


def notices(text, title):
    """The text as workflow commands. The bars keep white space at the ends of a part."""
    parts = [text[i:i + MAX_CHARS] for i in range(0, len(text), MAX_CHARS)]
    if len(parts) > MAX_NOTICES:
        raise ValueError(f"{len(text)} characters need {len(parts)} notices, GitHub keeps {MAX_NOTICES} per step")
    return [f"::notice title={escape(title, True)} {n}/{len(parts)}::{escape(f'|{part}|')}" for n, part in enumerate(parts, 1)]


def join_notices(messages):
    """The text again, from the messages of all notices in order."""
    return "".join(message.strip()[1:-1] for message in messages)


def gate(data):
    """(variant, lines): R when every gate check is right in every run of one image, at least GATE_RUNS runs; else C."""
    lines, variant = [], "C"
    for image in sorted({run["image"] for run in data["runs"]}):
        runs = [run for run in data["runs"] if run["image"] == image]
        bad = [f"run {run['runId']}: {'; '.join(found)}" for run in runs if (found := problems(run["probe"], EXPECTED))]
        if bad:
            lines.append(f"{image}: C ({' | '.join(bad)})")
        elif len(runs) < GATE_RUNS:
            lines.append(f"{image}: C ({len(runs)} runs, {GATE_RUNS} needed)")
        else:
            lines.append(f"{image}: R ({len(runs)} runs)")
            variant = "R"
    return variant, lines


def main(argv):
    ap = argparse.ArgumentParser(prog="check.py", allow_abbrev=False)
    ap.add_argument("json", type=Path)
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--require", metavar="CHECKS", help=f"comma separated: {', '.join(EXPECTED)}")
    mode.add_argument("--annotate", metavar="TITLE")
    mode.add_argument("--gate", action="store_true")
    args = ap.parse_args(argv)
    required = args.require.split(",") if args.require else []
    if unknown := [name for name in required if name not in EXPECTED]:
        ap.error(f"unknown check: {', '.join(unknown)}")
    data = json.loads(args.json.read_text(encoding="utf-8"))
    if args.gate:
        variant, lines = gate(data)
        print("\n".join([*lines, f"gate variant: {variant}"]))
        return 0
    if args.annotate:
        print("\n".join(notices(json.dumps(data, separators=(",", ":"), sort_keys=True), args.annotate)))
        return 0
    found = problems(data, required)
    print("\n".join(found) if found else f"PASS (paravirtual, CI): {', '.join(required)}")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
