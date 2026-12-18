"""Crossover independent Tk processes for each native scheduling policy."""
import argparse
import csv
import json
from pathlib import Path
from bench_v10_profile import save,utc,OUT,digest
from bench_v10_pairs import stats
from private_tk_v10 import launch

def run(dest,args):
    dest.mkdir(parents=True)
    root=Path(".work")/args.name
    root.mkdir(parents=True)
    meta=dict(start=utc(),options=vars(args),dll=digest("bin/SC2EditorAccelerator.dll"),
              code={f:digest(f) for f in ("ui_delivery.py","model_picker.py","panel.py","native.py",
                                           "bench_v10_delivery.py","search_team.h","search_rows.h")})
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    trials=[]
    tails=[]
    for pair in range(args.pairs):
        for slot in (0,1):
            arm=slot^((pair+int(args.reverse))&1)
            engine,workers=args.variants[arm].split(":")
            scratch=root/f"{pair}-{arm}"
            scratch.mkdir()
            options=dict(cases=args.cases[::(-1 if pair%2 else 1)],policies=["timer","timer"],
                         events=args.events,pairs=1,n=args.n,reverse=False,collect=True,
                         trace=False,single=True,engine=engine,workers=int(workers),tail=args.idle)
            launch("bench_v10_delivery.py",scratch,json.dumps(options))
            result=json.loads((scratch/"meta.json").read_text("utf8"))
            with (scratch/"data.csv").open("r",encoding="utf-8-sig",newline="") as src:
                for record in csv.DictReader(src):
                    assert record["failures"]=="0"
                    record.update(arm=arm,pair=pair,slot=slot)
                    trials.append(record)
            state=result["final"]
            tails.append(dict(scenario="all",n=args.n,width=0,pair=pair,arm=arm,slot=slot,op="post",
                              ms=result["idle"][1],elapsed=result["idle"][0],cpu_ms=result["idle"][1],
                              handles=state["handles"],private=state["private"],rss=state["peakRSS"]))
        save(dest/"data.csv",trials)
        save(dest/"tails.csv",tails)
        save(dest/"summary.csv",stats([dict(t,op=k,ms=t[k]) for t in trials for k in ("ms","apply","compute")])
                                   +stats(tails))
        print(pair,flush=True)
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("--variants",nargs=2,default=["omp:8","adaptive:8"])
    p.add_argument("--n",type=int,default=50000)
    p.add_argument("--events",type=int,default=8)
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--cases",nargs="+",default=["panel","picker","panel-burst","picker-burst","panel-work","picker-work"])
    p.add_argument("--reverse",action="store_true")
    p.add_argument("--idle",type=int,default=250)
    args=p.parse_args()
    run(OUT/args.name,args)
