"""The viewer's window on X11 for run_viewer.py (plan F12 Task 10): `xdotool` finds it and makes the input (extension XTEST: real
events of the server's pointer and keyboard, not sent ones), `xprop` reads the frame counter. Stdlib only.

There is one pointer and one keyboard focus, so the display belongs to one test at a time (CI: Xvfb).
"""
from __future__ import annotations

import ctypes
import ctypes.util
import re
import subprocess

TIMEOUT_S = 10  # of one command; the X server answers in milliseconds


class ClientMessage(ctypes.Structure):  # XClientMessageEvent of <X11/Xlib.h>, as large as an XEvent
    _fields_ = [("type", ctypes.c_int), ("serial", ctypes.c_ulong), ("send_event", ctypes.c_int), ("display", ctypes.c_void_p),
                ("window", ctypes.c_ulong), ("message_type", ctypes.c_ulong), ("format", ctypes.c_int), ("data", ctypes.c_long * 5),
                ("rest", ctypes.c_long * 24)]


class X11Driver:
    marked_input = False
    KEYS = {"Enter": "Return", "Space": "space", "F": "f", "F1": "F1", "F12": "F12"}  # eng::platform::Key: keysym
    BUTTONS = {"down": ("mousedown", "1"), "up": ("mouseup", "1"), "right down": ("mousedown", "3"), "right up": ("mouseup", "3")}

    def __init__(self):
        self.ready: int | None = None  # the window that is on top and has the keyboard

    @staticmethod
    def command(*args) -> tuple[bool, str]:
        p = subprocess.run([str(a) for a in args], capture_output=True, text=True, encoding="utf-8", errors="replace",
                           timeout=TIMEOUT_S)
        return p.returncode == 0, p.stdout

    def windows(self, pid: int) -> list[int]:
        """The visible viewer windows (class eng) of process `pid`, by the property _NET_WM_PID."""
        _, out = self.command("xdotool", "search", "--all", "--onlyvisible", "--pid", pid, "--class", "^eng$")
        return [int(line) for line in out.split()]

    def frames(self, window: int) -> int:
        """The property that apps/viewer counts its frames in (HostPosix.cpp); 0 without it or without the window."""
        _, out = self.command("xprop", "-id", window, "_ENG_VIEWER_FRAMES")
        found = re.fullmatch(r"_ENG_VIEWER_FRAMES\(CARDINAL\) = (\d+)\s*", out)
        return int(found.group(1)) if found else 0

    def send(self, window: int, event: tuple, _held: int) -> bool:
        """An event of run_viewer.py. The server sends it to the window under the pointer, or to the one with the focus."""
        if self.ready != window:
            if not self.command("xdotool", "windowraise", window, "windowfocus", window)[0]:
                return False
            self.ready = window
        kind, *a = event
        if kind == "key":
            args = ("keydown" if a[1] else "keyup", self.KEYS[a[0]])
        elif kind == "char":
            args = ("type", "--delay", 0, "--", a[0])
        elif kind == "move":
            args = ("mousemove", "--window", window, *a)
        elif kind == "leave":
            args = ("mousemove", 32000, 32000)  # the last corner of the screen
        elif kind == "wheel":
            args = ("click", "--repeat", abs(a[2]), "--delay", 20, 4 if a[2] > 0 else 5)
        else:
            args = self.BUTTONS[kind]
        return self.command("xdotool", *args)[0]

    def close(self, window: int) -> bool:
        """What the close button of a window manager does: the message WM_DELETE_WINDOW. xdotool has no command for it."""
        x11 = ctypes.CDLL(ctypes.util.find_library("X11") or "libX11.so.6")
        x11.XOpenDisplay.restype = ctypes.c_void_p
        x11.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
        x11.XInternAtom.restype = ctypes.c_ulong
        x11.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_long, ctypes.POINTER(ClientMessage)]
        x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
        display = x11.XOpenDisplay(None)
        if not display:
            return False
        event = ClientMessage(type=33, window=window, message_type=x11.XInternAtom(display, b"WM_PROTOCOLS", 0), format=32)
        event.data[0] = x11.XInternAtom(display, b"WM_DELETE_WINDOW", 0)
        sent = x11.XSendEvent(display, window, 0, 0, ctypes.byref(event))
        x11.XCloseDisplay(display)  # sends it
        return bool(sent)

    def drop(self, _window: int, _path) -> bool:
        print("drop: only with --script-input on Linux (the protocol XDND has the unit test unit.platform.x11)")
        return False
