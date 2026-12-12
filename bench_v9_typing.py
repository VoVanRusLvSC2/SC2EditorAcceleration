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
            for term in ("model","model1","model12","model120","model1200","absent","model120","model2","model12001","model1200","model12001"):
                if picker.results:
                    picker.table.selection_set("0")
                    picker.table.focus("0")
                picker.query.set(term)
                start=t()
                picker.search()
                assert not picker.results and not picker.table.selection()
                timeout=root.after(3000,lambda:picker.feedback.set("timeout"))
                root.wait_variable(picker.feedback)
                end=t()
                root.after_cancel(timeout)
                expected=[row for row in rows if term in m.searchable(row)][:400]
                assert picker.results==expected
                assert picker.table.get_children()==tuple(map(str,range(len(expected))))
                for i,row in enumerate(expected):assert picker.table.set(str(i),"c")==row[2]
                result.append((end-start)*1000)
            for i in range(3):
                picker.query.set("model")
                picker.search()
            picker.query.set("model12001.m3")
            picker.search()
            timeout=root.after(3000,lambda:picker.feedback.set("timeout"))
            root.wait_variable(picker.feedback)
            root.after_cancel(timeout)
            assert picker.results==[rows[12001]]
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
        import csv
        with args.output.open("x",encoding="utf8",newline="") as stream:
            out=csv.writer(stream)
            out.writerow(["op","n","pair","arm","ms","private","delta"])
            for i in range(7):
                for arm in [0,1][::(-1 if i%2 else 1)]:
                    elapsed=launch((build,Path(__file__).resolve().parent)[arm])
                    out.writerow(["typing_tk",16291,i,arm,sum(elapsed),0,0])
                    stream.flush()
                    print(i,arm,round(sum(elapsed),2),flush=True)
