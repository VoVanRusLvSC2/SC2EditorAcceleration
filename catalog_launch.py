"""Load the catalog UI extension only for the Editor started by this launcher."""
import ctypes as c
from ctypes import wintypes as w
from contextlib import contextmanager
import hashlib
import os
from pathlib import Path
import subprocess

from core import GAME

LIBRARY = Path(__file__).with_name("bin") / "SC2EditorCatalog.dll"
# Native control IDs and population order were verified on 5.0.17.98745.
SUPPORTED = "c31f1ac714f237a0190179f5dbb49298c8e2dbcbda30008297a316b1b18394c4"


def compatible(executable):
    if os.getenv("SC2_ACCEL_CATALOG") == "0" or not LIBRARY.is_file():
        return False
    try:
        if not executable.samefile(GAME / "Support64/SC2Editor_x64.exe"):
            return False
        with executable.open("rb") as stream:
            return hashlib.file_digest(stream, "sha256").hexdigest() == SUPPORTED
    except OSError:
        return False


@contextmanager
def start_editor(command):
    import win32process

    exe = Path(command[0])
    extension = None
    if compatible(exe):
        try:
            dll = c.WinDLL(str(LIBRARY))
            callback = dll.EditorCatalogMessage
            extension = dll
        except (OSError, AttributeError):
            pass
    if extension is None:
        process = subprocess.Popen(command, cwd=exe.parent)
        yield process.pid
        return

    # Only the main UI thread returned by this CreateProcess call is eligible.
    user = c.WinDLL("user32", use_last_error=True)
    user.SetWindowsHookExW.argtypes = [c.c_int, c.c_void_p, w.HMODULE, w.DWORD]
    user.SetWindowsHookExW.restype = w.HANDLE
    user.UnhookWindowsHookEx.argtypes = [w.HANDLE]
    env = dict(os.environ, SC2_ACCEL_CATALOG_HOST=str(exe))
    process, thread, pid, tid = win32process.CreateProcess(
        str(exe), subprocess.list2cmdline(command), None, None, False, 0,
        env, str(exe.parent), win32process.STARTUPINFO()
    )
    hook = None
    try:
        if tid:
            hook = user.SetWindowsHookExW(4, callback, extension._handle, tid)
        yield pid
    finally:
        if hook:
            user.UnhookWindowsHookEx(hook)
        thread.Close()
        process.Close()
