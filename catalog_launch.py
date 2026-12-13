"""Load the catalog UI extension only for the Editor started by this launcher."""
import ctypes as c
from ctypes import wintypes as w
from contextlib import contextmanager
import hashlib
import json
import time
import os
from pathlib import Path
import subprocess

from project_paths import GAME

LIBRARY = Path(__file__).with_name("bin") / "SC2EditorCatalog.dll"
# Native control IDs and population order were verified on 5.0.17.98745.
SUPPORTED = "c31f1ac714f237a0190179f5dbb49298c8e2dbcbda30008297a316b1b18394c4"


def record(event, **fields):
    destination = os.getenv("SC2_ACCEL_LAUNCH_LOG")
    if destination:
        try:
            with open(destination, "a", encoding="utf8") as log:
                print(json.dumps(dict(event=event, qpc=time.perf_counter(), **fields)), file=log)
        except OSError:
            pass


def compatibility(executable):
    if os.getenv("SC2_ACCEL_CATALOG") == "0":
        return "disabled"
    if not LIBRARY.is_file():
        return "missing-library"
    try:
        if not executable.samefile(GAME / "Support64/SC2Editor_x64.exe"):
            return "wrong-editor"
        with executable.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        record("editor-identity", sha256=digest)
        return "compatible" if digest == SUPPORTED else "unsupported-version"
    except OSError:
        return "identity-unavailable"


def compatible(executable):
    return compatibility(executable) == "compatible"


@contextmanager
def start_editor(command):
    import win32process

    exe = Path(command[0])
    extension = None
    reason = compatibility(exe)
    record("compatibility", reason=reason)
    if reason == "compatible":
        try:
            dll = c.WinDLL(str(LIBRARY))
            callback = dll.EditorCatalogMessage
            extension = dll
        except (OSError, AttributeError) as exc:
            record("library-error", reason=type(exc).__name__)
    if extension is None:
        process = subprocess.Popen(command, cwd=exe.parent)
        record("editor-created", pid=process.pid, hook=False)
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
    record("editor-created", pid=pid, tid=tid)
    hook = None
    try:
        if tid:
            # A new GUI thread may still be starting. Only retry error 87
            # once on the very same live thread. Never launch another Editor.
            import win32event
            for attempt in (1,2):
                try:
                    hook = user.SetWindowsHookExW(4,callback,extension._handle,tid)
                except OSError as exc:
                    code=exc.winerror
                else:
                    code=0 if hook else c.get_last_error()
                if hook or code!=87 or attempt==2:
                    record("hook-registered" if hook else "hook-error",code=code,attempt=attempt,pid=pid,tid=tid)
                    break
                record("catalog-wait",code=code,pid=pid,tid=tid)
                try:
                    user.WaitForInputIdle.argtypes=[w.HANDLE,w.DWORD]
                    user.WaitForInputIdle.restype=w.DWORD
                    status=user.WaitForInputIdle(int(process),250)
                    record("catalog-idle",status=status,pid=pid,tid=tid)
                    if status not in (0,win32event.WAIT_TIMEOUT) or \
                            win32event.WaitForSingleObject(thread,0)!=win32event.WAIT_TIMEOUT:
                        record("hook-error",code=code,attempt=attempt)
                        break
                except (OSError,ValueError):
                    record("hook-error",code=code,attempt=attempt)
                    break
        else:
            record("missing-editor-thread")
        yield pid
    finally:
        if hook:
            user.UnhookWindowsHookEx(hook)
        record("observer-ended", pid=pid)
        thread.Close()
        process.Close()
