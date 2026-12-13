"""One fresh Python process and one search DLL per side. No renderer or editor."""
import argparse
import ctypes
from ctypes import wintypes as w
import gc
import hashlib
from itertools import islice
import json
import os
from pathlib import Path
import sys
import time
from bench_v10_profile import OUT, digest, metrics, save, run, utc
from bench_v10_pairs import stats

cases="typed group dense switch sparse miss one path longest after400 reorder widen".split()

def groups(n):
    return [range(n)]+[range(k,n,step) for k,step in [(1,2),(1,3),(1,5),(0,3),(0,7)]]

def route(key):
    from bench_v10_search import CASES
    return [(1 if key=="group" else j%6 if key=="switch" else 0,t)
            for j,t in enumerate(CASES[key])]

def signature(value):
    return hashlib.sha256(json.dumps(value).encode("ascii")).hexdigest()

def reference(n):
    from bench_v10_search import make_rows
    rows=make_rows(n)
    subsets=groups(n)
    return {key:signature([list(islice((j for j,i in enumerate(subsets[g])
                if all(t in rows[i] for t in terms)),400)) for g,terms in route(key)]) for key in cases}

def measure(root,n,reps,rotation):
    # Import the requested tree first. Even the Python scheduler comes from that archive.
    sys.path.insert(0,str(root))
    import native, workload
    from bench_v10_search import make_rows,create,result_positions,cancel,cycles
    assert all(Path(path).resolve().is_relative_to(root) for path in
               (native.__file__,native.DLL,workload.__file__))
    texts=make_rows(n)
    positions=[list(g) for g in groups(n)[1:]]
    gc.collect()
    start=time.perf_counter_ns()
    index=create(native,texts,positions)
    prepare=(time.perf_counter_ns()-start)/1e6
    events=[]
    for key in cases[rotation:]+cases[:rotation]:
        paths=route(key)
        for event in range(reps):
            for target in index:
                target._previous=None
                if hasattr(target,"_prefix"):target._prefix=None
                if hasattr(target,"_recent"):target._recent=None
            cpu=time.process_time_ns()
            begin=cycles()
            start=time.perf_counter_ns()
            actual=[result_positions(index[g],terms,None,cancel) for g,terms in paths]
            duration=(time.perf_counter_ns()-start)/1e6
            count=cycles()-begin
            busy=(time.process_time_ns()-cpu)/1e6
            mem=metrics(w.HANDLE(-1))
            events.append(dict(scenario=key,n=n,width=len(paths),op="page",event=event,
                ms=duration,cpu_ms=busy,cycles=count,private=mem["private"],rss=mem["peakRSS"],
                handles=mem["handles"],result=signature(actual)))
    print(json.dumps(dict(dll=digest(native.DLL),prepare=prepare,events=events)))

def compare(args):
    folder=OUT/args.name
    folder.mkdir(parents=True)
    roots=[args.base.resolve(strict=True),args.target.resolve(strict=True)]
    markers=[{name:digest(r/name) for name in
             ("native.py","workload.py","bin/SC2EditorAccelerator.dll")} for r in roots]
    meta=dict(start=utc(),pairs=args.pairs,events=args.events,variants=markers,cases=cases,
              sizes=args.sizes,reverse=args.reverse,code=digest(__file__))
    (folder/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    data=[]
    records=[]
    env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_CATALOG_","SC2_ACCEL_"))}
    for n in args.sizes:
        expected=reference(n)
        for p in range(args.pairs):
            for slot in (0,1):
                a=(p+int(args.reverse))%2 ^ slot
                cmd=[sys.executable,"-B","-X","utf8",str(Path(__file__).resolve()),"--measure",
                     str(roots[a]),str(n),str(args.events),str(p%len(cases))]
                output,proc=run(cmd,env)
                result=json.loads(output)
                assert result["dll"]==markers[a]["bin/SC2EditorAccelerator.dll"]
                assert len(result["events"])==args.events*len(cases)
                for ev in result["events"]:
                    assert ev["result"]==expected[ev["scenario"]]
                    data.append(dict(pair=p,arm=a,slot=slot,**ev))
                records.append(dict(pair=p,arm=a,slot=slot,n=n,prepare=result["prepare"],**proc))
            save(folder/"runs.csv",records)
        save(folder/"data.csv",data)
        save(folder/"summary.csv",stats(data))
        print("validated",n,len(records),"processes,",len(data),"query sequences",flush=True)
    meta["end"]=utc()
    (folder/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    if len(sys.argv)>1 and sys.argv[1]=="--measure":
        measure(Path(sys.argv[2]),*map(int,sys.argv[3:]))
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("base",type=Path)
        p.add_argument("--target",type=Path,default=Path("."))
        p.add_argument("--pairs",type=int,default=21)
        p.add_argument("--events",type=int,default=8)
        p.add_argument("--sizes",type=int,nargs="+",default=[1000,5000,20000,50000,280000])
        p.add_argument("--reverse",action="store_true")
        compare(p.parse_args())
