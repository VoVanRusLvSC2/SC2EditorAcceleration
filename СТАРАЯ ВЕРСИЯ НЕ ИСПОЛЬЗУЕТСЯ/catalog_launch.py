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
import threading

from project_paths import GAME

LIBRARY = Path(__file__).with_name("bin") / "SC2EditorCatalog.dll"
# Native control IDs and population order were verified on 5.0.17.98745.
SUPPORTED = "c31f1ac714f237a0190179f5dbb49298c8e2dbcbda30008297a316b1b18394c4"


_log_lock = threading.Lock()


def record(event, **fields):
    destination = os.getenv("SC2_ACCEL_LAUNCH_LOG")
    if destination:
        at = time.perf_counter()
        try:
            line = json.dumps(dict(event=event, qpc=at, **fields))
            with _log_lock, open(destination, "a", encoding="utf8") as log:
                print(line, file=log)
        except OSError:
            pass


def compatibility(executable, pending=None):
    if os.getenv("SC2_ACCEL_CATALOG") == "0":
        return "disabled"
    if not LIBRARY.is_file():
        return "missing-library"
    try:
        if not executable.samefile(GAME / "Support64/SC2Editor_x64.exe"):
            return "wrong-editor"
        digest = pending.get(executable) if pending else None
        if digest is None:
            record("hash-begin")
            with executable.open("rb") as stream:
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
            record("hash-end")
        else:
            record("hash-overlapped")
        record("editor-identity", sha256=digest)
        return "compatible" if digest == SUPPORTED else "unsupported-version"
    except OSError:
        return "identity-unavailable"


def compatible(executable):
    return compatibility(executable) == "compatible"


def control_defaults(env):
    # The first full Editor pairs did not justify enabling either speculative cache.
    env.setdefault("SC2_V16_TREE", "0")
    env.setdefault("SC2_V16_CELLS", "0")
    for option in ("TREE_FORWARD", "TREE_ACTIVE", "TREE_READ", "TREE_COUNT",
                   "WAIT_ROWS", "NATIVE_PATH", "QUERY_WIDE"):
        env.setdefault("SC2_V11_" + option, "1")
    # Preserve explicit legacy experiments.
    flat = env.get("SC2_V12_FLAT", "1") != "0" and not any(
        "SC2_V11_TREE_" + key in env for key in ("SHAPE", "TEXT", "BATCH"))
    policy = "6" if env.get("SC2_V131_EARLY")=="0" else "7"
    if env.get("SC2_V13_DENSE")=="0":
        policy="5"
    env.setdefault("SC2_V11_TREE_SHAPE", policy if flat else "1")
    env.setdefault("SC2_V11_TREE_TEXT", "1" if flat else "3")
    env.setdefault("SC2_V11_TREE_BATCH", "1" if flat else "0")


@contextmanager
def start_editor(command, pending=None, on_hook=None, *, controls17=False, index17=None):
    import win32process

    exe = Path(command[0])
    extension = None
    localized = os.getenv("SC2_V11_DISPATCH", "1") == "1"
    reason = compatibility(exe, pending)
    record("compatibility", reason=reason)
    if reason == "compatible":
        try:
            preview = localized and (controls17 or os.getenv("SC2_V14_ASSETS", "1") != "0")
            library = LIBRARY
            dll = c.WinDLL(str(library))
            if preview:
                callback = dll.EditorLayoutTest
                record("asset-index14" if os.getenv("SC2_SCENE15")=="0" else "asset-scene15")
            else:
                callback = dll.EditorCatalogCreated if localized else dll.EditorCatalogMessage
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
    env.pop("SC2_ASSET_INDEX", None)
    if localized:
        # Child-only defaults. Leave control groups and redraw policy independently reversible.
        control_defaults(env)
        if controls17:
            if index17 is not None:
                env['SC2_ASSET_INDEX'] = str(index17)
        elif preview and os.getenv("SC2_V14_DISK", "1") != "0" and env.get("LOCALAPPDATA"):
            folder = Path(env["LOCALAPPDATA"]) / "SC2EditorAcceleration"
            try:
                folder.mkdir(parents=True, exist_ok=True)
                env["SC2_ASSET_INDEX"] = str(folder / "assets-98745-v14.dat")
            except OSError:
                record("asset-disk-unavailable")
        record("catalog-policy", mode="created", batch=env["SC2_V11_TREE_BATCH"])
    else:
        record("catalog-policy", mode="legacy")
    process, thread, pid, tid = win32process.CreateProcess(
        str(exe), subprocess.list2cmdline(command), None, None, False, 0,
        env, str(exe.parent), win32process.STARTUPINFO()
    )
    record("editor-created", pid=pid, tid=tid)
    hook = None
    commands = None
    try:
        if tid:
            # A new GUI thread may still be starting. Only retry error 87
            # once on the very same live thread. Never launch another Editor.
            import win32event
            for attempt in (1,2):
                try:
                    hook = user.SetWindowsHookExW(5 if localized else 4,callback,extension._handle,tid)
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
        if hook and preview and (os.getenv("SC2_V16_COMMANDS", "1") != "0" or
                                 os.getenv("SC2_V16_GRID", "1") != "0"):
            try:
                commands = user.SetWindowsHookExW(3, extension.EditorCommands16, extension._handle, tid)
                record("command-hook", active=bool(commands))
            except (OSError, AttributeError) as exc:
                record("command-hook-unavailable", reason=type(exc).__name__)
        if hook and on_hook is not None:
            on_hook("hook-registered", pid=pid, tid=tid)
        yield pid
    finally:
        if commands:
            user.UnhookWindowsHookEx(commands)
        if hook:
            user.UnhookWindowsHookEx(hook)
        record("observer-ended", pid=pid)
        thread.Close()
        process.Close()
