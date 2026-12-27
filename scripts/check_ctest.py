#!/usr/bin/env python3
"""Checks a ctest JUnit file: every test ran and passed, and no test of another machine is missing.

    python scripts/check_ctest.py junit.xml [--names <output of ctest --show-only=json-v1 on the other machine>]

ctest itself exits 0 when tests are skipped. The result is printed as GitHub Actions annotations, which can be read
without a login. Exit codes: 0 ok, 1 a test did not pass or is missing, 2 usage or unreadable file.
"""
import argparse
import json
import sys
import xml.etree.ElementTree as ET


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("junit")
    ap.add_argument("--names")
    args = ap.parse_args(argv)
    try:
        status = {c.get("name"): c.get("status") for c in ET.parse(args.junit).getroot().iter("testcase")}
        names = None
        if args.names:
            with open(args.names, encoding="utf-8") as f:
                names = {t["name"] for t in json.load(f)["tests"]}
    except (OSError, ET.ParseError, ValueError, KeyError) as e:
        print(f"::error title=ctest::cannot read the results: {e}")
        return 2

    bad = [f"{name} ({s})" for name, s in status.items() if s != "run"]
    ok = bool(status) and not bad
    if not status:
        print("::error title=ctest::no test ran")
    elif bad:
        print(f"::error title=ctest::{len(bad)} of {len(status)} tests did not pass: {', '.join(bad)}")
    else:
        print(f"::notice title=ctest::{len(status)} tests, all passed%0A" + "%0A".join(status))
    if names is not None:
        missing = sorted(names - status.keys())
        if missing or not names:
            ok = False
            print(f"::error title=ctest names::missing here: {', '.join(missing) or 'the name list is empty'}")
        print(f"::notice title=ctest names::{len(names)} expected, {len(names & status.keys())} ran here; "
              f"only here: {', '.join(sorted(status.keys() - names)) or 'none'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
