#!/usr/bin/env python3
"""The snapshot of a public API (plan F7 Task 9, spec K-D): include/engine/**/*.h against docs/facade-api.txt, or the headers of
another library against a snapshot of its own (plan F17 Task 9):

  facade_api.py --check --headers engine/audio/include --snapshot docs/audio-api.txt

usage: facade_api.py --check | --update [--initial] [--root <dir>] [--headers <dir> --snapshot <file>]

--check     exit 1 when the headers and the snapshot differ (the differing lines are printed)
--update    writes the snapshot. Exit 1, and nothing is written, unless the Version.h of the headers names a version that allows
            the change: MAJOR higher when a line was removed, changed or moved, MINOR higher when lines were only added,
            any higher version when no line differs. Before 1.0.0 MINOR is enough for every change
--initial   with --update: writes the first snapshot; exit 1 when there is one
--root      the repository (default: the one of this script)
--headers   the include directory, below the root; it holds engine/ and one Version.h (default: include)
--snapshot  the snapshot of these headers, below the root (default: docs/facade-api.txt). Both options or none
Exit code: 0 ok, 1 as above or a header this parser cannot read, 2 usage.

The snapshot: `version <x.y.z>`, then per header `[engine/<file>]` and one line per declaration, `<scope>: <declaration>`,
in the order of the file. Every enumerator is a line of its own (a new one is an addition; a host must handle unknown
enumerators). Not in it, because a host cannot depend on it: comments, white space, the bodies of inline functions,
`private:` parts, `#pragma once` and the ENG_VERSION_* (ENG_<library>_VERSION_*) macros (the first line has the version).

It reads the subset of C++ that the public headers use, not all of C++; what it cannot follow is an error, never skipped.
"""
from __future__ import annotations

import argparse
import difflib
import re
import sys
from pathlib import Path

TOKEN = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|(?<![0-9A-Za-z_])\'(?:\\.|[^\'\\\n])+\'', re.S)
TYPE_HEAD = re.compile(r"^(?:template <.*> ?)?(?:typedef )?(enum(?: class| struct)?|class|struct|union)\b([^(=]*)$")
OPEN, CLOSE = "([{", ")]}"


class ParseError(Exception):
    pass


def fold(text: str) -> str:
    """One space for any white space, none after an opening or before a closing bracket or a separator."""
    text = re.sub(r"\s+", " ", text).strip()
    text = re.sub(r"([(\[]) ", r"\1", text)
    return re.sub(r" ([)\],;])", r"\1", text)


def matching(text: str, start: int) -> int:
    """The index of the bracket that closes text[start]."""
    depth = 0
    for i in range(start, len(text)):
        depth += (text[i] in OPEN) - (text[i] in CLOSE)
        if depth == 0:
            return i
    raise ParseError(f"no closing bracket for: {fold(text[start:start + 60])}")


def top_level(text: str, char: str) -> list[int]:
    """The positions of `char` outside every bracket."""
    out, depth = [], 0
    for i, c in enumerate(text):
        if c == char and depth == 0:
            out.append(i)
        depth += (c in OPEN) - (c in CLOSE)
    return out


def is_function(head: str) -> bool:
    """`head` {: true when the braces are a function body and not an initializer."""
    calls = top_level(head, "(")
    if not calls or re.search(r"\boperator\s*$", head[:calls[0]]) and len(calls) < 2:
        return False
    before = re.sub(r"\boperator\s*\S+\s*$", "", head[:calls[0]])
    return "=" not in re.sub(r"^\s*template <[^{;]*?>\s", "", before)


def without_initializers(head: str) -> str:
    """A constructor's head without its member initializer list."""
    end = matching(head, top_level(head, "(")[0])
    for i in top_level(head, ":"):
        if i > end and head[i - 1] != ":" and head[i + 1:i + 2] != ":":
            return head[:i]
    return head


def declarations(source: str) -> list[str]:
    strings: list[str] = []

    def keep(m: re.Match) -> str:
        if m.group().startswith(("//", "/*")):
            return " "
        strings.append(m.group())
        return f"\x01{len(strings) - 1}\x02"

    text = TOKEN.sub(keep, re.sub(r"\\\r?\n", " ", source))
    lines: list[str] = []
    scopes: list[tuple[str, bool]] = [("", True)] # name, public so far

    def emit(declaration: str) -> None:
        if not all(public for _, public in scopes):
            return
        declaration = fold(declaration)
        scope = "::".join(name for name, _ in scopes if name)
        lines.append(f"{scope}: {declaration}" if scope else declaration)

    i, buf = 0, ""
    while i < len(text):
        c = text[i]
        if c == "#" and not buf.strip():
            end = text.find("\n", i)
            end = len(text) if end < 0 else end
            directive = fold(text[i:end])
            if directive != "#pragma once" and not re.match(r"#define ENG_([A-Z]+_)?VERSION_(MAJOR|MINOR|PATCH) \d+$", directive):
                lines.append(directive)
            i = end
        elif c in "([":
            end = matching(text, i)
            buf += text[i:end + 1]
            i = end + 1
        elif c == ";":
            if buf.strip():
                emit(buf + ";")
            buf = ""
            i += 1
        elif c == ":" and buf.strip() in ("public", "protected", "private"):
            scopes[-1] = (scopes[-1][0], buf.strip() != "private")
            buf = ""
            i += 1
        elif c == "}":
            if len(scopes) == 1 or buf.strip():
                raise ParseError(f"unexpected }} after: {fold(buf) or 'the last declaration'}")
            scopes.pop()
            i += 1
        elif c == "{":
            head = fold(buf)
            if m := re.match(r"(?:inline )?namespace ?([\w:]*)$", head):
                scopes.append((m.group(1), True))
                buf = ""
                i += 1
            elif m := TYPE_HEAD.match(head):
                kind, name = m.group(1), re.split(r" ?: ?(?!:)", m.group(2).strip().replace(" final", ""))[0]
                emit(head)
                buf = ""
                i += 1
                if kind.startswith("enum"):
                    end = matching(text, i - 1)
                    scopes.append((name, True))
                    start = i
                    for comma in [i + p for p in top_level(text[i:end], ",")] + [end]:
                        if text[start:comma].strip():
                            emit(text[start:comma])
                        start = comma + 1
                    scopes.pop()
                    i = end + 1
                else:
                    scopes.append((name, kind != "class"))
            else:
                end = matching(text, i)
                if is_function(buf):
                    emit(without_initializers(buf).rstrip() + ";")
                    buf = ""
                else:
                    buf += text[i:end + 1]
                i = end + 1
        else:
            buf += c
            i += 1
    if len(scopes) > 1 or buf.strip():
        raise ParseError(f"the file ends inside: {fold(buf) or scopes[-1][0]}")
    return [re.sub("\x01(\\d+)\x02", lambda m: strings[int(m.group(1))], line) for line in lines]


