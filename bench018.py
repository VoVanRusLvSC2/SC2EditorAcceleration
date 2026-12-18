"""0.18 isolated first-use pilot. Use only a newly started Toolkit Editor."""
import argparse
import csv
import json
import os
from pathlib import Path
import statistics
import subprocess
import sys
import time

import bench17
from load16 import Background

HOME=Path(os.environ.get("SC2_V18_HOME",r"L:\SC2_Acceleration\P279\0.18"))
DLL=HOME/"bin/SC2EditorCatalog018.dll"
NAMES=("Triggers","UI","Data")
VARIANT="v018+layout-tree+trigger-tree+data-visible+priority"


def read(path):
    return json.loads((path/"run.json").read_text(encoding="utf8"))


def host_events(window_ms):
    """Read only event identifiers. Never store event payloads or user information."""
    import win32evtlog as ev
    import xml.etree.ElementTree as xml
    window_ms=max(1,int(window_ms))
    filters=[]
    for provider,code in (("Display",4101),("Microsoft-Windows-Kernel-Power",41),
                          ("Microsoft-Windows-Kernel-Processor-Power",37)):
        filters.append(f"(Provider[@Name='{provider}'] and EventID={code})")
    query=f"*[System[TimeCreated[timediff(@SystemTime) <= {window_ms}] and ({' or '.join(filters)})]]"
    stream=ev.EvtQuery('System',ev.EvtQueryChannelPath|ev.EvtQueryReverseDirection,query)
    records=set()
    while True:
        batch=ev.EvtNext(stream,32)
        if not batch:break
        for event in batch:
            elem=xml.fromstring(ev.EvtRender(event,ev.EvtRenderEventXml))
            records.add(int(elem.findtext('./{*}System/{*}EventID')))
    return sorted(records)


def require_stable(folder,elapsed=0):
    # Lab-only exclusion, never called when launching a user's editor.
    events=host_events(max(300_000,int(1000*elapsed)+1000))
    if events:
        (folder/'excluded-system.json').write_text(json.dumps(events),encoding="utf8")
        raise RuntimeError(f"unscored system events {events}, stopping the series")


def run(folder,variant,modules,fixture):
    args=[sys.executable,"-B","-X","utf8",bench17.ROOT/"live17.py",folder,fixture,variant,
          "--dll",DLL,"--backend","legacy","--workflow018","--modules",*modules]
    return subprocess.run(args,cwd=bench17.ROOT).returncode


def pilot(folder,pairs,fixture,attempts=3,wait=90):
    folder.mkdir(parents=True,exist_ok=False)
    before=bench17.digest(DLL)
    paths=[]
    for i in range(pairs):
        modules=list(NAMES[i%3:]+NAMES[:i%3])
        pair=[]
        for trial in ((True,False) if i%2 else (False,True)):
            variant=VARIANT if trial else "original"
            for attempt in range(attempts):
                stop=time.monotonic()+wait
                while True:
                    load=Background()
                    load.before()
                    if not load.failure and load.samples[0]<=20:break
                    if time.monotonic()>=stop:
                        print("CPU busy, retaining completed pairs",flush=True)
                        return paths
                    time.sleep(3)
                f=folder/f'{i+1:02d}-{"trial" if trial else "stock"}-{attempt+1}'
                if bench17.digest(DLL)!=before:raise ValueError("DLL changed")
                print(f,modules,flush=True)
                require_stable(folder)
                started=time.monotonic()
                ret=run(f,variant,modules,fixture)
                require_stable(folder,time.monotonic()-started)
                data=read(f)
                if ret==0 and data["valid"]:
                    pair.append(f)
                    break
                if data.get("error") not in (None,"background CPU") or not data["load"] or max(data["load"])<=25:
                    raise RuntimeError("workflow failure in "+str(f))
                print("excluded CPU",data["load"],flush=True)
            else:return paths
        stock,trial=sorted(pair,key=lambda p:read(p)["variant"]!="original")
        if bench17.compare([stock,trial],folder/f"check{i+1}"):
            raise ValueError("control evidence differs")
        paths.append([stock.name,trial.name])
        (folder/"pairs.json").write_text(json.dumps(paths,indent=2),encoding="utf8")
    return paths


