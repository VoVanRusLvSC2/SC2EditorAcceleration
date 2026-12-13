"""Crossover CPU trials using the original V9 Python module and two local DLLs."""
import argparse
import csv
import ctypes as c
from ctypes import wintypes as w
from contextlib import nullcontext
import gc
import importlib.util
import json
import os
from pathlib import Path
import time
import sys
from unittest.mock import patch
import native
from bench_v10_profile import OUT, digest, metrics, save, utc
from bench_v10_pairs import stats

V9=Path(__file__).resolve().parents[1]/".work/v10/baseline/SC2EditorAcceleration-v9-win-x64"
BASE_OPTIONS={"Dll":"v9"}
TYPED=[("rare",),("rare","unit"),("rare","unit","00"),("rare","unit","001")]
CASES={
    "group":TYPED, "typed":TYPED,
    "one":[("r",),("ю",),("x",),("1",)],
    "dense":[("u",),("un",),("unit",),("unit","assets")],
    "miss":[("not_here",),("not_here","юнит"),("никого",),("xxyy",)],
    "sparse":[("rare",),("rare","юнит"),("rare","юнит","009"),("rare","юнит","0099")],
    "longest":[("unit","assets","rare"),("unit","not_in_any_record"),("assets","model","юнит.m3","rare")],
    "rareLast":[("assets/units/standard","088"),("unit","model","rare","28"),("юнит.m3","008")],
    "rareFirst":[("088","assets/units/standard"),("28","rare","model","unit"),("008","юнит.m3")],
    "path":[("assets/",),("assets/units/",),("assets/units/rare/",),("юнит.m3",)],
    "widen":[("rare","unit","001"),("rare","unit"),("rare",),("standard",),("rare",)],
    "after400":[("asset",),("asset","000915"),("asset","009935"),("asset","019992")],
    "reorder":[("юнит","rare"),("rare","юнит"),("rare","юнит","rare"),("юнит","010")],
    "switch":TYPED,
    "prepare":[("unit",)],
}
def load_v9(folder):
    spec=importlib.util.spec_from_file_location("frozen_native_v9",folder/"native.py")
    old=importlib.util.module_from_spec(spec)
    workload_spec=importlib.util.spec_from_file_location("frozen_workload_v9",folder/"workload.py")
    workload=importlib.util.module_from_spec(workload_spec)
    workload_spec.loader.exec_module(workload)
    with patch.dict(sys.modules,workload=workload):
        spec.loader.exec_module(old)
    assert old.lib._handle!=native.lib._handle and old.budget is workload.budget
    return old

def make_rows(n):
    return [f"model unit {i:06d} assets/units/{'rare' if i%31==0 else 'standard'}/юнит.m3" for i in range(n)]

def result_positions(index,terms,workers,cancelled):
    fast=getattr(index,"positions",None)
    if fast is not None:
        return fast(terms,400,workers=workers,cancelled=cancelled)
    hits=index.find(terms,workers,cancelled=cancelled)
    result=[]
    i=hits.find(1)
    while i>=0 and len(result)<400:
        result.append(i)
        i=hits.find(1,i+1)
    return result

kernel=c.WinDLL("kernel32",use_last_error=True)
kernel.QueryThreadCycleTime.argtypes=[w.HANDLE,c.POINTER(c.c_ulonglong)]
def cycles():
    out=c.c_ulonglong()
    assert kernel.QueryThreadCycleTime(w.HANDLE(-2),c.byref(out))
    return out.value

def active(config,module):
    settings={k:v for k,v in config.items() if k not in ("Dll","team")}
    return patch.multiple(module,**settings) if settings else nullcontext()

def create(module,rows,groups):
    idx=module.SearchIndex(rows)
    return [idx]+[idx.subset(g) for g in groups]

def cancel():return False

