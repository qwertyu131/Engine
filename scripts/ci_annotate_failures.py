#!/usr/bin/env python3
"""Write the failed tests of a ctest JUnit file, or the errors of a build log, as GitHub Actions error annotations.

    python scripts/ci_annotate_failures.py junit.xml
    python scripts/ci_annotate_failures.py --build-log build.log

The log of a job needs a GitHub login, its annotations do not. GitHub keeps 10 error annotations per step, so the first
annotation names every failed test and at most MAX_DETAILS more carry the decisive output lines of one test each.
Always exits 0 for a readable file: the ctest step decides about the job.
"""
import re
import sys
import xml.etree.ElementTree as ET

MAX_DETAILS = 9
MAX_CHARS = 3000
DECISIVE = re.compile(r"^\s+(values|logged): | := |error|fail|expected|actual|exception|assert|timeout|removed|not supported", re.IGNORECASE)

# A report of a sanitizer: its head, the call and the frames, without the path of the module.
SANITIZER = re.compile(r"Sanitizer: |^Intercepted call|^  (Read|Write|Previous|Location|Mutex|Thread|As if) |^ +#\d+ ")
CRASH_FRAME = re.compile(r"\[crash\]\s+#\d+")  # tests/unit/common/CrashReport.cpp
BUILD_ERROR = re.compile(r"error:|undefined reference|multiple definition|FAILED:|^Undefined symbols|referenced from:$|^ld: (?!warning)",
                         re.IGNORECASE)


def build_annotations(log):
    """The distinct error lines of a CMake, compiler and linker log in at most 10 annotations."""
    found, in_cmake_error = [], False
    for raw in log.splitlines():
        line = raw.strip()
        # The text of a CMake error is the indented lines below its first line.
        in_cmake_error = line.startswith("CMake Error") or (
            in_cmake_error and (not line or raw.startswith("  ") or line.startswith("Call Stack")))
        if line and (in_cmake_error or BUILD_ERROR.search(line)):
            found.append(line[:400])
    lines = list(dict.fromkeys(found))
    lines.sort(key=lambda line: line.startswith("FAILED:"))  # the messages first
    chunks = [""]
    for line in lines:
        if len(chunks[-1]) + len(line) > MAX_CHARS:
            chunks.append("")
        chunks[-1] += line + "\n"
    return [f"::error title=build errors::{escape(chunk.strip())}" for chunk in chunks[:10] if chunk]


def failures(root):
    """[(name, reason, output)] of the failed test cases, in file order."""
    out = []
    for case in root.iter("testcase"):
        failure = case.find("failure")
        if failure is None and case.get("status") != "fail":
            continue
        reason = failure.get("message", "") if failure is not None else ""
        out.append((case.get("name", "?"), f"{reason} {case.get('time', '?')} s".strip(), case.findtext("system-out") or ""))
    return out


def excerpt(output):
    """The decisive lines, or the end of the output when no line looks decisive; at most MAX_CHARS."""
    lines = [line.rstrip() for line in output.splitlines() if line.strip()]
    if any("Sanitizer: " in line for line in lines):
        report = [re.sub(r" \(.*BuildId.*\)$|/home/runner/work/\w+/\w+/", "", line) for line in lines if SANITIZER.search(line)]
        return "\n".join(dict.fromkeys(report))[:MAX_CHARS]  # the same report again adds nothing
    decisive, assertion = [], 0
    for line in lines:
        # An assertion of the Metal validation layer gives its reason on the next lines, up to one that is only a quote.
        assertion = 6 if "failed assertion `" in line and not line.endswith("'") else max(assertion - 1, 0)
        if assertion or DECISIVE.search(line):
            decisive.append(line)
        if line == "'":
            assertion = 0
    decisive.sort(key=lambda line: line.startswith(("[error]", "[warn]", "[info]")))  # tests of errors log a lot
    decisive += [line for line in lines if CRASH_FRAME.match(line)][:40]
    text = "\n".join(decisive or lines[-20:])
    return text if len(text) <= MAX_CHARS else text[:MAX_CHARS] + "\n[cut]"


def escape(text, is_property=False):
    text = text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
    return text.replace(":", "%3A").replace(",", "%2C") if is_property else text


def annotations(failed):
    if not failed:
        return []
    names = "\n".join(f"{name} ({reason})" for name, reason, _ in failed)
    items = [(f"{len(failed)} failed tests", names)]
    items += [(name, f"{reason}\n{excerpt(output)}") for name, reason, output in failed[:MAX_DETAILS]]
    return [f"::error title={escape(title, True)}::{escape(text)}" for title, text in items]


def main(argv):
    if len(argv) == 2 and argv[0] == "--build-log":
        with open(argv[1], encoding="utf-8", errors="replace") as f:
            print("\n".join(build_annotations(f.read())))
        return 0
    if len(argv) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        root = ET.parse(argv[0]).getroot()
    except (OSError, ET.ParseError) as e:
        print(f"::error title=ctest result::{escape(f'cannot read {argv[0]}: {e}')}")
        return 1
    for line in annotations(failures(root)):
        print(line)
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main(sys.argv[1:]))
