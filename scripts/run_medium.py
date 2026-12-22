#!/usr/bin/env python3
"""Runs a command as a child process with medium integrity and without implicit Vulkan layers (Windows).

usage: run_medium.py [--log <file>] [--cwd <dir>] [--temp <dir>] -- <command...>

Why (plan F6b, Q1): the Vulkan loader reports an implicit layer whose manifest file is gone through the debug messenger,
so every test that creates a Vulkan device with validation fails on a machine with such a stale registry value. The
loader's VK_IMPLICIT_LAYER_PATH variable avoids that, but the loader ignores its environment variables in an elevated
process. The child therefore gets medium integrity and an empty, fresh directory in VK_IMPLICIT_LAYER_PATH. The validation
layer is an explicit layer and stays on. Nothing on the machine changes.

--log    the child's stdout and stderr go to this file (created or overwritten); default: this process's own stdout / stderr
--cwd    the child's working directory; default: the current one
--temp   the child's TEMP and TMP (created if missing); default: unchanged

Exit code: the child's (77 = skipped and crash codes such as 0xC0000005 included), or 2 for a usage error or a command that
does not start.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import tempfile

USAGE_ERROR = 2


def parse(argv: list[str]) -> tuple[argparse.Namespace, list[str]]:
    """Options before `--`, the command after it. Exits 2 on a usage error."""
    ap = argparse.ArgumentParser(prog="run_medium.py", allow_abbrev=False,
                                 usage="run_medium.py [--log <file>] [--cwd <dir>] [--temp <dir>] -- <command...>")
    ap.add_argument("--log")
    ap.add_argument("--cwd")
    ap.add_argument("--temp")
    split = argv.index("--") if "--" in argv else len(argv)
    args = ap.parse_args(argv[:split])
    command = argv[split + 1:]
    if not command:
        ap.error("no command: write it after `--`")
    if args.cwd is not None and not os.path.isdir(args.cwd):
        ap.error(f"--cwd {args.cwd}: not a directory")
    return args, command


def child_environment(layer_dir: str, temp: str | None) -> dict[str, str]:
    env = dict(os.environ)
    env["VK_IMPLICIT_LAYER_PATH"] = layer_dir
    if temp:
        os.makedirs(temp, exist_ok=True)
        env["TEMP"] = env["TMP"] = os.path.abspath(temp)
    return env


def resolve(program: str) -> str:
    """A relative path with a directory part names a file under the caller's working directory (CreateProcess neither takes
    `/` there nor knows about --cwd); a bare name stays as it is (searched on PATH)."""
    return os.path.abspath(program) if os.path.dirname(program) else program


def exit_status(code: int) -> int:
    """sys.exit takes a signed 32-bit value: 0xC0000005 has to be passed as its negative counterpart."""
    code &= 0xFFFFFFFF
    return code - (1 << 32) if code >= 1 << 31 else code


def _elevated() -> bool:
    import ctypes
    return bool(ctypes.windll.shell32.IsUserAnAdmin())


def _run_lowered(command: list[str], cwd: str | None, env: dict[str, str], out: int, err: int) -> int:
    """CreateProcessAsUserW with a copy of this process's token, lowered to medium integrity."""
    import ctypes
    import msvcrt
    from ctypes import wintypes as w

    a = ctypes.WinDLL("advapi32", use_last_error=True)
    k = ctypes.WinDLL("kernel32", use_last_error=True)

    class StartupInfo(ctypes.Structure):
        _fields_ = [("cb", w.DWORD), ("reserved", w.LPWSTR), ("desktop", w.LPWSTR), ("title", w.LPWSTR), ("x", w.DWORD),
                    ("y", w.DWORD), ("xSize", w.DWORD), ("ySize", w.DWORD), ("xChars", w.DWORD), ("yChars", w.DWORD),
                    ("fill", w.DWORD), ("flags", w.DWORD), ("show", w.WORD), ("reserved2", w.WORD),
                    ("reserved3", w.LPVOID), ("stdin", w.HANDLE), ("stdout", w.HANDLE), ("stderr", w.HANDLE)]

    class ProcessInfo(ctypes.Structure):
        _fields_ = [("process", w.HANDLE), ("thread", w.HANDLE), ("pid", w.DWORD), ("tid", w.DWORD)]

    class Label(ctypes.Structure):
        _fields_ = [("sid", w.LPVOID), ("attributes", w.DWORD)]

    k.GetCurrentProcess.restype = w.HANDLE
    k.CloseHandle.argtypes = [w.HANDLE]
    k.LocalFree.argtypes = [w.LPVOID]
    k.LocalFree.restype = w.LPVOID
    k.WaitForSingleObject.argtypes = [w.HANDLE, w.DWORD]
    k.GetExitCodeProcess.argtypes = [w.HANDLE, ctypes.POINTER(w.DWORD)]
    a.OpenProcessToken.argtypes = [w.HANDLE, w.DWORD, ctypes.POINTER(w.HANDLE)]
    a.DuplicateTokenEx.argtypes = [w.HANDLE, w.DWORD, w.LPVOID, ctypes.c_int, ctypes.c_int, ctypes.POINTER(w.HANDLE)]
    a.ConvertStringSidToSidW.argtypes = [w.LPCWSTR, ctypes.POINTER(w.LPVOID)]
    a.SetTokenInformation.argtypes = [w.HANDLE, ctypes.c_int, w.LPVOID, w.DWORD]
    a.GetLengthSid.argtypes = [w.LPVOID]
    a.CreateProcessAsUserW.argtypes = [w.HANDLE, w.LPCWSTR, w.LPWSTR, w.LPVOID, w.LPVOID, w.BOOL, w.DWORD, w.LPVOID,
                                       w.LPCWSTR, ctypes.POINTER(StartupInfo), ctypes.POINTER(ProcessInfo)]

    def check(result: int) -> None:
        if not result:
            raise ctypes.WinError(ctypes.get_last_error())

    token_all_access, primary_token, security_impersonation = 0xF01FF, 1, 2
    token_integrity_level, group_integrity = 25, 0x20
    start_use_std_handles, create_unicode_environment = 0x100, 0x400
    token, lowered, sid = w.HANDLE(), w.HANDLE(), w.LPVOID()
    check(a.OpenProcessToken(k.GetCurrentProcess(), token_all_access, ctypes.byref(token)))
    check(a.DuplicateTokenEx(token, token_all_access, None, security_impersonation, primary_token, ctypes.byref(lowered)))
    check(a.ConvertStringSidToSidW("S-1-16-8192", ctypes.byref(sid)))  # medium mandatory level
    label = Label(sid, group_integrity)
    check(a.SetTokenInformation(lowered, token_integrity_level, ctypes.byref(label),
                                ctypes.sizeof(label) + a.GetLengthSid(sid)))
    with open(os.devnull, "rb") as nul:
        handles = [msvcrt.get_osfhandle(fd) for fd in (nul.fileno(), out, err)]
        for h in handles:
            os.set_handle_inheritable(h, True)
        si = StartupInfo()
        si.cb = ctypes.sizeof(StartupInfo)
        si.flags = start_use_std_handles
        si.stdin, si.stdout, si.stderr = handles
        pi = ProcessInfo()
        line = ctypes.create_unicode_buffer(subprocess.list2cmdline(command))
        block = ctypes.create_unicode_buffer("".join(f"{n}={v}\0" for n, v in sorted(env.items())) + "\0")
        check(a.CreateProcessAsUserW(lowered, None, line, None, None, True, create_unicode_environment, block, cwd,
                                     ctypes.byref(si), ctypes.byref(pi)))
    k.WaitForSingleObject(pi.process, 0xFFFFFFFF)
    code = w.DWORD()
    check(k.GetExitCodeProcess(pi.process, ctypes.byref(code)))
    for h in (pi.process, pi.thread, lowered, token):
        k.CloseHandle(h)
    k.LocalFree(sid)
    return code.value


def run(command: list[str], cwd: str | None, env: dict[str, str], out: int, err: int) -> int:
    if _elevated():
        return _run_lowered(command, cwd, env, out, err)
    # Already medium integrity: the loader honours the environment.
    return subprocess.call(command, cwd=cwd, env=env, stdin=subprocess.DEVNULL, stdout=out, stderr=err)


def main(argv: list[str]) -> int:
    args, command = parse(argv)
    if sys.platform != "win32":
        print("run_medium.py: Windows only", file=sys.stderr)
        return USAGE_ERROR
    sys.stdout.flush()
    sys.stderr.flush()
    with tempfile.TemporaryDirectory(prefix="no_implicit_layers_") as layers:
        env = child_environment(layers, args.temp)
        log = None
        try:
            if args.log:
                log = open(args.log, "wb")
            out = log.fileno() if log else sys.stdout.fileno()
            err = log.fileno() if log else sys.stderr.fileno()
            return exit_status(run([resolve(command[0]), *command[1:]], args.cwd, env, out, err))
        except OSError as e:
            print(f"run_medium.py: {command[0]}: {e}", file=sys.stderr)
            return USAGE_ERROR
        finally:
            if log:
                log.close()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