def run(name,configs,sizes,cases,pairs=7,events=5,mode="mask",reverse=False,base=V9):
    dest=OUT/name
    dest.mkdir(exist_ok=False,parents=True)
    old=load_v9(base)
    modules=[old if item.get("Dll")=="v9" else native for item in configs]
    meta=dict(start=utc(),options=configs,pairs=pairs,events=events,cases=cases,sizes=sizes,
              cap=native.WORKERS,mode=mode,reverse=reverse,
              modules=[dict(dll=digest(m.DLL),code=digest(m.__file__)) for m in modules],
              source=digest(__file__))
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    all_data=[]
    for n in sizes:
        rows=make_rows(n)
        assert n>=100
        positions=[list(range(k,n,step)) for k,step in [(1,2),(1,3),(1,5),(0,3),(0,7)]]
        groups=[range(n)]+positions
        def answer(group,words):
            if mode=="page":
                from itertools import islice
                return list(islice((j for j,i in enumerate(group) if all(t in rows[i] for t in words)),400))
            return bytes(all(t in rows[i] for t in words) for i in group)
        indices=[]
        for module,config in zip(modules,configs):
            with active(config,module):
                indices.append(create(module,rows,positions))
        for scenario in cases:
            typed=CASES[scenario]
            routes=[(1 if scenario=="group" else j%len(groups) if scenario=="switch" else 0,t)
                    for j,t in enumerate(typed)]
            expected=[answer(groups[i],t) for i,t in routes] if scenario!="prepare" else None
            def check(observed):
                if scenario=="prepare":
                    for idx,g in zip(observed,groups,strict=True):
                        assert idx.length==len(g)
                        for i in (0,len(g)//2,len(g)-1):
                            offset=g[i] if idx.indices is None else idx.indices[i]
                            assert idx.rows[offset]==rows[g[i]].encode()
                else:
                    assert observed==expected,(n,scenario,mode)
            def bench(arm):
                if scenario=="prepare":
                    return create(modules[arm],rows,positions)
                collection=indices[arm]
                workers=configs[arm].get("team")
                for i in collection:
                    i._previous=None
                    if hasattr(i,"_recent"): i._recent=None
                    if hasattr(i,"_prefix"): i._prefix=None
                if mode=="page":
                    return [result_positions(collection[i],t,workers,cancel) for i,t in routes]
                return [collection[i].find(t,workers,cancelled=cancel) for i,t in routes]
            current=[]
            for arm in (0,1):
                with active(configs[arm],modules[arm]):
                    check(bench(arm))
            for pair in range(pairs):
                for slot in (0,1):
                    arm=slot^((pair+int(reverse))&1)
                    with active(configs[arm],modules[arm]):
                        if scenario=="prepare":gc.collect()
                        for event in range(events):
                            cpu=time.process_time_ns()
                            ticks=cycles()
                            t=time.perf_counter_ns()
                            observed=bench(arm)
                            ms=(time.perf_counter_ns()-t)/1e6
                            spent=cycles()-ticks
                            cpu=(time.process_time_ns()-cpu)/1e6
                            mem=metrics(w.HANDLE(-1))
                            check(observed)
                            del observed
                            current.append(dict(scenario=scenario,n=n,width=len(routes),op=mode,
                                      pair=pair,slot=slot,arm=arm,event=event,ms=ms,cpu_ms=cpu,cycles=spent,
                                      private=mem["private"],rss=mem["peakRSS"],handles=mem["handles"]))
            with (dest/"data.csv").open("a",encoding="utf-8",newline="") as stream:
                writer=csv.DictWriter(stream,fieldnames=list(current[0]))
                if stream.tell()==0:writer.writeheader()
                writer.writerows(current)
            all_data.extend(current)
            report=stats(current)[0]
            print(n,scenario,round(report["a_ms"],4),round(report["b_ms"],4),report["wins"],
                  report["saved_pct"],flush=True)
        save(dest/"summary.csv",stats(all_data))
        del rows,indices,positions,groups
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("--a",type=json.loads,default=BASE_OPTIONS)
    p.add_argument("--b",type=json.loads,default={})
    p.add_argument("--mode",choices=("mask","page","prepare"),default="mask")
    p.add_argument("--sizes",type=int,nargs="+",default=[1000,5000,20000,50000])
    p.add_argument("--cases",nargs="+",choices=tuple(CASES),default=["typed","group","dense","sparse","one","longest"])
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--events",type=int,default=5)
    p.add_argument("--reverse",action="store_true")
    p.add_argument("--base",type=Path,default=V9)
    args=p.parse_args()
    run(args.name,[args.a,args.b],args.sizes,["prepare"] if args.mode=="prepare" else args.cases,
        args.pairs,args.events,args.mode,args.reverse,args.base)
