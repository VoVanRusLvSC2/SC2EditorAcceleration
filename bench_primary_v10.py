"""One supervised launch on the primary or an isolated Windows desktop, no simulated keyboard/mouse input."""

import argparse
import ctypes as c
import json
import shutil
import subprocess
import threading
import time
import uuid
from collections import Counter
from ctypes import wintypes as w
from datetime import datetime, timezone
from pathlib import Path

import win32api as api
import win32event as events
import win32evtlog as evt
import win32gui as gui
import win32job as jobs
import win32process as process

import modules as win
from bench_visible import configuration, desktop_name, digest, editors, version
from catalog_launch import GAME, SUPPORTED
from counters import snapshot
from launch_evidence import catalog_records, classify

ROOT = Path(__file__).resolve().parent
LAB = ROOT / ".work" / "primary-pair-v10"
ORDER = ("stock", "V10", "V10")
MODULES = ("Text", "UI", "Triggers", "Data") * 6 + ("Text",)
input_desktop = win.api("OpenInputDesktop", w.HANDLE, w.DWORD, w.BOOL, w.DWORD)
EXE = GAME / "Support64/SC2Editor_x64.exe"
hung = win.api("IsHungAppWindow", w.BOOL, w.HWND)


def check(ok, why):
    if not ok:
        raise RuntimeError(why)


def system_ok(seconds):
    span = int((seconds + 1) * 1000)
    query = f"*[System[TimeCreated[timediff(@SystemTime) <= {span}] and (EventID=4101 or EventID=41 or (Level<=2 and (Provider[@Name='Display'] or Provider[@Name='nvlddmkm'] or Provider[@Name='amdkmdag'] or Provider[@Name='igfx'])))]]"
    q = evt.EvtQuery("System", evt.EvtQueryChannelPath | evt.EvtQueryReverseDirection, query)
    check(not evt.EvtNext(q, 1, 0), "Display or power event detected")


def prepare_job():
    job = jobs.CreateJobObject(None, "V10_" + uuid.uuid4().hex)
    info = jobs.QueryInformationJobObject(job, jobs.JobObjectExtendedLimitInformation)
    info["BasicLimitInformation"]["LimitFlags"] |= jobs.JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    jobs.SetInformationJobObject(job, jobs.JobObjectExtendedLimitInformation, info)
    return job


class ProcessInfo(c.Structure):
    _fields_ = [
        ("size", w.DWORD),
        ("use", w.DWORD),
        ("pid", w.DWORD),
        ("heap", c.c_size_t),
        ("mod", w.DWORD),
        ("threads", w.DWORD),
        ("parent", w.DWORD),
        ("priority", w.LONG),
        ("flags", w.DWORD),
        ("image", w.WCHAR * 260),
    ]


def other_work(owned=None):
    """Sample process names only. Do not retain unrelated PIDs, arguments or paths."""
    k = c.WinDLL("kernel32", use_last_error=True)
    k.CreateToolhelp32Snapshot.restype = w.HANDLE
    snap = k.CreateToolhelp32Snapshot(2, 0)
    check(snap != w.HANDLE(-1).value, "Cannot check concurrent work")
    item = ProcessInfo()
    item.size = c.sizeof(item)
    flags = set()
    try:
        ok = k.Process32FirstW(w.HANDLE(snap), c.byref(item))
        while ok:
            exe = item.image.casefold()
            if exe in {
                "sc2_x64.exe",
                "starcraft ii.exe",
                "sc2.exe",
                "sc2gamehost.exe",
                "sc2switcher_x64.exe",
            }:
                flags.add("game")
            if exe == "sc2editor_x64.exe" and item.pid != owned:
                flags.add("otherEditor")
            ok = k.Process32NextW(w.HANDLE(snap), c.byref(item))
        check(c.get_last_error() == 18, "Incomplete process snapshot")
    finally:
        k.CloseHandle(w.HANDLE(snap))
    return sorted(flags)


def preflight():
    check(not editors(), "Another editor is running")
    check(not other_work(), "Game or editor already running")
    check(digest(EXE) == SUPPORTED, "Editor build differs")
    system_ok(600)


