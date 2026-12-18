"""V9/V10 public navigation calls, two dedicated control owners, same private desktop."""
import ctypes
from ctypes import wintypes as w
from contextlib import contextmanager, ExitStack
import importlib.util
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import time
import traceback
from unittest.mock import patch
from bench_v10_profile import metrics,save,utc,OUT,digest,cpu
from bench_v10_pairs import stats
from private_tk_v10 import launch,check_desktop

BASE=Path(__file__).resolve().parents[1]/".work/v10/baseline/SC2EditorAcceleration-v9-win-x64"
def load(name):
    spec=importlib.util.spec_from_file_location("stock9_"+name,BASE/(name+".py"))
    module=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module

@contextmanager
def owner(desk,exe,ui,n,depth,width,module,legacy):
    proc=sp.Popen([str(exe),desk,str(n),str(depth),str(width),module],stdin=sp.DEVNULL,
                  stdout=sp.PIPE,stderr=sp.PIPE,creationflags=sp.CREATE_NO_WINDOW)
    frame=None
    try:
        boot=proc.stdout.readline()
        if not boot:raise RuntimeError("standalone control not ready",proc.poll(),proc.stderr.read())
        frame,h,count=map(int,boot.split())
        assert count==n//width*(width+depth)
        own=w.HANDLE(int(proc._handle))
        def verify():
            assert proc.poll() is None and ui.pid_of(frame)==proc.pid and ui.pid_of(h)==proc.pid
        verify()
        def navigate(i,collapse):
            path=[f"Раздел {(i*37)%(n//width)}",*[f"Уровень {j}" for j in range(1,depth)],
                  f"Объект {(i*29+1)%width}"]
            verify()
            before=cpu(own)
            start_cpu=time.process_time()
            start=time.perf_counter()
            node=ui.navigate_module(proc.pid,frame,"Offline.SC2Map",path,lambda:False)
            ms=1000*(time.perf_counter()-start)
            elapsed=1000*(time.process_time()-start_cpu)+cpu(own)-before
            end=metrics(own)
            assert node and node==ui.tree_message(h,0x110A,9)
            assert bool(ui._catalog_prop(h,"SC2AccelSelectedPathV10"))!=legacy
            assert ui.native_branch(ui.NativeTree(h),node)==tuple(path)
            if collapse:
                ui.tree_message(h,0x110B,9,0)
                parent=ui.tree_message(h,0x110A,3,node)
                while parent:
                    ui.tree_message(h,0x1102,1,parent)
                    assert not ui.tree_message(h,0x1127,parent,32)&32
                    parent=ui.tree_message(h,0x110A,3,parent)
                top=ui.tree_message(h,0x110A,0,0)
                ui.tree_message(h,0x110B,5,top)
                assert ui.tree_message(h,0x110A,5,0)==top
                assert not ui.tree_message(h,0x110A,9,0)
            return dict(ms=ms,cpu_ms=elapsed,private=end["private"],rss=end["peakRSS"],
                        handles=end["handles"],route=i)
        yield navigate
    finally:
        if frame and proc.poll() is None and ui.pid_of(frame)==proc.pid:
            ui.post(frame,0x10,0,0)
        try:
            output,err=proc.communicate(timeout=10)
        except sp.TimeoutExpired:
            proc.kill()
            output,err=proc.communicate()
    if proc.returncode or (b"baseline-ok" if legacy else b"changes-ok") not in output:
        raise RuntimeError("control lifecycle",proc.returncode,output,err)

def trial(desk,folder,settings):
    check_desktop(desk)
    args=json.loads(settings)
    import picker_windows
    with patch.dict(sys.modules,modules=load("modules")):
        v9=load("picker_windows")
    helpers=[v9,picker_windows]
    exes=[Path(".work",name).resolve(strict=True) for name in ("branch9.exe","branch10.exe")]
    info=dict(start=utc(),settings=args,owners=[digest(x) for x in exes],
              helpers=[digest(x.__file__) for x in helpers],first=[])
    rows=[]
    for cid,case in enumerate(args["cases"]):
        module,mode,n,depth,width=case.split(":")
        n,depth,width=map(int,(n,depth,width))
        with ExitStack() as stack:
            search=[None,None]
            for arm in (cid%2,1-cid%2):
                search[arm]=stack.enter_context(owner(desk,exes[arm],helpers[arm],n,depth,width,module,arm==0))
                info["first"].append(dict(case=case,arm=arm,**search[arm](0,True)))
            for pair in range(args["pairs"]):
                for slot in (0,1):
                    arm=slot^((pair+int(args["reverse"]))&1)
                    for event in range(args["events"]):
                        route=event%2 if mode=="repeat" else 1+pair*args["events"]+event
                        entry=search[arm](route,mode=="reset")
                        rows.append(dict(scenario=module+"-"+mode,n=n,width=width,pair=pair,slot=slot,
                                         arm=arm,event=event,depth=depth,op="select",**entry))
        save(folder/"data.csv",rows)
        save(folder/"summary.csv",stats(rows))
        (folder/"meta.json").write_text(json.dumps(info,indent=2),"utf8")
    info["end"]=utc()
    (folder/"meta.json").write_text(json.dumps(info,indent=2),"utf8")

if __name__=="__main__":
    if len(sys.argv)>1 and sys.argv[1]=="--child":
        folder=Path(sys.argv[3])
        try:trial(sys.argv[2],folder,sys.argv[4])
        except BaseException:
            (folder/"failure.txt").write_text(traceback.format_exc(),"utf8")
            raise
    else:
        import argparse
        parser=argparse.ArgumentParser()
        parser.add_argument("name")
        parser.add_argument("--cases",nargs="+",default=["UI:repeat:1000:1:10","UI:varied:5000:1:100",
            "Triggers:repeat:5000:6:100","Triggers:varied:20000:6:1000","UI:reset:50000:1:100"])
        parser.add_argument("--events",type=int,default=10)
        parser.add_argument("--pairs",type=int,default=21)
        parser.add_argument("--reverse",action="store_true")
        opts=parser.parse_args()
        folder=OUT/opts.name
        folder.mkdir(parents=True)
        launch(__file__,folder,json.dumps(vars(opts)),timeout=900)
