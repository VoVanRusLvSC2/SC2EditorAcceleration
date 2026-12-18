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
    rows=[("Model",str(i),f"Assets/Model{i}.m3","Synthetic","") for i in range(16291)]
    result=[]
    delivered={}
    class Events(queue.SimpleQueue):
        def put(self,item):
            if item[0]=="results":
                delivered[item[1]]=t()
            super().put(item)

    with ThreadPoolExecutor(1) as finder:
        picker=m.Picker.__new__(m.Picker)
        process=win32api.OpenProcess(0x100000,False,os.getpid())
        picker.__dict__.update(root=root,private=True,warm=None,window=True,process=int(process),events=Events(),
            next_source_check=float("inf"),next_scene_check=float("inf"),diagnostic=False,
            refresh_scene=lambda:None,table=ttk.Treeview(root,columns=("a","b","c","d")),
            feedback=tk.StringVar(),query=tk.StringVar(),scope=tk.StringVar(value="Модели"),
            blocks=[(rows,m.native.SearchIndex([m.searchable(row) for row in rows]))],
            context=(None,True),scene_rows=[],signature=None,version=1,generation=0,
            asset_query="",status="",results=[],finder=finder,search_job=None)
        try:
            picker.timer=root.after(150,picker.poll)
            for i,delay in enumerate((5,45,95,125,20,110,65,35,135,80)):
                until=tk.BooleanVar()
                root.after(delay,until.set,True)
                root.wait_variable(until)
                picker.query.set("model")
                picker.search()
                expected=rows[12000+i]
                picker.query.set(expected[2])
                start=t()
                picker.search()
                timeout=root.after(3000,lambda:picker.feedback.set("timeout"))
                root.wait_variable(picker.feedback)
                end=t()
                root.after_cancel(timeout)
                if picker.results!=[expected] or picker.table.get_children()!=("0",) or str(picker.table.set("0","c"))!=expected[2]:
                    raise RuntimeError("Wrong result after superseded search")
                published=delivered[picker.generation]
                result.append(dict(delay=delay,ms=(end-start)*1000,searchMs=(published-start)*1000,
                                   queueAndTkMs=(end-published)*1000))
        finally:
            process.Close()
            root.destroy()
    return result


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
        print(json.dumps(launch(build)))
