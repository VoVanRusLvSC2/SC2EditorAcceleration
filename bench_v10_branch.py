"""Two-process control navigation. The only possible target is this harness's own child."""
import argparse
import ctypes
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import time
import traceback
from types import SimpleNamespace
from bench_v10_profile import metrics,save,utc,OUT,digest,cpu as host_cpu
from bench_v10_pairs import stats
from private_tk_v10 import launch,check_desktop

def trial(desk,args,n,depth,width,module,mode):
    import picker_windows as ui
    exe=Path(".work/branch32.exe").resolve(strict=True)
    env=os.environ.copy()
    p=sp.Popen([str(exe),desk,str(n),str(depth),str(width),module],env=env,
               stdin=sp.DEVNULL,stdout=sp.PIPE,stderr=sp.PIPE,creationflags=sp.CREATE_NO_WINDOW)
    data=[]
    frame=None
    started=time.perf_counter()
    try:
        boot=p.stdout.readline()
        if not boot:raise RuntimeError("standalone owner failed",p.poll(),p.stderr.read())
        frame,h,count=map(int,boot.split())
        assert ui.pid_of(frame)==p.pid and ui.pid_of(h)==p.pid and p.poll() is None
        assert count==n//width*(width+depth)
        own=w.HANDLE(int(p._handle))
        def verify():
            assert p.poll() is None and ui.pid_of(frame)==p.pid and ui.pid_of(h)==p.pid
        def path_for(i):
            return [f"Раздел {(i*37)%(n//width)}",*[f"Уровень {j}" for j in range(1,depth)],
                    f"Объект {(i*29+1)%width}"]
        arm=0
        record={}
        if args.phases or args.ensure:
            send=ui.tree_message
            def measured(hwnd,msg,*values,**keywords):
                if hwnd!=h or msg!=0x110B or not values or values[0]!=9 or not values[1]:
                    return send(hwnd,msg,*values,**keywords)
                assert ui.pid_of(h)==p.pid and p.poll() is None
                record["before"]=time.perf_counter()
                if args.ensure and arm==1:
                    send(h,0x1114,0,values[1])
                record["select"]=time.perf_counter()
                result=send(hwnd,msg,*values,**keywords)
                record["after"]=time.perf_counter()
                return result
            ui.tree_message=measured
        def navigate(i):
            path=path_for(i)
            verify()
            a=host_cpu(own)
            cpu=time.process_time()
            record.clear()
            start=time.perf_counter()
            node=ui.navigate_module(p.pid,frame,"Offline.SC2Map",path,lambda:False)
            finish=time.perf_counter()
            ms=1000*(finish-start)
            phases={}
            if args.phases or args.ensure:
                phases=dict(pre_ms=(record["before"]-start)*1000,
                            ensure_ms=(record["select"]-record["before"])*1000,
                            select_ms=(record["after"]-record["select"])*1000,
                            post_ms=(finish-record["after"])*1000)
                assert abs(sum(phases.values())-ms)<1e-6
            cpu=1000*(time.process_time()-cpu)
            b=metrics(own)
            delta=host_cpu(own)-a
            assert node and node==ui.tree_message(h,0x110A,9)
            assert ui._catalog_prop(h,"SC2AccelSelectedPathV10")
            assert ui.native_branch(ui.NativeTree(h),node)==tuple(path)
            if args.collapse:
                # Restore identical expansion, selected item and vertical origin.
                # All these operations are on the owned synthetic TreeView.
                ui.tree_message(h,0x110B,9,0)
                parent=ui.tree_message(h,0x110A,3,node)
                while parent:
                    ui.tree_message(h,0x1102,1,parent)
                    assert not (ui.tree_message(h,0x1127,parent,32)&32)
                    parent=ui.tree_message(h,0x110A,3,parent)
                top=ui.tree_message(h,0x110A,0,0)
                ui.tree_message(h,0x110B,5,top)
                assert ui.tree_message(h,0x110A,5,0)==top
                assert not ui.tree_message(h,0x110A,9,0)
            return node,dict(ms=ms,cpu_ms=cpu+delta,private=b["private"],
                             rss=b["peakRSS"],handles=b["handles"],host_cpu=delta,**phases)
        # First use creates COM wrappers. Do not mix it into ordered warm trials.
        os.environ["SC2_ACCEL_NATIVE_READBACK"]="0"
        try:
            _,cold=navigate(0)
        except Exception as exc:
            tree=ui.NativeTree(h)
            info=[ui.caption(frame),ui.control_id(h),count,ui._catalog_prop(h,"SC2AccelModulePathV5"),ui._catalog_prop(h,"SC2AccelSelectedPathV10")]
            root=next(tree.children())
            leaf=next(tree.children(root))
            info.extend([ui.tree_message(h,0x112B,root,0),tree.label(root),tree.label(leaf),ui.native_branch(tree,leaf)])
            raise RuntimeError(info) from exc
        scroll=ui.tree_message(h,0x1122)
        applied={}
        for pair in range(args.pairs):
            if args.prime:
                tree=ui.NativeTree(h)
                for event in range(args.events):
                    i=(event%2) if mode=="repeat" else (pair*args.events+event)
                    assert ui.module_candidate(tree,path_for(i))
            answers=None
            for slot in (0,1):
                arm=slot^((pair+int(args.reverse))&1)
                os.environ["SC2_ACCEL_NATIVE_READBACK"]=str(args.read[arm])
                os.environ["SC2_ACCEL_ACCESS_TYPE"]=str(args.interface[arm])
                if args.scroll:
                    ui.tree_message(h,0x1121,scroll if arm==0 else args.scroll,0)
                    applied[arm]=ui.tree_message(h,0x1122)
                nodes=[]
                for event in range(args.events):
                    i=(event%2) if mode=="repeat" else (pair*args.events+event)
                    node,values=navigate(i)
                    nodes.append(node)
                    data.append(dict(scenario=module+"-"+mode,n=n,width=width,pair=pair,slot=slot,
                                     arm=arm,event=event,depth=depth,op="select",**values))
                if answers is None:answers=nodes
                assert answers==nodes
        verify()
    finally:
        if "send" in locals():
            ui.tree_message=send
        if frame and p.poll() is None and ui.pid_of(frame)==p.pid:
            ui.post(frame,0x10,0,0)
        try:
            output,err=p.communicate(timeout=15)
        except sp.TimeoutExpired:
            p.kill()
            output,err=p.communicate()
    if p.returncode!=0 or b"changes-ok" not in output:
        raise RuntimeError("control lifecycle failed",p.returncode,output,err)
    return data,dict(count=count,depth=depth,first=cold,total=time.perf_counter()-started,
                     default_scroll=scroll,applied=applied)

