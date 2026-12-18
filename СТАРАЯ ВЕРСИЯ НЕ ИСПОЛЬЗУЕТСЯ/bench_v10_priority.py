"""Schedule owned CPU helpers. Never accepts an external PID or changes system settings."""
import argparse
from contextlib import contextmanager, ExitStack
import hashlib
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import time
import win32api
import win32process as wp
from counters import snapshot
from open_cpu import opening_cpu
from bench_v10_profile import save,metrics,utc,digest,OUT
from bench_v10_pairs import stats

NORMAL=wp.NORMAL_PRIORITY_CLASS
ABOVE=wp.ABOVE_NORMAL_PRIORITY_CLASS
clock=time.perf_counter

def worker():
    from bench_v10_saved_xml import make_catalog, make_triggers, make_ui
    from test_xml_v10 import DATA, TRIGGER, LAYOUT
    import core
    import ctypes as c
    from ctypes import wintypes as w
    handle=win32api.GetCurrentProcess()
    original,_=wp.GetProcessAffinityMask(handle)
    def report(**kwargs):
        print(json.dumps(kwargs),flush=True)
    inputs=[(DATA,make_catalog(2800)),(TRIGGER,make_triggers(4000,True)),(LAYOUT,make_ui(2800,4))]
    names=[f"материал/{i*313%100003:06d}/Model{i%29}.m3" for i in range(50000)]
    probe=b"".join(x[1] for x in inputs)*5
    report(pid=os.getpid(),created=snapshot(os.getpid())["created"],original=original,
           priority=wp.GetPriorityClass(handle))
    for line in sys.stdin:
        job=json.loads(line)
        if job=="exit":break
        if isinstance(job,int):
            assert (job&original)==job and job>0
            wp.SetProcessAffinityMask(handle,job)
            report(current=wp.GetProcessAffinityMask(handle)[0])
            continue
        priority=wp.GetPriorityClass(handle)
        cpu=time.process_time()
        start=clock()
        if job=="prepare":
            result=hashlib.sha256(probe).hexdigest()
        elif job in ("build","compete"):
            result=[]
            for _ in range(2 if job=="compete" else 1):
                for name,blob in inputs:
                    rows,_,_,errors=core.parse_component(name,blob,"ruRU")
                    assert not errors
                    result.append((len(rows),rows[0][1],rows[-1][1]))
        elif job=="return":
            result=[sorted(names,key=str.casefold)[i] for i in (0,-1)]
        else:
            raise ValueError(job)
        finish=clock()
        spent=1000*(time.process_time()-cpu)
        state=metrics(w.HANDLE(-1))
        report(kind=job,result=result,priority=priority,wall=1000*(finish-start),
               cpu_ms=spent,rss=state["peakRSS"],private=state["private"],handles=state["handles"],
               start=start,end=finish)

class Owned:
    def __init__(self):
        self.p=sp.Popen([sys.executable,"-B","-X","utf8",__file__,"--worker"],stdin=sp.PIPE,
                 stdout=sp.PIPE,encoding="utf8",creationflags=sp.CREATE_NO_WINDOW|sp.NORMAL_PRIORITY_CLASS)
    def __enter__(self):
        try:
            self.identity=self.receive()
            state=snapshot(self.p.pid)
            assert self.identity["pid"]==self.p.pid and self.identity["created"]==state["created"]
            assert self.identity["priority"]==NORMAL
            self.created=state["created"]
            return self
        except BaseException:
            self.__exit__()
            raise
    def send(self,value):
        self.p.stdin.write(json.dumps(value)+"\n")
        self.p.stdin.flush()
    def receive(self):
        line=self.p.stdout.readline()
        if not line:raise RuntimeError(self.p.poll())
        return json.loads(line)
    def run(self,job):
        self.send(job)
        return self.receive()
    def __exit__(self,*args):
        try:
            if self.p.poll() is None:
                self.send("exit")
                self.p.wait(timeout=5)
        finally:
            if self.p.poll() is None:
                self.p.terminate()
                self.p.wait(timeout=5)
            self.p.stdin.close()
            self.p.stdout.close()
    def priority(self):
        return wp.GetPriorityClass(int(self.p._handle))

