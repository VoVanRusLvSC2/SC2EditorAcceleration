"""Opt-in manual run on a free, dedicated interactive desktop. No input automation."""
import argparse
import csv
import ctypes as c
from ctypes import wintypes as w
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import time
import uuid

import modules
from core import GAME
from counters import snapshot
from direct_open import command, FLAGS


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def editors():
    output = subprocess.check_output(
        ["tasklist", "/FI", "IMAGENAME eq SC2Editor_x64.exe", "/FO", "CSV", "/NH"],
        timeout=10, creationflags=subprocess.CREATE_NO_WINDOW,
    )
    return {int(row[1]) for row in csv.reader(output.decode("ascii", "replace").splitlines())
            if len(row) > 1 and row[0].lower() == "sc2editor_x64.exe"}


def presentation(hwnd):
    import win32api
    import win32con
    import win32gui
    monitor = win32api.MonitorFromWindow(hwnd, win32con.MONITOR_DEFAULTTONEAREST)
    device = win32api.GetMonitorInfo(monitor)["Device"]
    settings = win32api.EnumDisplaySettings(device, win32con.ENUM_CURRENT_SETTINGS)
    dpi = c.windll.user32.GetDpiForWindow(w.HWND(hwnd))
    return dict(display=device, size=[settings.PelsWidth,settings.PelsHeight],
                refreshHz=settings.DisplayFrequency, windowDpi=dpi,
                focused=win32gui.GetForegroundWindow()==hwnd,
                visible=bool(win32gui.IsWindowVisible(hwnd) and not win32gui.IsIconic(hwnd)),
                client=win32gui.GetClientRect(hwnd))


def configuration(mode, build, document, module, folder):
    args = command(document, module)
    env = os.environ.copy()
    for key in ("SC2_ACCEL_CATALOG_HOST", "SC2_ACCEL_CATALOG", "SC2_CATALOG_LOG",
                "SC2_ACCEL_LAUNCH_LOG", "SC2_ACCEL_LAUNCH_TICKS", "SC2_ACCEL_LAUNCH_HZ"):
        env.pop(key, None)
    if mode == "V0":
        return args, env
    exe = build / "SC2 Editor Acceleration.exe"
    if not exe.is_file():
        raise FileNotFoundError(exe)
    env.update(SC2_ACCEL_CATALOG="0" if mode == "off" else "1",
               SC2_ACCEL_LAUNCH_LOG=str(folder / "launch.jsonl"),
               SC2_CATALOG_LOG=str(folder / "catalog.log"))
    return [str(exe), "--module", module, str(document)], env


