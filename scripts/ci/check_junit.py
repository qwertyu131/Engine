#!/usr/bin/env python3
"""Fail a CI test step whose ctest JUnit file has a failed test, an unlisted skipped test, or too few tests.

    python scripts/ci/check_junit.py junit.xml --min-tests N [--allow-skip NAME=REASON]...

Skipped = a <skipped> element, or any status other than "run" and "fail" (ctest writes "notrun" and "disabled").
Only tests that ran count for --min-tests; an allowed skip does not. Names are exact, and every reason is printed,
also the name of an --allow-skip that matched no skipped test (no failure: the entry can go).
Exit code: 0 ok, 1 the file breaks a rule, 2 usage error or unreadable file.
"""
import argparse
import sys
import xml.etree.ElementTree as ET


def allowed_skip(value):
    name, _, reason = value.partition("=")
    if not name.strip() or not reason.strip():
        raise argparse.ArgumentTypeError(f"'{value}': expected NAME=REASON")
    return name.strip(), reason.strip()


def main(argv):
    ap = argparse.ArgumentParser(prog="check_junit.py", allow_abbrev=False)
    ap.add_argument("file")
    ap.add_argument("--min-tests", type=int, required=True, metavar="N")
    ap.add_argument("--allow-skip", type=allowed_skip, action="append", default=[], metavar="NAME=REASON")
    args = ap.parse_args(argv)
    try:
        root = ET.parse(args.file).getroot()
    except (OSError, ET.ParseError) as e:
        print(f"check_junit: cannot read {args.file}: {e}", file=sys.stderr)
        return 2

    allowed = dict(args.allow_skip)
    unused = dict(allowed)
    ran = failed = skipped = 0
    ok = True
    for case in root.iter("testcase"):
        name, status = case.get("name", "?"), case.get("status", "run")
        problem = next((e for e in (case.find("failure"), case.find("error")) if e is not None), None)
        if problem is not None or status == "fail":
            ran += 1
            failed += 1
            ok = False
            print(f"failed: {name}: {problem.get('message', '') if problem is not None else status}")
        elif case.find("skipped") is not None or status != "run":
            skipped += 1
            unused.pop(name, None)
            if name in allowed:
                print(f"allowed skip: {name}: {allowed[name]}")
            else:
                ok = False
                print(f"skipped: {name}: not in the --allow-skip list")
        else:
            ran += 1
    for name in unused:
        print(f"unused --allow-skip: {name}: no skipped test has this name")
    if ran < args.min_tests:
        ok = False
        print(f"{ran} tests ran, expected at least {args.min_tests}")
    print(f"check_junit: {ran} run, {failed} failed, {skipped} skipped: {'OK' if ok else 'FAIL'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main(sys.argv[1:]))
