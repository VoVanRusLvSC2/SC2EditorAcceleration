"""Start Galaxy Editor and run its document search in the launcher process."""

import argparse
import sys
import time
import os
from pathlib import Path
from catalog_launch import start_editor, record

from direct_open import FLAGS, command


def normal_session(started):
    # A bare launcher opens the installed Editor. Keep its normal File and
    # Modules menus and keep our session alive until this child exits.
    from project_paths import GAME
    from session13 import monitor
    executable=(GAME/"Support64/SC2Editor_x64.exe").resolve(strict=True)
    with start_editor([str(executable),"-product","SC2"]) as pid:
        record("regular-session",pid=pid)
        monitor(pid,started,record)


def main():
    from session13 import start_report,warm_install
    started=time.perf_counter()
    if __name__=="__main__":
        start_report()
        warm_install(record)
        try:
            origin=int(os.getenv("SC2_ACCEL_LAUNCH_TICKS","0"))/int(os.getenv("SC2_ACCEL_LAUNCH_HZ","0"))
            if 0<=started-origin<60:
                started=origin
        except (ValueError,ZeroDivisionError):
            pass
    record("python-entry", ticks=os.getenv("SC2_ACCEL_LAUNCH_TICKS"), hz=os.getenv("SC2_ACCEL_LAUNCH_HZ"))
    parser = argparse.ArgumentParser(exit_on_error=False)
    parser.add_argument("--module", choices=FLAGS, default="Terrain")
    parser.add_argument("--warm",action="store_true")
    parser.add_argument("map", type=Path, nargs="?")
    args = parser.parse_args()
    profile = os.environ.pop("SC2_V11_FIRST_OPEN", None) == "1"
    if not profile and len(sys.argv)==1 and os.getenv("SC2_V13_NORMAL","1")=="1":
        return normal_session(started)
    # No extra launcher window for a command-line or drag-and-drop document.
    fast = os.getenv("SC2_V12_PIPELINE", "1") != "0"
    if fast:
        os.environ.setdefault("SC2_ACCEL_INDEX","on-demand")
        os.environ.setdefault("SC2_V11_FAST_WARM","1")
    if ((profile or (fast and not args.map)) and os.getenv("SC2_V11_OVERLAP_IDENTITY", "1") == "1"
            and os.getenv("SC2_ACCEL_CATALOG") != "0"):
        from opening_identity import OpeningIdentity
        from project_paths import GAME
        with OpeningIdentity(GAME / "Support64/SC2Editor_x64.exe") as pending:
            return launch(args, profile, pending)
    return launch(args, profile)


def launch(args, profile, pending=None):
    if profile:
        from first_open import choose
        if not choose(args):
            return
    if args.warm:
        from warm_windows import warm_order
        warm_order(args.module,os.getenv("SC2_ACCEL_WARM_MODULES"))
    document = args.map
    if document is None:
        import tkinter as tk
        from tkinter import filedialog
        root = tk.Tk()
        root.withdraw()
        record("dialog-open")
        try:
            choice = filedialog.askopenfilename(
                parent=root,
                title="Открыть в SC2 Editor Acceleration",
                filetypes=[("Карты и моды StarCraft II", "*.SC2Map *.SC2Mod")],
            )
        finally:
            root.destroy()
            record("dialog-closed")
        if not choice:
            return
        document = Path(choice)

    editor = command(document, args.module)
    document = Path(editor[editor.index("-loadfile")+1])
    record("command-ready", module=args.module)

    os.environ["SC2_ACCEL_START_MODULE"]=args.module
    # Overlap the local map read with Editor verification and process creation.
    # Do not wait for the index or skip the executable identity check.
    try:
        if os.getenv("SC2_ACCEL_INDEX") != "on-demand":
            from launch_cache import prime
            prime(document,log=record)
        else:
            record("search-deferred")
            if os.getenv("SC2_V12_PIPELINE","1") != "0" and os.getenv("SC2_V12_MAP_READ","1") != "0":
                from opening_io import prepare
                prepare(document, record)
    except (OSError,ImportError,RuntimeError) as exc:
        record("archive-prime-skipped",reason=type(exc).__name__)
    prepared_at=time.perf_counter()
    session = start_editor(editor, pending) if pending else start_editor(editor)
    with session as pid:
        import win32api
        import win32process
        win32process.SetPriorityClass(
            win32api.GetCurrentProcess(), win32process.BELOW_NORMAL_PRIORITY_CLASS
        )
        if os.getenv("SC2_V13_MARKS"):
            from session13 import Observations
            observations=Observations(prepared_at,record)
        else:
            observations=None
        try:
            from opening_burst import temporary_priority
            with temporary_priority(pid,args.module) as priority:
                from model_picker import run_picker
                record("picker-imported", pid=pid)
                run_picker(pid, document, early_index=True, warm=args.module if args.warm else None,
                           priority=priority,observations=observations)
        except (OSError, ImportError) as exc:
            # One launch only. Keep the existing UI observer alive if an optional
            # dependency is missing, without controlling an existing Editor.
            record("picker-unavailable", reason=type(exc).__name__)
            import win32event
            handle = win32api.OpenProcess(0x100000, False, pid)
            try:
                win32event.WaitForSingleObject(handle, win32event.INFINITE)
            finally:
                handle.Close()


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:
        import tkinter as tk
        from tkinter import messagebox
        root = tk.Tk()
        root.withdraw()
        messagebox.showerror("SC2 Editor Acceleration", str(exc), parent=root)
        root.destroy()
        raise SystemExit(1)
    finally:
        from session_summary import finish
        finish()