def run(args):
    if editors():
        raise RuntimeError("Dedicated session required. Another Editor is already running.")
    source = args.map.resolve(strict=True)
    if source.name.casefold() not in ("dangerzone.sc2map", "dustlinejunction.sc2map") or not source.is_file():
        raise ValueError("Expected the trusted DANGER ZONE or DustlineJunction fixture")
    folder = Path(__file__).parent.resolve() / ".work/visible" / uuid.uuid4().hex
    folder.mkdir(parents=True)
    print(folder, flush=True)
    copy = folder / ("Check-" + folder.name + source.suffix)
    build = args.build.resolve(strict=True)
    editor = GAME / "Support64/SC2Editor_x64.exe"
    report = dict(variant=args.variant, module=args.module, action=args.action, source=digest(source),
                  renderer="native requested, adapter not verified", editor=digest(editor),
                  buildInfo=digest(GAME/".build.info") if (GAME/".build.info").is_file() else None,
                  build={}, cache=args.cache, timing="manual confirmation includes operator delay",
                  verified=False, fps=None, pairsEligible=False)
    if args.variant != "V0":
        for name in ("SC2 Editor Acceleration.exe", "editor_start.py", "catalog_launch.py",
                     "bin/SC2EditorCatalog.dll", "bin/SC2EditorAccelerator.dll", "model_picker.py"):
            report["build"][name] = digest(build/name) if (build/name).is_file() else None

    def save():
        (folder/"result.json").write_text(json.dumps(report, indent=2, ensure_ascii=False), "utf8")

    try:
        shutil.copyfile(source, copy)
        if digest(copy) != report["source"]:
            raise ValueError("Copy mismatch")
        cmd, env = configuration(args.variant, build, copy, args.module, folder)
        report["command"] = cmd
        save()
        if editors():
            raise RuntimeError("Editor appeared during setup")
        desk = modules.thread_desk(modules.kernel.GetCurrentThreadId())
        start = time.perf_counter()
        proc = subprocess.Popen(cmd, cwd=Path(cmd[0]).parent, env=env)
        report.update(startQpc=start, launcherPid=proc.pid)
        pid = None
        while time.perf_counter() - start < 360:
            pids = {pid} if pid else editors()
            if len(pids) > 1 or (pid and pids != {pid}):
                raise RuntimeError("Ambiguous Editor or process ended")
            if pids:
                pid, = pids
                if args.variant == "V0" and pid != proc.pid:
                    raise RuntimeError("Unexpected launch PID")
                matches = [h for h,t in modules.frames(desk,pid)
                           if modules.map_caption(t)==copy.name.casefold() and t.startswith(args.module+" - [")]
                if len(matches)==1:
                    if editors() != {pid}:
                        raise RuntimeError("Unexpected editor during startup")
                    frame, = matches
                    break
                if not snapshot(pid):
                    raise RuntimeError("Editor ended before opening test document")
            time.sleep(.4)
        else:
            raise TimeoutError("Unique document caption not observed")
        # Only after matching this run's unique test document.
        info = snapshot(pid)
        if not info:
            raise RuntimeError("No process identity")
        report.update(pid=pid, created=info["created"], captionSeconds=time.perf_counter()-start,
                      presentation=presentation(frame), conditions=args.conditions)
        save()
        print("Confirm the action in the test window. Use the same start event and pauses in every trial.")
        if args.action == "startup":
            action = start
        else:
            input("Press Enter before the command: ")
            action = time.perf_counter()
        result = input("After checking the result, enter 'ok' or a failure reason: ")
        end = time.perf_counter()
        check = snapshot(pid)
        if not check or check["created"] != info["created"] or not any(
                modules.map_caption(t) == copy.name.casefold() for _, t in modules.frames(desk, pid)):
            raise RuntimeError("Document or process changed")
        created = info["created"] / 1e7 - 11644473600
        seconds = time.time() - created - (time.perf_counter() - end)
        if seconds < 0 or seconds > end-start+0.1:
            raise RuntimeError("Inconsistent creation time")
        report.update(verified=result=="ok", result=result, actionSeconds=end-action,
                      launchToConfirmation=end-start, editorToConfirmation=seconds)
        launch = folder/"launch.jsonl"
        events = [json.loads(line) for line in launch.read_text("utf8").splitlines()] if launch.exists() else []
        if events and not any(e["event"]=="editor-created" and e["pid"]==pid for e in events):
            raise RuntimeError("Launcher evidence mismatch")
        log = folder/"catalog.log"
        lines = log.read_text("utf8").splitlines() if log.exists() else []
        if args.variant=="V2":
            lines = [line for line in lines if f"pid={pid}" in line.split()]
        report["catalogEvents"] = [s for s in lines if any(m in s for m in
                                    ("extension-ready","attached-tree","attached-list","fallback","failed"))]
        report["catalogObserved"] = any("attached-" in s for s in lines)
        if args.variant == "V2":
            report["observerVerified"] = (
                any(e["event"]=="hook-registered" for e in events)
                and any("extension-ready" in s for s in lines)
                and report["catalogObserved"]
            )
        if args.variant in ("off","V0") and report["catalogObserved"]:
            raise RuntimeError("Unexpected catalog activity on control")
        if editors() != {pid} or digest(copy) != report["source"]:
            raise RuntimeError("Test copy changed or ambiguous editor")
        # An operator must still review UI state, viewport and comparable load.
        report["reviewRequired"] = True
    except Exception as exc:
        report["error"] = str(exc)
        raise
    finally:
        report["sourcePreserved"] = digest(source) == report["source"]
        save()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("variant", choices=("V0","V1","V2","off"))
    parser.add_argument("map", type=Path)
    parser.add_argument("--build", type=Path, default=Path(__file__).parent)
    parser.add_argument("--module", choices=FLAGS, default="Triggers")
    parser.add_argument("--action", required=True)
    parser.add_argument("--cache", required=True)
    parser.add_argument("--conditions", help="Quality, power, GPU, camera, background load and viewport")
    parser.add_argument("--dedicated-session", action="store_true", required=True)
    run(parser.parse_args())
