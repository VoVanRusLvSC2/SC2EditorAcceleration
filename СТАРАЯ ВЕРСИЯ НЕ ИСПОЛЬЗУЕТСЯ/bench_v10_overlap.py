"""Replay a timed stream of input against one index while opening a second saved map."""
from concurrent.futures import ThreadPoolExecutor
import argparse
import ctypes
import gc
import json
import os
from pathlib import Path
import tempfile
import threading
import time
from unittest.mock import patch
from bench_v10_profile import metrics,digest,utc,save,OUT
from bench_v10_pairs import stats
from bench_v10_search import make_rows
from bench_v10_edit import populate,change
from bench_v10_map import signature
import core,native
from workload import budget

clock=time.perf_counter

def compete(doc,cache,index,expected,case,cap,active,events,interval,production,threshold):
    with budget.condition:
        assert budget.used==budget.waiting==0
        budget.until=0
        budget.interactive_limit=active
    index._recent=index._prefix=None
    core.components_cache=core.ComponentCache()
    core._last_document.cache_clear()
    core._library_components.cache_clear()
    gc.collect()
    entered=threading.Event()
    marker=[]
    original=core._project_saved
    def mark(*args,**kw):
        if not entered.is_set():
            marker.append(clock())
            entered.set()
        return original(*args,**kw)
    times=[]
    def record(phase,info):
        times.append((phase,clock(),info["generation"]))
    def open_map():
        prior=gc.get_threshold()
        gc.callbacks.append(record)
        try:
            if threshold:
                gc.set_threshold(threshold,*prior[1:])
            lib=core.Library(doc,cache=cache,game_cache=cache,
                             demand=lambda:8 if case=="both" else 0)
            hits=lib.search("метка-новая","Data")
        finally:
            gc.set_threshold(*prior)
            gc.callbacks.remove(record)
        return lib,hits,clock()
    def executor(max_workers):
        return ThreadPoolExecutor(max_workers=min(cap,max_workers))
    if production:
        executor=ThreadPoolExecutor
        os.environ["SC2_ACCEL_OPEN_WORKERS"]=str(cap)
    queries=list(expected)
    trace=[]
    measured=[]
    h=ctypes.wintypes.HANDLE(-1)
    idle=threading.Event()
    with (patch.object(core,"ThreadPoolExecutor",executor),
          patch.object(core,"_project_saved",mark),
          ThreadPoolExecutor(max_workers=1) as pool):
        t0=clock()
        cpu=time.process_time()
        bg=pool.submit(open_map)
        if not entered.wait(5):
            bg.result()
            raise AssertionError("No index work")
        for i in range(events):
            q=queries[i%len(queries)]
            due=marker[0]+interval*(i+.1)
            delay=due-clock()
            if delay>0:idle.wait(delay)
            start=clock()
            budget.interact(.075)
            reply=index.positions(q)
            done=clock()
            trace.append(dict(event=i,ms=1000*(done-due),late=1000*(start-due),
                              search=1000*(done-start),during=int(not bg.done())))
            measured.append((q,reply))
        lib,hits,ready=bg.result()
        cpu=(time.process_time()-cpu)*1000
        after=metrics(h)
    assert len(hits)==1 and lib.rows[hits[0]][:3]==("Unit","Unit_0","метка-новая")
    assert all(answer==expected[q] for q,answer in measured)
    assert budget.used==budget.waiting==0
    pauses=[(b[1]-a[1])*1000 for a,b in zip(times,times[1:]) if a[0]=="start" and b[0]=="stop"]
    return trace,dict(cpu_ms=cpu,private=after["private"],rss=after["peakRSS"],
                      gc_calls=len(pauses),gc_ms=sum(pauses),gc_longest=max(pauses,default=0),
                      handles=after["handles"],document=(ready-t0)*1000,
                      total=(max(ready,done)-t0)*1000,stamp=signature(lib,None))

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("name")
    parser.add_argument("--caps",type=int,nargs=2,default=(16,4))
    parser.add_argument("--active",type=int,nargs=2,default=(2,2))
    parser.add_argument("--switch",type=float,nargs=2,default=(5.,5.))
    parser.add_argument("--production",action="store_true")
    parser.add_argument("--phase",type=int,nargs=2,default=(0,0))
    parser.add_argument("--gc-limits",type=int,nargs=2,default=(0,0))
    parser.add_argument("--pairs",type=int,default=7)
    parser.add_argument("--events",type=int,default=12)
    parser.add_argument("--interval",type=float,default=24.)
    parser.add_argument("--cases",nargs="+",default=("both","other"),choices=("both","other"))
    parser.add_argument("--sizes",type=int,nargs="+",default=[20000])
    parser.add_argument("--search",type=int,default=280000)
    parser.add_argument("--reverse",action="store_true")
    args=parser.parse_args()
    folder=OUT/args.name
    folder.mkdir(parents=True)
    root=Path(".work",args.name).resolve()
    root.mkdir(parents=True)
    config=dict(start=utc(),options=vars(args),files={f:digest(f) for f in
        ("core.py","native.py","workload.py","bench_v10_overlap.py","bin/SC2EditorAccelerator.dll","gc_phase.py")})
    (folder/"meta.json").write_text(json.dumps(config,indent=2),"utf8")
    rows=make_rows(args.search)
    index=native.SearchIndex(rows)
    expected={q:[i for i,row in enumerate(rows) if all(t in row for t in q)][:400]
              for q in (("unit",),("unit","rare"),("rare","юнит","0099"),("007731",),
                        ("несуществующий",),("юнит","standard"))}
    del rows
    data=[]
    for n in args.sizes:
        doc=root/(str(n)+".SC2Map")
        populate(doc,n)
        change(doc,"edited","метка-новая")
        reference=None
        for pair in range(-1,args.pairs):
            for i in range(len(args.cases)):
                case=args.cases[(i+pair)%len(args.cases)]
                for slot in (0,1):
                    arm=slot^((pair+int(args.reverse))&1)
                    import sys
                    sys.setswitchinterval(args.switch[arm]*.001)
                    os.environ["SC2_ACCEL_BUILD_GC"]=str(args.phase[arm])
                    with tempfile.TemporaryDirectory(dir=root) as tmp:
                        trace,result=compete(doc,Path(tmp),index,expected,case,args.caps[arm],
                                             args.active[arm],args.events,args.interval/1000,args.production,args.gc_limits[arm])
                    if reference is None:reference=result["stamp"]
                    assert result["stamp"]==reference
                    if pair>=0:
                        data.extend(dict(scenario=case,n=n,width=args.search,pair=pair,slot=slot,arm=arm,
                                         **row,**result) for row in trace)
            if pair>=0:
                save(folder/"data.csv",data)
                save(folder/"summary.csv",stats([dict(row,op=k,ms=row[k]) for row in data
                     for k in ("ms","late","search","document","total") if row["event"]==0 or k not in ("total","document")]))
                print(n,pair,round(result["total"]),flush=True)
    config["end"]=utc()
    (folder/"meta.json").write_text(json.dumps(config,indent=2),"utf8")

if __name__=="__main__":
    main()
