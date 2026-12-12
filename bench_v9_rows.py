"""Synthetic Tk dispatch test. No Editor, user input, focus or visible picker."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import queue
import subprocess
import sys
import tempfile
import time
import uuid


def sample(build,desktop):
    import win32api
    user=c.WinDLL("user32",use_last_error=True)
    user.GetThreadDesktop.restype=w.HANDLE
    desk=user.GetThreadDesktop(win32api.GetCurrentThreadId())
    actual=c.create_unicode_buffer(256)
    needed=w.DWORD()
    if (not desktop.startswith("SC2Bench-") or not desk or
            not user.GetUserObjectInformationW(w.HANDLE(desk),2,actual,c.sizeof(actual),c.byref(needed)) or
            actual.value!=desktop):
        raise RuntimeError("Not on the private test desktop")
    sys.path.insert(0,str(build))
    import tkinter as tk
    from tkinter import ttk
    from concurrent.futures import ThreadPoolExecutor
    import model_picker as m
    if Path(m.__file__).resolve().parent!=build:
        raise RuntimeError("Incorrect build")
    t=time.perf_counter
    root=tk.Tk()
    root.withdraw()
    from counters import snapshot
    rows=[("Model",str(i),f"Assets/Model{i}.m3","Synthetic","") for i in range(400)]
    samples=[]
    for i in range(7):
        for arm in [0,1][::(-1 if i%2 else 1)]:
            table=ttk.Treeview(root,columns=("a","b","c","d"))
            for k,row in enumerate(rows):
                table.insert("", "end",iid=str(k),values=row[:4])
            previous=rows
            sequences=[rows[:390],rows[:347],rows[:297],rows[:288],rows[:259],rows[:150],rows[2:209],rows[:260]]
            t0=t()
            for payload in sequences:
                if arm:
                    table.detach(*table.get_children())
                    if len(previous)>len(payload):
                        table.delete(*(str(j) for j in range(len(payload),len(previous))))
                    table.set_children("",*(str(j) for j in range(min(len(payload),len(previous)))))
                else:
                    table.delete(*table.get_children())
                    previous=[]
                for j,row in enumerate(payload):
                    if j<len(previous):
                        if row!=previous[j]:table.item(str(j),values=row[:4])
                    else:
                        table.insert("", "end",iid=str(j),values=row[:4])
                previous=payload
            ms=(t()-t0)*1000
            assert table.get_children()==tuple(map(str,range(len(previous))))
            assert all(table.set(str(j),"c")==row[2] for j,row in enumerate(previous))
            samples.append(("row_reuse",400,i,arm,ms,round(snapshot(os.getpid())["workingSetMiB"]*1048576),0))
            table.destroy()
    root.destroy()
    return samples


def launch(build):
    user=c.WinDLL("user32",use_last_error=True)
    user.CreateDesktopW.argtypes=[w.LPCWSTR,w.LPCWSTR,c.c_void_p,w.DWORD,w.DWORD,c.c_void_p]
    user.CreateDesktopW.restype=w.HANDLE
    user.CloseDesktop.argtypes=[w.HANDLE]
    name="SC2Bench-"+uuid.uuid4().hex
    handle=user.CreateDesktopW(name,None,None,0,0x01ff,None)
    if not handle:
        raise c.WinError(c.get_last_error())
    try:
        import win32process as wp
        import win32event
        import win32api
        info=wp.STARTUPINFO()
        info.lpDesktop="WinSta0\\"+name
        temp=Path(__file__).parent.resolve()/".work/temp"
        temp.mkdir(exist_ok=True,parents=True)
        with tempfile.TemporaryDirectory(dir=temp) as tmp:
            out=Path(tmp)/"result.json"
            cmd=[sys.executable,"-X","utf8",__file__,build,"--desktop",name,"--output",out]
            proc,thread,*_=wp.CreateProcess(sys.executable,subprocess.list2cmdline(cmd),
                None,None,False,subprocess.CREATE_NO_WINDOW,None,str(build),info)
            thread.Close()
            try:
                if win32event.WaitForSingleObject(proc,30000)!=0:
                    win32api.TerminateProcess(proc,1)
                    raise TimeoutError("Picker test timeout")
                result=json.loads(out.read_text("utf8"))
                if isinstance(result,dict):
                    raise RuntimeError(result["error"])
                return result
            finally:
                proc.Close()
    finally:
        user.CloseDesktop(handle)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build",type=Path)
    parser.add_argument("--desktop",help=argparse.SUPPRESS)
    parser.add_argument("--output",type=Path,help=argparse.SUPPRESS)
    args=parser.parse_args()
    build=args.build.resolve(strict=True)
    if args.desktop:
        try:
            values=sample(build,args.desktop)
        except Exception as exc:
            values={"error":repr(exc)}
        args.output.write_text(json.dumps(values),"utf8")
    else:
        import csv
        with args.output.open("x",encoding="utf8",newline="") as stream:
            out=csv.writer(stream)
            out.writerow(["op","n","pair","arm","ms","private","delta"])
            out.writerows(launch(build))
