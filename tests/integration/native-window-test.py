"""Opt-in Windows desktop smoke check; requires an interactive desktop, not the dummy driver."""

import ctypes
from ctypes import wintypes
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import time

if sys.platform != "win32":
    sys.exit("Native desktop smoke check requires Windows.")

user32 = ctypes.WinDLL("user32", use_last_error=True)
callback_type = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
user32.EnumWindows.argtypes = [callback_type, wintypes.LPARAM]
user32.EnumWindows.restype = wintypes.BOOL
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user32.GetWindowThreadProcessId.restype = wintypes.DWORD
user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.GetWindowTextW.restype = ctypes.c_int
user32.IsWindowVisible.argtypes = [wintypes.HWND]
user32.IsWindowVisible.restype = wintypes.BOOL
user32.GetClientRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
user32.GetClientRect.restype = wintypes.BOOL
user32.SetWindowPos.argtypes = [wintypes.HWND, wintypes.HWND, ctypes.c_int, ctypes.c_int,
                              ctypes.c_int, ctypes.c_int, wintypes.UINT]
user32.SetWindowPos.restype = wintypes.BOOL
user32.ShowWindow.argtypes = [wintypes.HWND, ctypes.c_int]
user32.ShowWindow.restype = wintypes.BOOL
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.PostMessageW.restype = wintypes.BOOL
user32.SetForegroundWindow.argtypes = [wintypes.HWND]
user32.SetForegroundWindow.restype = wintypes.BOOL
user32.GetForegroundWindow.argtypes = []
user32.GetForegroundWindow.restype = wintypes.HWND


def post_key(handle, key, down):
    # Zero scancode marks a virtual keyboard event (the SDL accessibility-keyboard path).
    # Hardware-shaped WM_KEY messages alone are ignored while SDL's raw keyboard is enabled.
    flags = 1 | (0 if down else 0xC0000000)
    require(user32.PostMessageW(handle, 0x100 if down else 0x101, key, flags),
            "keyboard message could not be posted")


def wait_title(handle, text):
    deadline = time.monotonic() + 3
    title = ctypes.create_unicode_buffer(1024)
    while time.monotonic() < deadline:
        user32.GetWindowTextW(handle, title, len(title))
        if text in title.value:
            return
        time.sleep(0.05)
    raise RuntimeError("title did not show " + text + ": " + title.value)


def find_window(process_id):
    matches = []

    @callback_type
    def visit(handle, _):
        pid = wintypes.DWORD()
        user32.GetWindowThreadProcessId(handle, ctypes.byref(pid))
        title = ctypes.create_unicode_buffer(256)
        user32.GetWindowTextW(handle, title, len(title))
        if pid.value == process_id and title.value.startswith("FPS Starter -"):
            matches.append(handle)
        return True

    user32.EnumWindows(visit, 0)
    return matches[0] if matches else None


def require(condition, description):
    if not condition:
        raise RuntimeError(description)


