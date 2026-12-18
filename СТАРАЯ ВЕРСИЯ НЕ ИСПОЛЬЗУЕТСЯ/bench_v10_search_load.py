"""Independent interpreter per arm. Include storage preparation and first full query sequences."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import gc
import json
import os
from pathlib import Path
import sys
import time
from bench_v10_profile import OUT, digest, metrics, run, save, utc
from bench_v10_pairs import stats

def worker(path,n,config):
    sys.path.insert(0,str(path.resolve()))
    import native as impl
    assert Path(impl.__file__).resolve().parent==path.resolve()
    for key,value in config.items():
        assert hasattr(impl,key)
        setattr(impl,key,value)
    rows=[f"model unit {i:06d} assets/units/{'rare' if i%31==0 else 'standard'}/юнит.m3" for i in range(n)]
    groups=[list(range(k,n,step)) for k,step in [(1,2),(1,3),(1,5),(0,3),(0,7)]]
    all_positions=[range(n)]+groups
    queries=[("rare",),("rare","unit"),("rare","unit","00"),("rare","unit","001")]
    def measure():
        gc.collect()
        return metrics(w.HANDLE(-1))
    original=measure()
    cpu=time.process_time_ns()
    start=time.perf_counter_ns()
    full=impl.SearchIndex(rows)
    indices=[full]+[full.subset(group) for group in groups]
    built=time.perf_counter_ns()
    middle=time.process_time_ns()
    prepared=metrics(w.HANDLE(-1))
    def query(index,terms):
        if hasattr(index,"positions"):
            return index.positions(terms,400,cancelled=lambda:False)
        mask=index.find(terms,cancelled=lambda:False)
        result=[]
        i=mask.find(1)
        while i>=0 and len(result)<400:
            result.append(i)
            i=mask.find(1,i+1)
        return result
    begin=time.perf_counter_ns()
    answers=[[query(idx,t) for t in queries] for idx in indices]
    stop=time.perf_counter_ns()
    end=time.process_time_ns()
    after=metrics(w.HANDLE(-1))
    for group,views in zip(all_positions,answers,strict=True):
        rare=[j for j,i in enumerate(group) if i%31==0]
        for words,hits in zip(queries,views,strict=True):
            assert [j for j in rare if all(term in rows[group[j]] for term in words)][:400]==hits
    output=[]
    for op,ns,cpu_ns,mem in (("prepare",built-start,middle-cpu,prepared),
                            ("firstQueries",stop-begin,end-middle,after),
                            ("throughFirst",built-start+stop-begin,end-cpu,after)):
        output.append(dict(scenario="groups",op=op,n=n,width=5,ms=ns/1e6,cpu_ms=cpu_ns/1e6,
                           private=mem["private"],rss=mem["peakRSS"],handles=mem["handles"],
                           bytes=mem["private"]-original["private"]))
    print(json.dumps(output))

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("name")
    parser.add_argument("--base",type=Path,default=Path("../.work/v10/baseline/SC2EditorAcceleration-v9-win-x64"))
    parser.add_argument("--sizes",type=int,nargs="+",default=[1000,5000,20000,50000,160000])
    parser.add_argument("--pairs",type=int,default=7)
    parser.add_argument("--a",type=json.loads,default={})
    parser.add_argument("--b",type=json.loads,default={})
    parser.add_argument("--worker",type=int)
    args=parser.parse_args()
    if args.worker:
        worker(args.base,args.worker,args.b)
        return
    root=OUT/args.name
    root.mkdir(exist_ok=False,parents=True)
    variants=[(args.base,args.a),(Path("."),args.b)]
    meta=dict(start=utc(),sizes=args.sizes,pairs=args.pairs,
              variants=[dict(options=config,dll=digest(path/"bin/SC2EditorAccelerator.dll"),
                             code=digest(path/"native.py")) for path,config in variants])
    (root/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    entries=[]
    sizes=args.sizes
    for i in range(args.pairs):
        for j in range(len(sizes)):
            n=sizes[(j+i)%len(sizes)]
            for slot in (0,1):
                arm=(i^slot)&1
                path,config=variants[arm]
                output,execution=run([sys.executable,"-B","-X","utf8",__file__,args.name,
                                      "--base",str(path),"--worker",str(n),"--b",json.dumps(config)],os.environ.copy())
                for row in json.loads(output):
                    entries.append(dict(pair=i,slot=slot,arm=arm,wall=execution["wall_ms"],**row))
        save(root/"data.csv",entries)
        save(root/"summary.csv",stats(entries))
        print(i,round(entries[-1]["ms"],3),flush=True)
    meta["end"]=utc()
    (root/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    main()
