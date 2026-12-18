"""One foreground trial on a private map copy in a new, directly launched process."""
import ctypes as c
from ctypes import wintypes as wt
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
import win32api
import win32event
import win32gui as gui

from acceleration17 import settings,DLL
from bench_visible import desktop_name,digest,editors,presentation
import catalog_launch
from direct_open import command
import counters
import modules as win
from load16 import Background
from priority17 import first_use,SCENARIOS
from live16 import counts,responsive
import picker_windows as ui


class Input(c.Structure):
    _fields_=[("size",wt.UINT),("last",wt.DWORD)]


def last_input():
    state=Input()
    state.size=c.sizeof(state)
    if not win.user.GetLastInputInfo(c.byref(state)):
        raise RuntimeError("last input unknown")
    return state.last


def screen_check(h):
    before=presentation(h)
    if not before["focused"] or not before["visible"] or not win.active_frame(h):
        raise RuntimeError("foreground lost")
    if c.windll.dwmapi.DwmFlush()!=0:raise RuntimeError("composition unavailable")
    if presentation(h)!=before:raise RuntimeError("display changed")
    return before


def trial(folder,path,variant,scenario):
    if scenario not in SCENARIOS or editors():raise ValueError("occupied or invalid desktop")
    desk=win.thread_desk(win.kernel.GetCurrentThreadId())
    if desktop_name(desk)!="Default":raise RuntimeError("not primary")
    folder.mkdir(parents=True)
    data=dict(variant=variant,desktop="primary",map=path.name,digest=digest(path),
              modules=["Data" if scenario in ("Actors","Models") else scenario],
              cache="empty V17 / OS unmanaged",scenario=scenario,actions=False,
              valid=False,complete=False,instrumented=False,samples=[],load=[])
    copy=folder/"Seed.SC2Map"
    shutil.copyfile(path,copy)
    cmd=command(copy,"Text")
    data["editor"]=digest(Path(cmd[0]))
    if data["editor"]!=catalog_launch.SUPPORTED or digest(copy)!=data["digest"]:
        raise ValueError("unverified image or map")
    bg=Background()
    initial=last_input()
    def save():
        data["load"]=bg.samples
        (folder/"run.json").write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding="utf8")
    def check():
        if last_input()!=initial:
            raise RuntimeError("user input detected; automatic commands cancelled")
        if win32event.WaitForSingleObject(handle,0)!=win32event.WAIT_TIMEOUT:
            raise RuntimeError("Editor exited")
    def record(label,elapsed,evidence,kind,**extra):
        check()
        data["samples"].append(dict(name=label,seconds=round(elapsed,5),evidence=evidence,check=kind,
                                    process=counters.snapshot(pid),**extra))
        bg.checkpoint()
        save()
    def measure():
        nonlocal handle
        handle=win32api.OpenProcess(0x100000,False,pid)
        bg.attach(pid)
        frames=lambda:win.frames(desk,pid,menu_only=False)
        def ready():
            for h,t in frames():
                if t.startswith("Text - ") and win.map_caption(t)=="seed.sc2map" and responsive(h,t):
                    if counts(h)[0] and gui.GetForegroundWindow()==h:return h
        try:
            while time.perf_counter()-start<180:
                check()
                base=ready()
                if base:break
                time.sleep(.1)
            else:raise TimeoutError("no focused Text on Seed.SC2Map")
            data["presentation"]=screen_check(base)
            record("Text",time.perf_counter()-start,counts(base),"stable-controls")
            def active():
                check()
                top=gui.GetForegroundWindow()
                if top and ui.pid_of(top)!=pid:raise RuntimeError("Editor lost focus")
            first_use(pid,frames,base,scenario,record,folder,False,active,screen_check)
            data["endToEnd"]=time.perf_counter()-start
            check()
            if variant!="original":
                events=(folder/"events.csv").read_text(encoding="utf8") if (folder/"events.csv").is_file() else ""
                data["activated"]=activation(scenario,events)
            # No keystrokes or global input. After intervention leave this test
            # process open. Never dismiss save prompts or terminate a process.
            for _ in range(3):
                if win32event.WaitForSingleObject(handle,300)!=win32event.WAIT_TIMEOUT:break
                check()
                current=gui.GetForegroundWindow()
                if (not current or ui.pid_of(current)!=pid or
                        not ui.caption(current).startswith(("Text - ","Data - ","UI - ","Triggers - "))):
                    break
                check()
                if not win.post(current,0x10,0,0):break
                deadline=time.monotonic()+12
                while gui.IsWindow(current) and time.monotonic()<deadline:
                    if last_input()!=initial:raise RuntimeError("user intervention")
                    time.sleep(.1)
                if gui.IsWindow(current):break
            if win32event.WaitForSingleObject(handle,10000)!=win32event.WAIT_OBJECT_0:
                raise RuntimeError("Editor still open")
            data["complete"]=digest(copy)==data["digest"]==digest(path)
            data["valid"]=data["complete"] and bg.valid and data.get("activated",True)
        finally:handle.Close()
    handle=None
    try:
        if os.getenv("SC2_V17_DATA_AUDIT")=="1":raise ValueError("audit enabled")
        bg.before()
        if bg.failure or not bg.samples or bg.samples[0]>25:raise RuntimeError("CPU")
        if last_input()!=initial:raise RuntimeError("user intervention")
        start=time.perf_counter()
        if variant=="original":
            proc=subprocess.Popen(cmd,cwd=Path(cmd[0]).parent)
            pid=proc.pid
            measure()
        else:
            if not variant.startswith("v17+"):raise ValueError("unsupported candidate")
            os.environ.update(settings(variant.split("+")[1:]),SC2_V13_MARKS=str(folder/"events.csv"),
                              SC2_CATALOG_LOG=str(folder/"native.log"))
            catalog_launch.LIBRARY=DLL
            data["library"]=digest(DLL)
            with catalog_launch.start_editor(cmd,controls17=True) as pid:
                measure()
    except Exception as exc:
        data["error"]=str(exc)
        raise
    finally:save()
    return int(not data["valid"])


def activation(scenario,events):
    if "scene-failure" in events or "visible17-mismatch" in events:return False
    if scenario=="UI":return "layout17-built," in events and "scene-eager," not in events
    if scenario=="Triggers":return "trigger17-built," in events and "scene-eager," not in events
    return "grid16-attached,1025,1" in events


if __name__=="__main__":
    sys.exit(trial(Path(sys.argv[1]),Path(sys.argv[2]),*sys.argv[3:]))