def child(desk,folder,arguments):
    check_desktop(desk)
    args=SimpleNamespace(**json.loads(arguments))
    rows=[]
    meta=dict(start=utc(),options=vars(args),trials=[],code={name:digest(name) for name in
        ("catalog_lookup.h","catalog_controls.h","picker_windows.py","bench_v10_branch.py",
         "bench_v10_branch.cpp",".work/branch32.exe")})
    for case in args.cases:
        module,mode,n,depth,width=case.split(":")
        data,info=trial(desk,args,int(n),int(depth),int(width),module,mode)
        rows.extend(data)
        meta["trials"].append(info)
        save(folder/"data.csv",rows)
        save(folder/"summary.csv",stats(rows))
        (folder/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    meta["end"]=utc()
    (folder/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    if len(sys.argv)>1 and sys.argv[1]=="--child":
        folder=Path(sys.argv[3])
        try:child(sys.argv[2],folder,sys.argv[4])
        except BaseException:
            (folder/"failure.txt").write_text(traceback.format_exc(),"utf8")
            raise
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("--cases",nargs="+",default=["UI:repeat:1000:1:10","Triggers:varied:5000:6:100"])
        p.add_argument("--events",type=int,default=16)
        p.add_argument("--prime",action="store_true")
        p.add_argument("--collapse",action="store_true")
        p.add_argument("--phases",action="store_true")
        p.add_argument("--ensure",action="store_true")
        p.add_argument("--scroll",type=int,default=0)
        p.add_argument("--read",type=int,nargs=2,default=(0,1))
        p.add_argument("--interface",type=int,nargs=2,default=(0,0))
        p.add_argument("--pairs",type=int,default=7)
        p.add_argument("--reverse",action="store_true")
        args=p.parse_args()
        folder=OUT/args.name
        folder.mkdir(parents=True)
        launch(__file__,folder,json.dumps(vars(args)),timeout=900)
