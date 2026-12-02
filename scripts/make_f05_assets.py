"""F5 settings test fixtures (plan F5 Task 2; Tasks 4 and 5 add theirs) under tests/assets/f05/.

Usage:
    python scripts/make_f05_assets.py            # (re)writes every fixture
    python scripts/make_f05_assets.py --check    # exit 1 if a committed fixture differs from what this writes

Layout:
    bad/*.ini  hostile ini input (plan F5 Review Focus 1, tests/unit/settings/test_ini.cpp). The cvars they name are
               registered by the test itself: r.Test.Int (int 0..10, default 1), r.Test.Str (string), r.Test.ReadOnly
               (bool, ReadOnly). Every file is byte-exact (.gitattributes: -text): BOM, CRLF, NUL and invalid UTF-8
               must reach the parser unchanged.
                 bom.ini                 UTF-8 BOM, then a valid [SystemSettings] line (BOM stripped)
                 crlf.ini                CRLF line ends (accepted)
                 no_final_newline.ini    last line without a newline (applied)
                 nul_byte.ini                 a NUL byte on line 2 (file rejected: Error{2} "NUL byte")
                 bad_utf8.ini            0xC3 0x28 on line 2 (file rejected: Error{2} "invalid UTF-8")
                 unterminated_section.ini  "[SystemSettings" without ']' (warning at :1; its lines are skipped)
                 key_without_equals.ini  "r.Test.Int" alone (warning at :2)
                 duplicate_keys.ini      r.Test.Int twice (last wins, warning at :3)
                 unknown_cvar.ini        r.No.Such.CVar (deferred: CVarRegistry::deferredNames lists it with file:2)
                 out_of_range.ini        r.Test.Int=999 (clamped to 10, warning at :2)
                 readonly.ini            r.Test.ReadOnly=1 (rejected, warning at :2)
                 long_line.ini           a 10 000-character line (over 4096 bytes: warning at :2, ignored)
               The 2 MiB file is not committed: test_ini.cpp writes it into a temp directory (over 1 MiB: Error{2}).
    ini/*.ini  valid ini layers for the headless / golden cases:
                 user.ini        [SystemSettings] r.Shadow.MapResolution=1024 (headless.cli.dump_cvars: --ini)
                 shadow_low.ini  [SystemSettings] sg.ShadowQuality=0 (plan F5 Task 6: sameAs the --sg ShadowQuality=0
                                 render)
Stdlib only.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "tests" / "assets" / "f05"
HEADER = b"; Written by scripts/make_f05_assets.py (plan F5 Task 2). Do not edit.\n"
LONG_LINE_CHARS = 10_000


def bad_fixtures() -> dict[str, bytes]:
    sys_ = b"[SystemSettings]\n"
    return {
        "bom.ini": b"\xef\xbb\xbf" + sys_ + b"r.Test.Int=4\n",
        "crlf.ini": b"[SystemSettings]\r\nr.Test.Int=5\r\nr.Test.Str=crlf value\r\n",
        "no_final_newline.ini": sys_ + b"r.Test.Int=6",
        "nul_byte.ini": sys_ + b"r.Test.Int=\x007\n",
        "bad_utf8.ini": sys_ + b"r.Test.Str=\xc3\x28\n",
        "unterminated_section.ini": b"[SystemSettings\nr.Test.Int=8\n",
        "key_without_equals.ini": sys_ + b"r.Test.Int\nr.Test.Str=after\n",
        "duplicate_keys.ini": sys_ + b"r.Test.Int=2\nr.Test.Int=3\n",
        "unknown_cvar.ini": sys_ + b"r.No.Such.CVar=1\nr.Test.Int=9\n",
        "out_of_range.ini": sys_ + b"r.Test.Int=999\n",
        "readonly.ini": sys_ + b"r.Test.ReadOnly=1\n",
        "long_line.ini": sys_ + b"r.Test.Str=" + b"x" * (LONG_LINE_CHARS - len(b"r.Test.Str=")) + b"\nr.Test.Int=7\n",
    }


def ini_fixtures() -> dict[str, bytes]:
    return {
        "user.ini": HEADER + b"[SystemSettings]\nr.Shadow.MapResolution=1024\n",
        "shadow_low.ini": HEADER + b"[SystemSettings]\nsg.ShadowQuality=0\n",
    }


def fixtures() -> dict[Path, bytes]:
    out = {OUT / "bad" / n: b for n, b in bad_fixtures().items()}
    out.update({OUT / "ini" / n: b for n, b in ini_fixtures().items()})
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if a committed fixture is stale or missing")
    args = ap.parse_args(argv)
    stale = []
    for path, data in fixtures().items():
        if args.check:
            if not path.is_file() or path.read_bytes() != data:
                stale.append(str(path.relative_to(REPO)))
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    if stale:
        print("make_f05_assets: stale or missing: " + ", ".join(stale), file=sys.stderr)
        return 1
    print(f"make_f05_assets: {len(fixtures())} fixtures {'up to date' if args.check else 'written'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
