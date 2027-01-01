#!/usr/bin/env python3
"""Stops CI before it installs an Android SDK package under a licence that the owner has not accepted, or in another revision
than the one the results in this repository come from.

    python3 scripts/ci/android_sdk_licences.py PACKAGE...               before the download, for example
                                                                        "system-images;android-35;default;x86_64"
    python3 scripts/ci/android_sdk_licences.py --emulator SDK           puts the pinned emulator into SDK/emulator
    python3 scripts/ci/android_sdk_licences.py --installed SDK PACKAGE...   after it: the revisions of the installed packages

The owner accepted the Android SDK licence (id android-sdk-license) on 2026-12-27, plan F11 decision D2, and no other one. The
licence of a package is read from Google's package lists, the ones that sdkmanager uses. The revisions are pinned in
android_sdk_pins.json next to this file. The emulator is pinned by its archive, which can be another one than the release in the
lists: its licence is the one that the pin file recorded, and the lists must not have that archive under another one. When they no
longer have it, a notice says so.
Exit code: 0 = every package has that licence and its pinned revision, 1 = not, or an unknown package, 2 = the lists cannot be read
or usage.
"""
import hashlib
import json
import shutil
import stat
import sys
import tempfile
import urllib.request
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path
from typing import NamedTuple

ACCEPTED = "android-sdk-license"
BASE = "https://dl.google.com/android/repository/"
LISTS = ("repository2-3.xml", "sys-img/android/sys-img2-3.xml")
PINS_FILE = Path(__file__).with_name("android_sdk_pins.json")


class Package(NamedTuple):
    licence: str
    revision: str
    sha1: tuple = ()  # of its archives, one per host system


def packages(xml_text):
    """{path: Package} of the stable releases, which are what sdkmanager installs."""
    out = {}
    for p in ET.fromstring(xml_text).iter("remotePackage"):
        channel = p.find("channelRef")
        if channel is not None and channel.get("ref") != "channel-0":
            continue
        licence, revision = p.find("uses-license"), p.find("revision")
        out[p.get("path")] = Package(licence.get("ref") if licence is not None else "none",
                                     ".".join(x.text or "" for x in revision) if revision is not None else "?",
                                     tuple((x.text or "").strip() for x in p.iter("checksum")))
    return out


def load_pins():
    return json.loads(PINS_FILE.read_text(encoding="utf-8"))["packages"]


def problems(wanted, known):
    out = []
    for name in wanted:
        if name not in known:
            out.append(f"{name}: not in the package lists")
        elif known[name].licence != ACCEPTED:
            out.append(f"{name}: licence '{known[name].licence}', accepted is only '{ACCEPTED}': ask the owner")
    return out


def archive_licences(xml_text):
    """{file name of an archive: the licences of its packages}, of every release channel."""
    out = {}
    for p in ET.fromstring(xml_text).iter("remotePackage"):
        licence = p.find("uses-license")
        for url in p.iter("url"):
            out.setdefault((url.text or "").strip().rpartition("/")[2], set()).add(licence.get("ref") if licence is not None else "none")
    return out


def pinned_licences(wanted, pins, archives):
    """(problems, notes) about the licences of the packages that are pinned by their archive."""
    out, notes = [], []
    for name in wanted:
        pin = pins.get(name, {})
        if "archive" not in pin:
            continue
        file = pin["archive"].rpartition("/")[2]
        if pin["licence"] != ACCEPTED:
            out.append(f"{name}: {PINS_FILE.name} has the licence '{pin['licence']}', accepted is only '{ACCEPTED}': ask the owner")
        for other in sorted(archives.get(file, set()) - {pin["licence"]}):
            out.append(f"{name}: {file} has the licence '{other}' now, {PINS_FILE.name} has '{pin['licence']}': ask the owner")
        if file not in archives:
            notes.append(f"{name}: {file} is not in Google's list any more; its licence was '{pin['licence']}' when it was pinned")
    return out, notes


def pin_problems(wanted, pins, known):
    """What sdkmanager would install in another revision. The emulator is not a problem: its archive has an address of its own."""
    out = []
    for name in wanted:
        pin, now = pins.get(name), known.get(name)
        if pin is None:
            out.append(f"{name}: not in {PINS_FILE.name}")
        elif "archive" in pin or now is None:
            continue
        elif now.revision != pin["revision"]:
            out.append(f"{name}: Google has revision {now.revision}, {PINS_FILE.name} has {pin['revision']}")
        elif pin["sha1"] not in now.sha1:
            out.append(f"{name}: revision {now.revision} has the SHA-1 {', '.join(now.sha1)}, {PINS_FILE.name} has {pin['sha1']}")
    return out


