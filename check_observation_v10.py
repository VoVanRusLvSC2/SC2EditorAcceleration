"""Print lifecycle events from a standalone tree. No GUI outside the test desktop."""
from pathlib import Path
import csv, io, os, subprocess as sp
import argparse
from bench_v10_profile import OUT,digest,utc,save
import json

def diagnose(name,exe):
    folder=OUT/name
    folder.mkdir(parents=True)
    env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_CATALOG_","SC2_ACCEL_"))}
    env["SC2_ACCEL_TEST_MESSAGE"]="1"
    metadata={"start":utc(),"sha256":digest(exe),"runs":[]}
    for case,n,width in (("access",1000,10),("deep",5000,100),("mixed",20000,1000),
                         ("paintSort",5000,100),("editable",1000,100)):
        log=(folder/(case+".log")).resolve()
        env["SC2_CATALOG_LOG"]=str(log)
        trial=sp.run([exe,case,str(n),str(width),"1","1","0"],env=env,check=True,
                     text=True,capture_output=True,timeout=140)
        events=[]
        for line in log.read_text("utf8").splitlines():
            fields=line.split()
            if fields[3] in ("label-start","label-fallback","label-index","label-invalidated",
                             "insert-count","tree-style","attached-ui","attached-triggers","tree-end"):
                events.append(" ".join(fields[3:6]))
        rows=list(csv.DictReader(io.StringIO(trial.stdout)))
        save(folder/(case+".csv"),rows)
        repeats=sum(int(row["text"]) for row in rows if row["op"]=="repeat")
        print(case,n,repeats,list(dict.fromkeys(events)),flush=True)
        metadata["runs"].append(dict(case=case,n=n,width=width,events=events,repeatedReads=repeats))
    metadata["end"]=utc()
    (folder/"meta.json").write_text(json.dumps(metadata,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("exe",type=Path)
    args=p.parse_args()
    diagnose(args.name,args.exe.resolve())
