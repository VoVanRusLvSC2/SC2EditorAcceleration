"""Compare opening the same module directly and via Triggers on private desktops."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import json
import shutil
import subprocess
import tempfile
import time
import uuid
from pathlib import Path
import win32api
import win32event
import win32job
import win32process
from direct_open import command
from modules import api, close_desk, frames, modules

create = api("CreateDesktopW",w.HANDLE,w.LPCWSTR,w.LPCWSTR,c.c_void_p,w.DWORD,w.DWORD,c.c_void_p)
ping = api("SendMessageTimeoutW",c.c_size_t,w.HWND,w.UINT,w.WPARAM,w.LPARAM,w.UINT,w.UINT,c.POINTER(c.c_size_t))


def wait_frame(desk,pid,module,mapname,process):
    until=time.monotonic()+90
    while time.monotonic()<until:
        if win32event.WaitForSingleObject(process,70)==0:
            raise RuntimeError("Тестовый редактор завершился до открытия карты")
        for hwnd,title in frames(desk,pid,menu_only=False):
            if (title.startswith(module+" - ") and mapname.casefold() in title.casefold()
                    and ping(hwnd,0,0,0,2,200,c.byref(c.c_size_t()))):
                return
    raise RuntimeError(f"За 90 секунд не подтверждено окно {module} с выбранной картой")


def trial(document, target, direct):
    initial = target if direct else "Triggers"
    identity = "{"+str(uuid.uuid4()).upper()+"}"
    name = "SC2Native-"+identity
    desk = create(name,None,None,0,0x10000000,None)
    if not desk:
        raise c.WinError(c.get_last_error())
    job = win32job.CreateJobObject(None,"SC2AccelBench-"+identity)
    process = thread = None
    try:
        limits = win32job.QueryInformationJobObject(job,win32job.JobObjectExtendedLimitInformation)
        limits["BasicLimitInformation"]["LimitFlags"] |= win32job.JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        win32job.SetInformationJobObject(job,win32job.JobObjectExtendedLimitInformation,limits)
        si = win32process.STARTUPINFO()
        si.lpDesktop = "WinSta0\\"+name
        args = command(document,initial)
        start = time.perf_counter()
        process,thread,pid,_ = win32process.CreateProcess(args[0],subprocess.list2cmdline(args),None,None,
            False,0x4|subprocess.BELOW_NORMAL_PRIORITY_CLASS,None,str(Path(args[0]).parent),si)
        try:
            win32job.AssignProcessToJobObject(job,process)
        except Exception:
            win32process.TerminateProcess(process,1)
            raise
        win32process.ResumeThread(thread)
        wait_frame(desk,pid,initial,document.name,process)
        initial_sec=time.perf_counter()-start
        if not direct:
            modules(None,{"pid":pid,"instanceId":identity},target)
            wait_frame(desk,pid,target,document.name,process)
        return dict(firstModule=initial,initialReadySeconds=initial_sec,
                    targetReadySeconds=time.perf_counter()-start)
    finally:
        job.Close()
        if process:
            win32event.WaitForSingleObject(process,5000)
            process.Close()
        if thread:
            thread.Close()
        close_desk(desk)


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("map",type=Path)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--module",default="Cutscenes")
    args=parser.parse_args()
    # Avoid a single-instance handoff to an existing interactive editor.
    import csv,io
    def existing():
        result=subprocess.check_output(["tasklist","/fi","imagename eq SC2Editor_x64.exe","/fo","csv","/nh"],
                                      creationflags=subprocess.CREATE_NO_WINDOW)
        return any(row and row[0].lower()=="sc2editor_x64.exe" for row in csv.reader(io.StringIO(result.decode("mbcs","replace"))))
    with tempfile.TemporaryDirectory() as temp:
        document=Path(temp)/"AccelWindowProbe.SC2Map"
        shutil.copyfile(args.map,document)
        report={"map":args.map.name,"target":args.module,"runs":[]}
        for direct in (True,False,False,True):
            if existing():
                raise RuntimeError("Для этого изолированного теста требуется отсутствие других экземпляров Editor")
            try:
                entry=trial(document,args.module,direct)
            except Exception as exc:
                entry={"direct":direct,"error":str(exc)}
            report["runs"].append(entry);print(entry,flush=True)
            args.out.write_text(json.dumps(report,indent=2,ensure_ascii=False),encoding="utf8")
            if "error" in entry:
                break