def check(executable):
    environment = os.environ.copy()
    environment.pop("SDL_VIDEODRIVER", None)
    with tempfile.TemporaryDirectory() as directory:
        log = pathlib.Path(directory) / "native-smoke.log"
        process = subprocess.Popen(
            [str(executable), "--log-file", str(log)],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=environment,
        )
        try:
            deadline = time.monotonic() + 10
            handle = None
            while time.monotonic() < deadline and process.poll() is None:
                handle = find_window(process.pid)
                if handle and user32.IsWindowVisible(handle):
                    break
                time.sleep(0.05)
            require(handle and user32.IsWindowVisible(handle), "no visible SDL native window")
            time.sleep(2)
            require(process.poll() is None, "default launch closed before user quit")
            title = ctypes.create_unicode_buffer(1024)
            user32.GetWindowTextW(handle, title, len(title))
            require("frame=" in title.value and "fps=" in title.value and "move=" in title.value,
                    "live timing/input diagnostics not visible in title")
            user32.SetForegroundWindow(handle)
            time.sleep(0.2)
            require(user32.GetForegroundWindow() == handle,
                    "desktop denied focus to the test window; run from an interactive foreground terminal")
            post_key(handle, 32, True)  # Space: start the starter-game session.
            post_key(handle, 32, False)
            wait_title(handle, "Playing")
            wait_title(handle, "grounded=1")
            post_key(handle, ord("W"), True)
            wait_title(handle, "move=0,1")
            time.sleep(0.4)
            user32.GetWindowTextW(handle, title, len(title))
            camera = re.search(r"camera=([-0-9.]+),([-0-9.]+)", title.value)
            require(camera and float(camera.group(2)) < 2.8,
                    "W action did not move the physical player from spawn Z=3")
            time.sleep(1)
            post_key(handle, ord("W"), False)
            wait_title(handle, "move=0,0")
            user32.GetWindowTextW(handle, title, len(title))
            feet = re.search(r"feet=([-0-9.]+),([-0-9.]+),([-0-9.]+)", title.value)
            require(feet and -3.3 < float(feet.group(3)) < -2.7,
                    "player did not stop against the authored arena-cover collision")
            collision_z = float(feet.group(3))
            wait_title(handle, "grounded=1")
            post_key(handle, 32, True)  # Space: physical jump
            wait_title(handle, "grounded=0")
            user32.GetWindowTextW(handle, title, len(title))
            feet = re.search(r"feet=([-0-9.]+),([-0-9.]+),([-0-9.]+)", title.value)
            require(feet and float(feet.group(2)) > 0.2, "native Space did not raise the player")
            jump_y = float(feet.group(2))
            # A second press while in air is rejected; keeping it held must not bounce on landing.
            post_key(handle, 32, False)
            post_key(handle, 32, True)
            time.sleep(2)
            wait_title(handle, "grounded=1")
            user32.GetWindowTextW(handle, title, len(title))
            feet = re.search(r"feet=([-0-9.]+),([-0-9.]+),([-0-9.]+)", title.value)
            require(feet and abs(float(feet.group(2))) < 0.1, "held jump did not settle on the floor")
            post_key(handle, 32, False)
            post_key(handle, ord("F"), True)
            post_key(handle, ord("F"), False)
            wait_title(handle, "camera=0.0,3.0")
            post_key(handle, 9, True)  # Tab
            post_key(handle, 9, False)
            wait_title(handle, "capture=on")
            post_key(handle, 27, True)  # Escape
            post_key(handle, 27, False)
            wait_title(handle, "capture=off")
            post_key(handle, 9, True)
            post_key(handle, 9, False)
            wait_title(handle, "capture=on")
            before = wintypes.RECT()
            require(user32.GetClientRect(handle, ctypes.byref(before)), "client bounds unavailable")
            require(user32.SetWindowPos(handle, None, 0, 0, 900, 560, 0x16), "resize failed")
            time.sleep(0.2)
            after = wintypes.RECT()
            require(user32.GetClientRect(handle, ctypes.byref(after)), "resized bounds unavailable")
            require((before.right, before.bottom) != (after.right, after.bottom), "size unchanged")
            user32.ShowWindow(handle, 6)  # SW_MINIMIZE
            time.sleep(0.2)
            user32.ShowWindow(handle, 9)  # SW_RESTORE
            time.sleep(0.2)
            wait_title(handle, "move=0,0")
            wait_title(handle, "capture=off")
            post_key(handle, ord("P"), True)
            post_key(handle, ord("P"), False)
            wait_title(handle, "Paused")
            wait_title(handle, "capture=off")
            post_key(handle, ord("P"), True)
            post_key(handle, ord("P"), False)
            wait_title(handle, "Playing")
            wait_title(handle, "capture=on")
            post_key(handle, ord("Q"), True)
            post_key(handle, ord("Q"), False)
            wait_title(handle, "Start |")
            wait_title(handle, "capture=off")
            post_key(handle, ord("W"), False)
            require(process.poll() is None, "minimize/restore terminated the application")
            require(user32.PostMessageW(handle, 0x10, 0, 0), "close request failed")  # WM_CLOSE
            stdout, stderr = process.communicate(timeout=10)
            require(process.returncode == 0, stderr)
            for event in ["window-created", "window-resized", "window-minimized",
                          "window-restored", "quit-requested"]:
                require("event=" + event in stdout, "missing native event: " + event)
            require("status=success" in log.read_text(encoding="utf-8"), "shutdown not flushed")
            require("event=capture-enabled" in stdout and "event=capture-disabled" in stdout,
                    "native capture state changes were not logged")
            print(f"Native desktop passed: physical W collision at Z={collision_z}, Space jump "
                  f"sample Y={jump_y}, airborne/held-jump rejection, F reset, Tab/Esc capture, "
                  "focus reset, resize, minimize/restore, close.")
        except Exception:
            if handle and process.poll() is None:
                user32.PostMessageW(handle, 0x10, 0, 0)
                try:
                    stdout, stderr = process.communicate(timeout=2)
                    print(stdout, stderr, file=sys.stderr)
                except subprocess.TimeoutExpired:
                    pass
            raise
        finally:
            if process.poll() is None:
                process.kill()
                process.communicate()


if __name__ == "__main__":
    check(pathlib.Path(sys.argv[1]).resolve())