def read_version(include: Path) -> str:
    files = sorted(include.rglob("Version.h"))
    if len(files) != 1:
        raise ParseError(f"{include} must hold one Version.h, not {len(files)}")
    text = files[0].read_text(encoding="utf-8")
    parts = [re.findall(rf"^\s*#\s*define ENG_(?:[A-Z]+_)?VERSION_{p} (\d+)\s*$", text, re.M) for p in ("MAJOR", "MINOR", "PATCH")]
    if any(len(p) != 1 for p in parts):
        raise ParseError("Version.h: ENG_VERSION_MAJOR / MINOR / PATCH must each be one number")
    return ".".join(p[0] for p in parts)


def headers_snapshot(include: Path) -> list[str]:
    lines = [f"version {read_version(include)}"]
    for h in sorted((include / "engine").rglob("*.h"), key=lambda f: f.relative_to(include).as_posix()):
        name = h.relative_to(include).as_posix()
        try:
            lines += [f"[{name}]", *declarations(h.read_text(encoding="utf-8"))]
        except ParseError as e:
            raise ParseError(f"{name}: {e}") from None
    return lines


def number(line: str) -> tuple[int, ...]:
    m = re.fullmatch(r"version (\d+)\.(\d+)\.(\d+)", line)
    if not m:
        raise ParseError(f"the first line of the snapshot is not `version <x.y.z>`: {line}")
    return tuple(int(g) for g in m.groups())


def only_added(old: list[str], new: list[str]) -> bool:
    rest = iter(new)
    return all(line in rest for line in old)


def refusal(old: list[str], new: list[str]) -> str | None:
    """Why the version of `new` does not allow its lines, None when it does."""
    was, now = number(old[0]), number(new[0])
    if now < was:
        return f"{new[0]} is lower than the snapshot's {old[0]}"
    if old[1:] == new[1:]:
        return None
    if not only_added(old[1:], new[1:]) and was[0] > 0:
        return None if now[0] > was[0] else f"a line was removed, changed or moved: raise MAJOR (snapshot {old[0]})"
    return None if now[:2] > was[:2] else f"lines were {'changed' if was[0] == 0 else 'added'}: raise MINOR (snapshot {old[0]})"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="facade_api.py", allow_abbrev=False)
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--update", action="store_true")
    ap.add_argument("--initial", action="store_true")
    ap.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    ap.add_argument("--headers", default="include")
    ap.add_argument("--snapshot", default="docs/facade-api.txt")
    args = ap.parse_args(argv)
    if args.initial and not args.update:
        ap.error("--initial needs --update")
    if (args.headers == ap.get_default("headers")) != (args.snapshot == ap.get_default("snapshot")):
        ap.error("--headers and --snapshot belong together")

    def fail(message: str) -> int:
        print(f"facade_api.py: {message}", file=sys.stderr)
        return 1

    snapshot = args.root / args.snapshot
    try:
        new = headers_snapshot(args.root / args.headers)
        if args.initial:
            if snapshot.exists():
                return fail(f"{snapshot} exists: use --update without --initial")
        else:
            if not snapshot.is_file():
                return fail(f"{snapshot} does not exist: write the first one with --update --initial")
            old = snapshot.read_text(encoding="utf-8").splitlines()
            if old == new:
                print(f"facade_api.py: up to date ({new[0]}, {len(new)} lines)")
                return 0
            for line in difflib.unified_diff(old, new, args.snapshot, f"{args.headers}/engine", lineterm="", n=0):
                print(re.sub(r"^([+-])(?![+-]{2} )", r"\1 ", line).encode("ascii", "backslashreplace").decode("ascii"))
            if args.check:
                return fail("the public headers differ from the snapshot: set their Version.h and the changelog, "
                            "then run --update")
            if why := refusal(old or [""], new):
                return fail(why)
    except (ParseError, OSError, UnicodeDecodeError) as e:
        return fail(str(e))
    snapshot.write_bytes(("\n".join(new) + "\n").encode("utf-8"))
    print(f"facade_api.py: wrote {snapshot} ({new[0]}, {len(new)} lines)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
