"""Time complete bursts and the CPU charged *after* search results are delivered."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import gc
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import time
from bench_v10_profile import metrics,save,utc,digest,OUT
from bench_v10_pairs import stats

def measure(config,n,case,periods):
    if config[0]=="passive":
        os.environ["OMP_WAIT_POLICY"]="PASSIVE"
        os.environ["SC2_ACCEL_SEARCH_TEAM"]="omp"
    else:
        os.environ["SC2_ACCEL_SEARCH_TEAM"]=config[0]
    workers=int(config[1])
    import native
    from bench_v10_search import make_rows
    rows=make_rows(n)
    index=native.SearchIndex(rows)
    positions=[i for i,row in enumerate(rows) if "rare" in row]
    sample=["not_found","unit","rare"]
    if case=="page":check=[[],list(range(min(400,n))),positions[:400]]
    else:check=[bytearray(int(t in s) for s in rows) for t in sample]
    gc.collect()
    h=w.HANDLE(-1)
    events=[]
    usage=metrics(h)
    begin=time.process_time()
    start=time.perf_counter()
    for i in range(24):
        token=sample[i%len(sample)]
        t=time.perf_counter()
        if case=="page":
            result=index.positions([token],400,workers=workers)
        else:
            result=index.find([token],workers=workers)
        elapsed=time.perf_counter()-t
        assert result==check[i%len(sample)]
        events.append(1000*elapsed)
    ready=time.perf_counter()
    result_cpu=time.process_time()
    stamps=[]
    for target in periods:
        # Observe post-query usage over a defined application-idle interval.
        end=ready+target/1000
        remaining=end-time.perf_counter()
        if remaining>0:time.sleep(remaining)
        stamps.append([target,1000*(time.perf_counter()-ready),1000*(time.process_time()-result_cpu)])
    after=metrics(h)
    return dict(idle=stamps,burst=1000*(ready-start),cpu_ms=1000*(result_cpu-begin),
                events=events,rss=after["peakRSS"],private=after["private"],
                handles=after["handles"],handle_delta=after["handles"]-usage["handles"])

def campaign(dest,a):
    dest.mkdir(parents=True)
    data=[]
    starts=[]
    tails=[]
    meta=dict(start=utc(),options=vars(a),dll=digest("bin/SC2EditorAccelerator.dll"),
              module=digest("native.py"),script=digest(__file__))
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    for pair in range(a.pairs):
        for case in a.cases:
            for slot in (0,1):
                arm=slot^((pair+int(a.reverse))&1)
                config=a.options[arm].split(":")
                command=[sys.executable,"-B","-X","utf8",__file__,"--child",
                         json.dumps([config,a.n,case,a.periods])]
                env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_ACCEL_","OMP_"))}
                r=sp.run(command,capture_output=True,encoding="utf8",env=env,
                         creationflags=sp.CREATE_NO_WINDOW,timeout=60)
                assert r.returncode==0,(r.returncode,r.stderr)
                result=json.loads(r.stdout)
                events=result.pop("events")
                tail=result.pop("idle")
                row=dict(scenario=case,n=a.n,width=0,pair=pair,slot=slot,arm=arm,**result)
                for i,t in enumerate(events):
                    starts.append(dict(row,event=i,op="query",ms=t))
                data.append(dict(row,op="burst",ms=result["burst"]))
                for target,elapsed,used in tail:
                    tails.append(dict(row,op="idle"+str(target),ms=used,elapsed=elapsed,cores=used/elapsed))
        save(dest/"data.csv",data)
        save(dest/"events.csv",starts)
        save(dest/"idle.csv",tails)
        save(dest/"summary.csv",stats(data+starts+tails))
        print(pair,flush=True)
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    if len(sys.argv)>1 and sys.argv[1]=="--child":
        print(json.dumps(measure(*json.loads(sys.argv[2]))))
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("--cases",nargs="+",default=["page","mask"])
        p.add_argument("--pairs",type=int,default=7)
        p.add_argument("--n",type=int,default=50000)
        p.add_argument("--periods",type=int,nargs="+",default=[50,150,300,600,1000])
        p.add_argument("--options",nargs=2,default=["omp:8","omp:1"])
        p.add_argument("--reverse",action="store_true")
        args=p.parse_args()
        campaign(OUT/args.name,args)
