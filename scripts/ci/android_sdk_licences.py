#!/usr/bin/env python3
"""Stops CI before it installs an Android SDK package under a licence that the owner has not accepted.

    python3 scripts/ci/android_sdk_licences.py PACKAGE...        for example "system-images;android-35;default;x86_64"

The owner accepted the Android SDK licence (id android-sdk-license) on 2026-12-27, plan F11 decision D2, and no other one. The
licence of a package is read from Google's package lists, the ones that sdkmanager uses.
Exit code: 0 = every package has that licence, 1 = another licence or an unknown package, 2 = the lists cannot be read.
"""
import sys
import urllib.request
import xml.etree.ElementTree as ET

ACCEPTED = "android-sdk-license"
BASE = "https://dl.google.com/android/repository/"
LISTS = ("repository2-3.xml", "sys-img/android/sys-img2-3.xml")


def packages(xml_text):
    """{path: (licence id, revision)}"""
    out = {}
    for p in ET.fromstring(xml_text).iter("remotePackage"):
        licence, revision = p.find("uses-license"), p.find("revision")
        out[p.get("path")] = (licence.get("ref") if licence is not None else "none",
                              ".".join(x.text or "" for x in revision) if revision is not None else "?")
    return out


def problems(wanted, known):
    out = []
    for name in wanted:
        if name not in known:
            out.append(f"{name}: not in the package lists")
        elif known[name][0] != ACCEPTED:
            out.append(f"{name}: licence '{known[name][0]}', accepted is only '{ACCEPTED}': ask the owner")
    return out


def main(argv):
    if not argv:
        print(__doc__, file=sys.stderr)
        return 2
    known = {}
    try:
        for name in LISTS:
            with urllib.request.urlopen(BASE + name, timeout=60) as r:
                known.update(packages(r.read()))
    except (OSError, ET.ParseError) as e:
        print(f"android_sdk_licences: cannot read {name}: {e}", file=sys.stderr)
        return 2
    for name in argv:
        if name in known:
            print(f"{name}: revision {known[name][1]}, licence {known[name][0]}")
    found = problems(argv, known)
    print("\n".join(found))
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
