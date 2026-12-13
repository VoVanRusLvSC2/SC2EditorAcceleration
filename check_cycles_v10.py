"""Repeat complete control lifetimes in one standalone Windows process."""
import argparse
import csv
import io
import json
import os
from pathlib import Path
from statistics import median
from bench_v10_profile import OUT, digest, run, save, utc

def check(name, binary, cases, repeats, worker):
    assert repeats>=30
    folder=OUT/name
    folder.mkdir(exist_ok=False,parents=True)
    exe=Path(".work")/(binary+".exe")
    env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_CATALOG_","SC2_ACCEL_"))}
    env.update(SC2_ACCEL_TEST_MESSAGE="1",SC2_ACCEL_PARALLEL_CATALOG=str(worker))
    info=dict(start=utc(),binary=exe.name,sha256=digest(exe),cases=cases,cycles=repeats,worker=worker)
    (folder/"meta.json").write_text(json.dumps(info,indent=2),"utf8")
    totals=[]
    for case in cases:
        mode,n,w=case.split(":")
        output,process=run([exe,mode,n,w,str(repeats),"0","0"],env)
        rows=list(csv.DictReader(io.StringIO(output)))
        save(folder/f"{mode}-{n}-{w}.csv",rows)
        done=[r for r in rows if r["op"]=="destroyed"]
        assert [int(r["round"]) for r in done]==list(range(repeats))
        if mode not in ("random","typing"):
            assert len({r["hash"] for r in done})==1
        result=dict(scenario=mode,n=n,width=w,**process)
        for key in ("handles","gui","private","rss"):
            values=[int(row[key]) for row in done]
            first=median(values[5:10])
            last=median(values[-5:])
            result.update({key+"_early":first,key+"_late":last,key+"_delta":last-first,
                           key+"_max":max(values)})
        print(case,{k:v for k,v in result.items() if k.endswith("_delta")},flush=True)
        totals.append(result)
        save(folder/"summary.csv",totals)
    info["end"]=utc()
    (folder/"meta.json").write_text(json.dumps(info,indent=2),"utf8")
    for result in totals:
        # A positive change requires explicit inspection. Never discard anomalies.
        assert result["handles_delta"]<=2 and result["gui_delta"]<=0,result
        assert result["private_delta"]<2*1024*1024,result

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("binary")
    p.add_argument("cases",nargs="+")
    p.add_argument("--cycles",type=int,default=48)
    p.add_argument("--worker",type=int,choices=(0,1),default=0)
    args=p.parse_args()
    check(args.name,args.binary,args.cases,args.cycles,args.worker)
