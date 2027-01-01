#!/usr/bin/env python3
"""Checks the names of the backend test cases of rhi_unit_tests against tests/unit/rhi/device_cases.json, so that a case that
vanishes on Metal is an error and not a smaller number in a log (plan F13 Task 8).

    python scripts/check_rhi_cases.py --exe <rhi_unit_tests> --backend vulkan|metal

device_cases.json: "vulkan" is what unit.rhi.vulkan runs on Windows (suites rhi.device and rhi.vulkan), "notOnMetal" the part of it
that unit.rhi.metal does not have, each with its reason. On Metal, suite rhi.device must be the first without the second.
Exit codes: 0 equal, 1 a difference, 2 usage or unreadable input.
"""
import argparse
import json
import subprocess
import sys
from pathlib import Path

CASES = Path(__file__).resolve().parents[1] / "tests" / "unit" / "rhi" / "device_cases.json"
SUITES = {"vulkan": "rhi.device,rhi.vulkan", "metal": "rhi.device"}


def listed(text: str) -> list[str]:
    """The case names in the output of `--list-test-cases`: the lines between the two rulers."""
    rulers = [i for i, line in enumerate(text.splitlines()) if line.startswith("=====")]
    if len(rulers) != 2:
        raise ValueError("no case list in the output of the test program")
    return text.splitlines()[rulers[0] + 1:rulers[1]]


def expected(doc: dict, backend: str) -> list[str]:
    missing, reasons = doc["notOnMetal"], list(doc["notOnMetal"].values())
    unknown = sorted(set(missing) - set(doc["vulkan"]))
    if unknown or not all(isinstance(r, str) and r.strip() for r in reasons):
        raise ValueError(f"notOnMetal: a case without a reason, or not a case of vulkan: {', '.join(unknown)}")
    return [n for n in doc["vulkan"] if backend == "vulkan" or n not in missing]


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(prog="check_rhi_cases.py", allow_abbrev=False)
    ap.add_argument("--exe", required=True)
    ap.add_argument("--backend", required=True, choices=sorted(SUITES))
    ap.add_argument("--cases", default=str(CASES))
    args = ap.parse_args(argv)
    try:
        want = expected(json.loads(Path(args.cases).read_text(encoding="utf-8")), args.backend)
        out = subprocess.run([args.exe, "--list-test-cases", f"--test-suite={SUITES[args.backend]}", "--no-version=true"],
                             capture_output=True, check=True, timeout=60).stdout.decode("utf-8")
        have = listed(out)
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as e:
        print(f"check_rhi_cases: {e}", file=sys.stderr)
        return 2
    for text, names in (("missing in the program", set(want) - set(have)), ("not in the list", set(have) - set(want))):
        for n in sorted(names):
            print(f"{args.backend}: {text}: {n}")
    if set(want) != set(have):
        return 1
    print(f"{args.backend}: {len(have)} cases as listed")
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main(sys.argv[1:]))
