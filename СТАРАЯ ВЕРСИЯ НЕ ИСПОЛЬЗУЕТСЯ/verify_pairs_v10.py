"""Read-only, standard library audit of paired V10 CSV results. Never starts SC2."""
import argparse
import csv
from collections import defaultdict
import hashlib
import json
import math
from pathlib import Path
from statistics import median

def rows(path):
    with path.open(encoding="utf-8-sig",newline="") as src:
        yield from csv.DictReader(src)

def require(condition,*context):
    if not condition:
        raise ValueError(context)

def audit(folder,prefix=""):
    data,report=[folder/(prefix+spec+".csv") for spec in ("data","summary")]
    group=lambda r:(r["scenario"],int(r["n"]),int(r["width"]))
    reference={}
    for r in rows(report):
        key=group(r),r["op"]
        require(key not in reference,folder,"duplicate summary",key)
        reference[key]=r
    require(reference,folder,"empty report")
    metrics={op for _,op in reference}
    values=defaultdict(lambda:defaultdict(lambda:[[],[]]))
    alternating=set()
    for r in rows(data):
        g=group(r)
        p,s,a=(int(r[k]) for k in ("pair","slot","arm"))
        require(p>=0 and a in (0,1) and s in (0,1),folder,g,p,s,a)
        alternating.add((p+s+a)%2)
        # Stub launch receipts carry an overall event label "python".
        # Their report expands each distinct timestamp into its own row.
        single="op" in r and r["op"]!="python"
        for k in ([r["op"]] if single else metrics):
            v=r["ms" if single else k]
            if v=="":continue
            t=float(v)
            require(t>=0 and math.isfinite(t),folder,g,k,p,t)
            identity=tuple(r.get(field) for field in ("sequence","hash","event","route","digest","search","rows","result"))
            values[g,k][p][a].append((identity,t))
    require(len(alternating)==1,folder,"order did not alternate")
    require(values.keys()==reference.keys(),folder,"different keys",values.keys()^reference.keys())
    events=0
    for key,pairs in values.items():
        row=reference[key]
        require(set(pairs)==set(range(int(row["pairs"]))),folder,key,"missing pair")
        by_arm=[[],[]]
        totals=[[],[]]
        for p,(left,right) in pairs.items():
            require(left and [x for x,t in left]==[x for x,t in right],folder,key,p,"mixed actions or result")
            for side,batch in enumerate((left,right)):
                times=[t for x,t in batch]
                by_arm[side].append(median(times))
                totals[side].extend(times)
        count=len(totals[0])
        events+=2*count
        require(count==int(row["events"]),folder,key,"event count")
        saved=[a-b for a,b in zip(*by_arm)]
        center=median(saved)
        percent=[100*delta/a for delta,a in zip(saved,by_arm[0]) if a>0]
        expected=dict(ms_saved=center,mad_ms=median(abs(t-center) for t in saved),
                      wins=sum(t>0 for t in saved),min_saved=min(saved),max_saved=max(saved))
        if percent:expected["saved_pct"]=round(median(percent),3)
        for i,col in enumerate(("a","b")):
            expected[col+"_ms"]=median(by_arm[i])
            expected[col+"_p95"]=sorted(totals[i])[(95*count+99)//100-1]
        for field,v in expected.items():
            require(math.isclose(float(row[field]),v,rel_tol=1e-10,abs_tol=1e-10),
                    folder,key,field,row[field],v)
    sha=lambda f:hashlib.sha256(f.read_bytes()).hexdigest()
    return dict(name=folder.name,series=prefix or "raw",measures=len(reference),values=events,
                sha256={data.name:sha(data),report.name:sha(report)})

def check(root,names):
    for name in names:
        folder=root/name
        yield audit(folder)
        if (folder/"session-summary.csv").exists():yield audit(folder,"session-")

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("names",nargs="*")
    parser.add_argument("--root",type=Path,default=Path(__file__).parent/"evidence-v10")
    args=parser.parse_args()
    names=args.names or json.loads((args.root/"final-series.json").read_text("utf8"))
    results=list(check(args.root,names))
    if not args.names:
        # Validate the archived inputs as well as recalculating the statistics.
        archived=json.loads((args.root/"verified.json").read_text("utf8"))
        require(archived["series"]==results,"different source tables or checksums")
        combined=Path(__file__).parent/"V10_RESULTS.csv"
        public=list(rows(combined))
        from collections import Counter
        def normalized(r):
            return tuple(sorted((k,v) for k,v in r.items() if v))
        actual=Counter(normalized(r) for r in public)
        expected=Counter()
        for item in results:
            source=Path(item["name"])/("summary.csv" if item["series"]=="raw" else "session-summary.csv")
            for r in rows(args.root/source):
                expected[normalized(dict(series=item["name"],source="evidence-v10/"+source.as_posix(),**r))]+=1
        require(actual==expected,"combined CSV does not match the paired summaries")
        print("Verified source checksums and",len(public),"published records")
    print("Verified",len(results),"tables,",sum(x["measures"] for x in results),
          "rows,",sum(x["values"] for x in results),"timing values including aggregates")