def revision_problems(wanted, pins, sdk):
    """Installed packages in another revision than the pinned one."""
    out = []
    for name in wanted:
        if name not in pins:
            out.append(f"{name}: not in {PINS_FILE.name}")
            continue
        file = Path(sdk, *name.split(";"), "source.properties")
        lines = file.read_text(encoding="utf-8").splitlines() if file.is_file() else []
        found = next((x.partition("=")[2].strip() for x in lines if x.partition("=")[0].strip() == "Pkg.Revision"), "none")
        print(f"{name}: Pkg.Revision {found}")
        if found != pins[name]["revision"]:
            out.append(f"{name}: revision {found} is installed, {PINS_FILE.name} has {pins[name]['revision']}")
    return out


def fetch(url, sha256, target):
    """Downloads to the file `target`. An OSError when the content is not the pinned one."""
    digest = hashlib.sha256()
    with urllib.request.urlopen(url, timeout=120) as r, open(target, "wb") as f:
        while block := r.read(1 << 20):
            digest.update(block)
            f.write(block)
    if digest.hexdigest() != sha256:
        raise OSError(f"{url} has the SHA-256 {digest.hexdigest()}, not {sha256}")


def install_emulator(pin, sdk):
    """The emulator of `pin` in place of the one in sdk/emulator. package.xml stays: avdmanager knows the package by it."""
    target = Path(sdk) / "emulator"
    with tempfile.TemporaryDirectory(dir=sdk) as tmp:
        archive = Path(tmp) / "emulator.zip"
        fetch(pin["archive"], pin["sha256"], archive)
        with zipfile.ZipFile(archive) as z:
            for info in z.infolist():
                mode = info.external_attr >> 16  # zipfile itself leaves out the permissions, and writes a link as a text file
                out = Path(z.extract(info, tmp))
                if stat.S_ISLNK(mode):
                    out.unlink()
                    out.symlink_to(z.read(info).decode())
                elif mode & 0o777 and not info.is_dir():
                    out.chmod(mode & 0o777)
        if (target / "package.xml").is_file():
            shutil.copyfile(target / "package.xml", Path(tmp) / "emulator" / "package.xml")
        shutil.rmtree(target, ignore_errors=True)
        (Path(tmp) / "emulator").rename(target)


def report(found):
    """Every problem in one annotation of the job, which GitHub shows without a login."""
    if found:
        print("::error title=Android SDK packages::" + "%0A".join(found))
    return 1 if found else 0


def main(argv):
    if not argv or argv[0] in ("-h", "--help") or (argv[0].startswith("--") and len(argv) < 2):
        print(__doc__, file=sys.stderr)
        return 2
    pins = load_pins()
    if argv[0] == "--installed":
        return report(revision_problems(argv[2:], pins, argv[1]))
    if argv[0] == "--emulator":
        try:
            install_emulator(pins["emulator"], argv[1])
        except (OSError, zipfile.BadZipFile) as e:
            return report([str(e)])
        return 0
    known, archives = {}, {}
    try:
        for name in LISTS:
            with urllib.request.urlopen(BASE + name, timeout=60) as r:
                text = r.read()
            known.update(packages(text))
            for file, found in archive_licences(text).items():
                archives.setdefault(file, set()).update(found)
    except (OSError, ET.ParseError) as e:
        print(f"android_sdk_licences: cannot read {name}: {e}", file=sys.stderr)
        return 2
    for name in argv:
        if name in known:
            print(f"{name}: revision {known[name].revision}, licence {known[name].licence}")
    licence_problems, notes = pinned_licences(argv, pins, archives)
    for name in argv:
        if "archive" in pins.get(name, {}):
            print(f"{name}: pinned {pins[name]['archive'].rpartition('/')[2]}, licence {pins[name]['licence']}")
    if notes:
        print("::notice title=Android SDK packages::" + "%0A".join(notes))
    return report(problems(argv, known) + pin_problems(argv, pins, known) + licence_problems)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
