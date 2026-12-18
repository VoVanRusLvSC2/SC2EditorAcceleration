"""Aggregate only actions that were actually observed on each tree.

Never interpolate timings between workloads or assume a user action frequency.
"""
from collections import defaultdict
import csv
import json
import sys
from bench_v10_profile import OUT, save
from bench_v10_pairs import stats

ADDITIVE=("ms","cpu_ms","cycles","allocations","bytes","parent","sibling",
          "child","text","state","writes","inserts")
PEAK=("private","rss","handles","gui")
NAV={"first","navigate","sameParent","rename","repeat","revisit"}

def collect(name):
    folder=OUT/name
    with (folder/"data.csv").open("r",encoding="utf-8-sig",newline="") as src:
        buckets=defaultdict(list)
        for row in csv.DictReader(src):
            buckets[tuple(row[field] for field in ("scenario","n","width","pair","arm"))].append(row)
    data=[]
    for group,rows in buckets.items():
        total=dict.fromkeys(ADDITIVE+PEAK,0)
        visited=0
        assert rows[-1]["op"]=="buildToFirst"
        for row in rows:
            op=row["op"]
            if op not in NAV and op not in ("build","sort","probe"):
                continue
            for key in ADDITIVE:
                total[key]+=float(row[key])
            for key in PEAK:
                total[key]=max(total[key],int(row[key]))
            if op in NAV:
                visited+=1
                if visited in (1,5,20,100,200):
                    if visited==1:
                        assert abs(total["ms"]-float(rows[-1]["ms"]))<0.0001
                    data.append({**row,**total,"op":"through"+str(visited)})
        assert visited==200,group
        assert sum(r["op"]=="build" for r in rows)==1
    save(folder/"session-data.csv",data)
    save(folder/"session-summary.csv",stats(data))
    print(name,len(buckets),"trials",len(data),"observed prefixes")

if __name__=="__main__":
    for name in sys.argv[1:]:
        collect(name)