def compare_actions(stock,trial):
    bench17.validate(stock,trial)
    if (trial['variant']!=VARIANT or trial['desktop']!='isolated-legacy' or
        sorted(trial['modules'])!=sorted(NAMES)):
        raise ValueError("unexpected variant or workflow")
    checks={}
    for i,(a,b) in enumerate(zip(stock['samples'][1:],trial['samples'][1:]),2):
        name=a['name']
        if (name not in NAMES or a['check']!='priority-action' or
            min(a.get('cycles',0),b.get('cycles',0))<=0):
            raise ValueError("missing first action or cycle counter")
        checks[name]=(a['seconds'],b['seconds'],stock['load'][i],trial['load'][i],
                      a['cycles']/1e9,b['cycles']/1e9)
    if set(checks)!=set(NAMES):raise ValueError("missing module")
    return checks


def verify_opening(log):
    for label in ('trigger17-built','layout17-built','grid16-attached'):
        if label+',' not in log:raise ValueError("not activated "+label)
    if any(label in log for label in ('visible17-mismatch','scene-failure','scene-eager')):
        raise ValueError("control fallback or mismatch")
    hits={}
    for row in csv.reader(log.splitlines()):
        if len(row)!=4:continue
        _,label,n,count=row
        if label in ("trigger18-read","layout18-read","data18-font"):
            hits[label]=hits.get(label,0)+int(n)+(int(count) if label!="data18-font" else 0)
    if any(hits.get(k,0)<=0 for k in ("trigger18-read","layout18-read","data18-font")):
        raise ValueError("unverified 0.18 fast paths")
    return hits


def review(folder):
    if (folder/'excluded-system.json').exists():raise ValueError("system events invalidate this series")
    pairs=json.loads((folder/"pairs.json").read_text(encoding="utf8"))
    seen=set()
    rows=[]
    for number,(a,b) in enumerate(pairs,1):
        stock,trial=read(folder/a),read(folder/b)
        checks=compare_actions(stock,trial)
        if trial['library']!=bench17.digest(DLL):raise ValueError("changed library")
        if number==1:
            fixture=stock['digest']
        if stock['digest']!=fixture:raise ValueError("different fixture")
        for run in (stock,trial):
            ids={(s['process']['pid'],s['process']['created']) for s in run['samples']}
            if len(ids)!=1 or ids&seen:raise ValueError("repeated process")
            seen.update(ids)
        log=(folder/b/'events.csv').read_text(encoding='utf8')
        verify_opening(log)
        for name,metrics in checks.items():
            rows.append([number,name,stock['modules'].index(name)+1,*metrics])
    if not rows:raise ValueError("no measurements")
    with (folder/'windows.csv').open('w',encoding='utf-8-sig',newline='') as f:
        writer=csv.writer(f)
        writer.writerow(['pair','window','position','original_s','trial_s','background_stock','background_trial',
                         'Gcycles_stock','Gcycles_trial'])
        writer.writerows(rows)
    stats=[]
    for name in NAMES:
        segment=[r[3:] for r in rows if r[1]==name]
        original,candidate,left,right,cycles_a,cycles_b=map(statistics.median,zip(*segment))
        tails=[bench17.percentile([r[i] for r in segment]) for i in [0,1]]
        # Include every valid pair, even when the candidate lost or load differs.
        stats.append(dict(name=name,pairs=len(segment),wins=sum(r[1]<r[0] for r in segment),
            original=original,trial=candidate,ratio=original/candidate,
            median_delta_pct=100*(candidate/original-1),p95_original=tails[0],p95_trial=tails[1],
            background=[left,right],max_background_difference=max(abs(r[3]-r[2]) for r in segment),
            cycles=[cycles_a,cycles_b],slower=any(r[1]>r[0] for r in segment)))
    result=dict(status='Preview',automatic=False,library=bench17.digest(DLL),fixture=fixture,
                no_observed_slowdown=not any(s['slower'] for s in stats),windows=stats)
    (folder/'summary.json').write_text(json.dumps(result,indent=2),encoding='utf8')
    for s in stats:print(f"{s['name']} {s['original']:.3f} -> {s['trial']:.3f} s ({s['median_delta_pct']:+.1f}%) {s['wins']}/{s['pairs']}")
    return result


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("action",choices=("run","review"))
    parser.add_argument("folder",type=Path)
    parser.add_argument("--pairs",type=int,default=3)
    parser.add_argument("--map",type=Path,default=bench17.DUST)
    opts=parser.parse_args()
    if opts.action=="run":
        if opts.pairs<1:parser.error("--pairs must be positive")
        if len(pilot(opts.folder,opts.pairs,opts.map.resolve(strict=True)))!=opts.pairs:
            raise SystemExit("incomplete series")
    result=review(opts.folder)
    if not result["no_observed_slowdown"]:
        raise SystemExit("Preview: at least one action was slower")