def interactive(expected="Default"):
    desk = win.thread_desk(win.kernel.GetCurrentThreadId())
    current = input_desktop(0, False, 1)
    check(current, "Input desktop unavailable")
    try:
        check(
            desktop_name(desk) == expected and desktop_name(current).casefold() == "default",
            "Requires unlocked primary desktop",
        )
    finally:
        win.close_desk(current)
    return desk


def command_id(hwnd, groups, names):
    bar = win.get_menu(hwnd)
    for i in range(win.count(bar)):
        if win.caption(bar, i).casefold() not in groups:
            continue
        menu = win.submenu(bar, i)
        for j in range(win.count(menu)):
            if (
                win.caption(menu, j).casefold() in names
                and not win.submenu(menu, j)
                and not win.flags(menu, j, 0x400) & 3
            ):
                return win.command(menu, j)


def verified_window_class(hwnd, pid):
    """The editor can destroy a tooltip between enumeration and GetClassName."""
    current = w.DWORD()
    try:
        cls = gui.GetClassName(hwnd)
    except gui.error as exc:
        if exc.winerror == 1400 and not gui.IsWindow(hwnd):
            return None
        raise
    if not win.get_pid(hwnd, c.byref(current)) or current.value != pid:
        return None
    return cls


def previous(index, name):
    if index == 1:
        return
    data = json.loads((LAB / str(index - 1) / "result.json").read_text("utf8"))
    check(
        data["clean"] and (data["variant"], data["map"]) == (ORDER[index - 2], name),
        "Missing control",
    )
    pause = min(time.time() - data["endUnix"], time.monotonic() - data["endClock"])
    check(pause >= 600, f"Cooling down, wait {601 - int(pause)} s")
    system_ok(pause)


def responsive(h, title):
    reply = c.c_size_t()
    if not win.send_timeout(h, 0, 0, 0, 2, 50, c.byref(reply)):
        return False
    return gui.GetWindowText(h) == title and gui.IsWindowVisible(h) and not gui.IsIconic(h)


def target_window(frames, doc, module):
    # EnumDesktopWindows yields Z order. Ignore floating Messages and unrelated apps.
    for h, title in frames:
        if win.map_caption(title) != doc or not win.get_menu(h) or gui.IsIconic(h):
            continue
        if not title.startswith(module + " - ["):
            return None
        return h, title
    return None


def lines(path):
    if not path.exists():
        return []
    return path.read_text("utf8").splitlines()