def trial(primary,other,policy):
    phases={}
    start=clock()
    if other:other.send("compete")
    def calc(job,elevated):
        r=primary.run(job)
        assert r["priority"]==(ABOVE if elevated else NORMAL)
        phases[job]=r
    config={}
    initial=policy in ("first","full")
    with opening_cpu(primary.p.pid,primary.created,initial,config):
        calc("prepare",initial)
        if policy!="phases":calc("build",initial)
        if policy=="full":calc("return",True)
    assert config["after"]==NORMAL
    if policy=="full":
        pass
    elif policy=="phases":
        phase={}
        with opening_cpu(primary.p.pid,primary.created,True,phase):
            calc("build",True)
            calc("return",True)
        assert phase["after"]==NORMAL
    elif policy=="return":
        phase={}
        with opening_cpu(primary.p.pid,primary.created,True,phase):
            calc("return",True)
        assert phase["after"]==NORMAL
    else:
        calc("return",False)
    foreground=clock()
    assert primary.priority()==NORMAL
    competing=other.receive() if other else None
    if competing:assert competing["priority"]==NORMAL
    done=clock()
    state=phases["return"]
    return (dict(total=1000*(done-start),ready=1000*(phases["build"]["end"]-start),
            action=1000*(foreground-start),background=1000*(competing["end"]-start) if competing else 0,
            prepare=phases["prepare"]["wall"],build=phases["build"]["wall"],revisit=state["wall"],
            elevated=sum(r["wall"] for r in phases.values() if r["priority"]==ABOVE),
            cpu_ms=sum(r["cpu_ms"] for r in phases.values()),bg_cpu=competing["cpu_ms"] if other else 0,
            restored=primary.priority(),handles=state["handles"],private=state["private"],rss=state["rss"]),
            [r["result"] for r in phases.values()]+([competing["result"]] if other else []))

def campaign(dest,args):
    dest.mkdir(parents=True)
    meta=dict(start=utc(),options=vars(args),files={f:digest(f) for f in
        ("bench_v10_priority.py","open_cpu.py","core.py","native.py","bin/SC2EditorAccelerator.dll")})
    data=[]
    for mode in args.cases:
        with ExitStack() as stack:
            primary=stack.enter_context(Owned())
            other=stack.enter_context(Owned()) if mode!="alone" else None
            if mode=="shared":
                # Both test workers are constrained to the same CPU only for this diagnostic.
                mask=primary.identity["original"]&other.identity["original"]
                one=mask&-mask
                assert one
                for target in (primary,other):assert target.run(one)["current"]==one
            _,expected=trial(primary,other,"normal")
            for pair in range(args.pairs):
                for slot in (0,1):
                    arm=slot^((pair+int(args.reverse))&1)
                    record,result=trial(primary,other,args.options[arm])
                    assert result==expected
                    data.append(dict(scenario=mode,pair=pair,slot=slot,arm=arm,n=9600,width=0,**record))
                save(dest/"data.csv",data)
        save(dest/"summary.csv",stats([dict(t,op=op,ms=t[op]) for t in data
             for op in ("total","action","ready","prepare","build","revisit","background") if t[op]>0]))
        print(mode,len(data),flush=True)
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    if len(sys.argv)>1 and sys.argv[1]=="--worker":worker()
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("--cases",nargs="+",default=["alone","both","shared"])
        p.add_argument("--options",nargs=2,choices=["normal","first","phases","return","full"],default=["first","phases"])
        p.add_argument("--pairs",type=int,default=7)
        p.add_argument("--reverse",action="store_true")
        args=p.parse_args()
        campaign(OUT/args.name,args)