def run(index, fixtures, build, name):
    mode = ORDER[index - 1]
    src = fixtures / (name + ".SC2Map")
    hashes = {name: digest(src)}
    original = desk = interactive()
    desktop = "Default" if index < 3 else "SC2Bench-" + uuid.uuid4().hex
    previous(index, name)
    preflight()
    if index > 1:
        control = json.loads((LAB / str(index - 1) / "result.json").read_text("utf8"))
        check(control["harnessSHA"] == digest(Path(__file__)), "Measurement code changed")
        check(control["mapSHA"] == hashes[name], "Map hash changed")
        if index == 3:
            check(
                control["catalogSHA"] == digest(build / "bin/SC2EditorCatalog.dll")
                and control["launcherSHA"] == digest(build / "SC2 Editor Acceleration.exe")
                and control["helperSHA"] == digest(build / "bin/SC2EditorAccelerator.dll"),
                "V10 changed",
            )
    d = LAB / str(index)
    d.mkdir(parents=True, exist_ok=False)
    doc = d / ("Test" + uuid.uuid4().hex + ".SC2Map")
    shutil.copyfile(src, doc)
    check(digest(doc) == hashes[name], "Copy mismatch")
    cmd, env = configuration(mode, build, doc, "Text", d)
    for k in list(env):
        if k.startswith(("DXVK_", "VK_", "SC2_NATIVE_")):
            del env[k]
    if mode == "V10":
        check(version(Path(cmd[0])) == "10.0.0.0", "Not V10")
        env["SC2_ACCEL_CACHE"] = str(d / "cache")
    job = prepare_job()
    r = dict(
        harnessSHA=digest(Path(__file__)),
        sequence=index,
        desktop="Default" if index < 3 else "Private",
        editor=version(EXE),
        editorSHA=digest(EXE),
        variant=mode,
        map=name,
        mapSHA=hashes[name],
        steps=[],
        clean=False,
        busy=[],
        overlap=[],
    )
    if mode == "V10":
        r.update(
            launcherSHA=digest(Path(cmd[0])),
            catalogSHA=digest(build / "bin/SC2EditorCatalog.dll"),
            helperSHA=digest(build / "bin/SC2EditorAccelerator.dll"),
        )

    def save():
        (d / "temp.json").write_text(json.dumps(r, indent=2), "utf8")
        (d / "temp.json").replace(d / "result.json")

    def elapsed():
        return time.perf_counter() - start

    def launched():
        return [json.loads(s) for s in lines(d / "launch.jsonl") if s.endswith("}")]

    def handles_ok():
        return events.WaitForSingleObject(handle, 0) == events.WAIT_TIMEOUT

    def owner(h):
        check(
            handles_ok() and process.GetWindowThreadProcessId(h)[1] == pid, "Lost window ownership"
        )

    def library():
        paths = [
            Path(process.GetModuleFileNameEx(handle, m)) for m in process.EnumProcessModules(handle)
        ]
        found = [
            p
            for p in paths
            if p.name.lower()
            in ("sc2editorcatalog.dll", "sc2editoraccelerator.dll", "sc2nativebridge.dll")
        ]
        if mode == "V10":
            return len(found) == 1 and found[0].samefile(build / "bin/SC2EditorCatalog.dll")
        return not found

    nextcheck = 0
    busy = {}

    def poll():
        nonlocal nextcheck
        check(elapsed() < 156, "Run deadline")
        check(handles_ok(), "Unexpected editor exit")
        if elapsed() >= nextcheck:
            system_ok(elapsed())
            interactive(desktop)
            others = other_work(pid)
            if others:
                r["overlap"].append(dict(at=elapsed(), work=others))
            nextcheck = elapsed() + 0.8
        visible = []
        pending = set()
        for h, title in win.frames(desk, pid, False):
            cls = verified_window_class(h, pid)
            if cls is None:
                continue
            visible.append((h, title))
            check(not title.startswith(("Terrain - ", "Cutscenes - ")), "Unexpected module")
            if cls == "#32770" and title.casefold() in (
                "error",
                "ошибка",
                "starcraft ii error",
                "starcraft ii editor error",
            ):
                details = []

                def read_text(child, _):
                    if verified_window_class(child, pid) == "Static":
                        details.append(gui.GetWindowText(child).casefold())
                    return True

                gui.EnumChildWindows(h, read_text, None)
                code = (
                    "Graphics unavailable"
                    if any("graphics device" in text for text in details)
                    else "Editor error dialog"
                )
                raise RuntimeError(code)
            if win.map_caption(title):
                check(win.map_caption(title) == doc.name.casefold(), "Unexpected document")
            if hung(h):
                pending.add(h)
                if h not in busy:
                    busy[h] = dict(at=elapsed(), document=bool(win.map_caption(title)))
                    r["busy"].append(busy[h])
                # Confirm a sustained stall independently of a transient busy startup window.
                reply = c.c_size_t()
                if win.send_timeout(h, 0, 0, 0, 1, 100, c.byref(reply)):
                    pending.remove(h)
                else:
                    check(
                        elapsed() - busy[h]["at"] < 5, "Sustained Windows hang, no WM_NULL response"
                    )
        for h in list(busy):
            if h not in pending:
                busy.pop(h)["cleared"] = elapsed()
        return visible

    def ready(name, origin, repeat=False):
        # A first response and a second one on the same document are required.
        # Foreground ownership is diagnostic only. Never force input focus.
        candidate = None
        while elapsed() - origin < (6 if repeat else 70):
            frames = poll()
            if frames:
                r.setdefault("firstWindow", elapsed())
                r["desktopVerified"] = True
            match = target_window(frames, doc.name.casefold(), name)
            if match:
                h, title = match
                if candidate is None or candidate[0] != h:
                    candidate = (h, elapsed())
                if responsive(h, title):
                    stop = elapsed()
                    row = dict(
                        module=name,
                        at=stop,
                        seconds=stop - origin,
                        caption=candidate[1] - origin,
                        foreground=gui.GetForegroundWindow() == h,
                        active=bool(win.active_frame(h)),
                    )
                    r["steps"].append(row)
                    save()
                    print(mode, name, round(row["seconds"], 4), flush=True)
                    settle = stop + (1 if origin == 0 else (0.25 if repeat else 0.45))
                    while elapsed() < settle + 6:
                        time.sleep(0.025)
                        visible = poll()
                        if elapsed() >= settle and (h, title) in visible and responsive(h, title):
                            row.update(
                                confirmedAt=elapsed(), activeAtCheck=bool(win.active_frame(h))
                            )
                            if len(r["steps"]) <= 4:
                                current = snapshot(pid)
                                check(
                                    current and current["created"] == state["created"],
                                    "Changed editor",
                                )
                                row.update(
                                    cpu=current["cpuSeconds"], peakMiB=current["peakWorkingSetMiB"]
                                )
                            return h
                    raise RuntimeError("Module response not confirmed")
            else:
                candidate = None
            time.sleep(0.003 if origin else 0.012)
        if repeat:
            r["switchIncomplete"] = name
            return None
        raise TimeoutError("Module readiness timeout")

    def navigate(h, target):
        owner(h)
        start_frames = poll()
        check(not target_window(start_frames, doc.name.casefold(), target), "Target already on top")
        item = command_id(h, {"module", "modules", "модуль", "модули"}, {target.casefold()})
        check(item is not None, "Module menu unavailable: " + target)
        owner(h)
        check(
            win.map_caption(gui.GetWindowText(h)) == doc.name.casefold(), "Unexpected source window"
        )
        origin = elapsed()
        check(win.post(h, 0x111, item, 0), "Module command failed")
        return ready(target, origin, any(step["module"] == target for step in r["steps"]))

    parent = handle = None
    si = process.STARTUPINFO()
    si.lpDesktop = "WinSta0\\" + desktop
    watchdog = threading.Timer(175, lambda: jobs.TerminateJobObject(job, 124))
    watchdog.daemon = True
    r["startUTC"] = datetime.now(timezone.utc).isoformat()
    save()
    watchdog.start()
    start = time.perf_counter()
    try:
        if index == 3:
            create = win.api(
                "CreateDesktopW",
                w.HANDLE,
                w.LPCWSTR,
                w.LPCWSTR,
                c.c_void_p,
                w.DWORD,
                w.DWORD,
                c.c_void_p,
            )
            desk = create(desktop, None, None, 0, 0x10000000, None)
            check(desk and win.set_desk(desk), "Private desktop unavailable")
        interactive(desktop)
        check(not other_work(), "Desktop became busy before launch")
        parent, thread, launcher, _ = process.CreateProcess(
            cmd[0],
            subprocess.list2cmdline(cmd),
            None,
            None,
            False,
            subprocess.CREATE_NO_WINDOW | process.CREATE_SUSPENDED,
            env,
            str(Path(cmd[0]).parent),
            si,
        )
        try:
            try:
                jobs.AssignProcessToJobObject(job, parent)
            except Exception:
                process.TerminateProcess(parent, 1)
                raise
            process.ResumeThread(thread)
        finally:
            thread.Close()
        if mode == "stock":
            pid = launcher
            handle = parent
        else:
            while elapsed() < 15:
                created = [ev["pid"] for ev in launched() if ev["event"] == "editor-created"]
                if created:
                    (pid,) = created
                    break
                time.sleep(0.02)
            else:
                raise TimeoutError("No editor creation event")
            handle = api.OpenProcess(0x100000 | 0x0400 | 0x0010, False, pid)
        check(jobs.IsProcessInJob(handle, job), "Wrong job")
        check(Path(process.GetModuleFileNameEx(handle, 0)).samefile(EXE), "Wrong image")
        state = snapshot(pid)
        check(state, "No process identity")
        r["identityVerified"] = True
        r["desktopVerified"] = False
        r["editorCreated"] = state["created"] / 1e7 - 11644473600 - time.time() + elapsed()
        save()
        h = ready("Text", 0)
        check(editors() == {pid}, "Editor count changed")
        r["expectedDLLs"] = library()
        check(r["expectedDLLs"], "Editor extension mismatch")
        for target in MODULES[1:]:
            next_frame = navigate(h, target)
            if next_frame is None:
                break
            h = next_frame
        end = time.perf_counter()
        stats = snapshot(pid)
        check(stats["created"] == state["created"] and library(), "Editor identity changed")
        r.update(cpu=stats["cpuSeconds"], peakMiB=stats["peakWorkingSetMiB"])
        log = lines(d / "catalog.log")
        launch = launched()
        r["catalog"] = dict(Counter(ev[3] for ev in catalog_records(log, pid)))
        r["evidence"] = {
            m: classify(mode, m, pid, launch, log, start, end, r["editorSHA"], SUPPORTED)
            for m in sorted(set(MODULES))
        }
        save()
        owner(h)
        check(
            any(frame == h and win.map_caption(t) == doc.name.casefold() for frame, t in poll()),
            "Document changed",
        )
        leave = command_id(h, {"file", "файл"}, {"exit", "exit editor", "выход"})
        if leave is not None:
            check(win.post(h, 0x111, leave, 0), "Exit command failed")
        else:
            check(win.post(h, 0x10, 0, 0), "Close request failed")
        # On some builds closing one module leaves the other windows open.
        until = elapsed() + 12
        closed = {h}
        while events.WaitForSingleObject(handle, 800) != 0 and elapsed() < until:
            for frame, title in win.frames(desk, pid, False):
                if frame not in closed and win.map_caption(title) == doc.name.casefold():
                    owner(frame)
                    closed.add(frame)
                    check(win.post(frame, 0x10, 0, 0), "Module close failed")
                    break
        check(not handles_ok(), "Close timeout")
        check(process.GetExitCodeProcess(handle) == 0, "Unexpected exit status")
        r["normalExit"] = True
    except BaseException as e:
        r["error"] = str(e)[:250]
        raise
    finally:
        watchdog.cancel()
        job.Close()
        if desk and desk != original:
            win.set_desk(original)
            win.close_desk(desk)
        if handle:
            events.WaitForSingleObject(handle, 1800)
            if handle is not parent:
                handle.Close()
        if parent:
            parent.Close()
        r.update(
            duration=elapsed(),
            endUnix=time.time(),
            endClock=time.monotonic(),
            originalsOK=all(digest(fixtures / (k + ".SC2Map")) == v for k, v in hashes.items()),
            copyOK=digest(doc) == hashes[name],
        )
        save()
        system_ok(elapsed())
        r["clean"] = bool(
            r.get("normalExit") and r["originalsOK"] and r["copyOK"] and r["duration"] < 180
        )
        save()
        print({k: v for k, v in r.items() if k not in ("steps", "evidence")}, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("index", type=int, choices=(1, 2, 3))
    parser.add_argument("fixtures", type=Path)
    parser.add_argument(
        "--map", choices=("DustlineJunction", "DangerZone"), default="DustlineJunction"
    )
    parser.add_argument("--build", type=Path, default=ROOT)
    desktops = parser.add_mutually_exclusive_group(required=True)
    desktops.add_argument("--primary-desktop", action="store_true")
    desktops.add_argument("--private-desktop", action="store_true")
    opt = parser.parse_args()
    if opt.private_desktop != (opt.index == 3):
        parser.error("Use --primary-desktop for 1 and 2, --private-desktop for 3")
    run(opt.index, opt.fixtures.resolve(strict=True), opt.build.resolve(strict=True), opt.map)
