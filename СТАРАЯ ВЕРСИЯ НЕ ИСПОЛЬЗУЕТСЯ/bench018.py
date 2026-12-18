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

import acceleration018 as v18
from acceleration018 import HOME, DLL
import suite17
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


def run(folder,variant,modules,fixture,workers=2):
    args=[sys.executable,"-B","-X","utf8",bench17.ROOT/"live17.py",folder,fixture,variant,
          "--dll",DLL,"--backend","legacy","--workflow018","--workers",str(workers),"--modules",*modules]
    return subprocess.run(args,cwd=bench17.ROOT).returncode


def pilot(folder,pairs,fixture,attempts=3,wait=90,workers=2):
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
                v18.confirmed()
                ret=run(f,variant,modules,fixture,workers)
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
    workflows=[]
    for number,(a,b) in enumerate(pairs,1):
        stock,trial=read(folder/a),read(folder/b)
        checks=compare_actions(stock,trial)
        if trial['library']!=bench17.digest(DLL):raise ValueError("changed library")
        if number==1:
            fixture=stock['digest']
            workers=trial.get("workers",2)
        if trial.get("workers",2)!=workers:raise ValueError("mixed worker settings")
        if stock['digest']!=fixture:raise ValueError("different fixture")
        for run in (stock,trial):
            ids={(s['process']['pid'],s['process']['created']) for s in run['samples']}
            if len(ids)!=1 or ids&seen:raise ValueError("repeated process")
            seen.update(ids)
        log=(folder/b/'events.csv').read_text(encoding='utf8')
        verify_opening(log)
        if "endToEnd" in stock and "endToEnd" in trial:
            workflows.append((stock["endToEnd"],trial["endToEnd"]))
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
            cycles=[cycles_a,cycles_b],slower=candidate>original or tails[1]>tails[0]))
    workflow=distribution(workflows) if len(workflows)==len(pairs) else None
    result=dict(status='Preview',automatic=False,workers=workers,workflow=workflow,library=bench17.digest(DLL),fixture=fixture,
                no_observed_slowdown=bool(workflow and not workflow["slower"] and
                                         not any(s['slower'] for s in stats)),windows=stats)
    (folder/'summary.json').write_text(json.dumps(result,indent=2),encoding='utf8')
    for s in stats:print(f"{s['name']} {s['original']:.3f} -> {s['trial']:.3f} s ({s['median_delta_pct']:+.1f}%) {s['wins']}/{s['pairs']}")
    return result



def replay(folder, widths, samples):
    from snapshot018 import Cache, extract
    if 12 in widths:
        v18.confirmed()
        if host_events(300_000):
            raise RuntimeError("unstable host")
    exe = HOME/"bin/replay018.exe"
    src = Path(os.getenv("SC2_RESEARCH", r"E:\SK2\Decompilator Blizzards\IDA\SC2Editor-RecoveredCpp\Shared\Research"))
    folder.mkdir(parents=True, exist_ok=False)
    cache = Cache(folder/"snapshots.db")
    files, maps = [], []
    try:
        for name in suite17.MAPS:
            f = suite17.FIXTURES/(name+".SC2Map")
            before = bench17.digest(f)
            dest = folder/(name+".tsv")
            data = extract(f, cache, dest)
            data["sha256"] = before
            if before != bench17.digest(f):
                raise ValueError("map changed")
            files.append(dest)
            maps.append(data)
    finally:
        cache.close()
    # Read disk in a fresh cache, verify the replay byte stream before timing.
    cache = Cache(folder/"snapshots.db")
    try:
        for f, m in zip(files, maps):
            expected = bench17.digest(f)
            again = extract(suite17.FIXTURES/(m["name"]+".SC2Map"),cache,f)
            if not again["hit"] or bench17.digest(f)!=expected:
                raise ValueError("persistent cache mismatch")
    finally:
        cache.close()
    runs = []
    build = bench17.digest(exe)
    for i in range(samples):
        for n in (list(reversed(widths)) if i%2 else widths):
            if n==12:
                require_stable(folder)
            if bench17.digest(exe)!=build:
                raise ValueError("replay changed")
            env = os.environ.copy()
            env.pop("SC2_REPLAY_TRIAL_FIRST",None)
            if i%2:env["SC2_REPLAY_TRIAL_FIRST"]="1"
            task = subprocess.run([exe,str(n),src/"instances597.csv",*files],
                                  capture_output=True, env=env, timeout=60, creationflags=subprocess.CREATE_NO_WINDOW)
            (folder/f"cpu-{n}-{i}.log").write_bytes(task.stdout+task.stderr)
            task.check_returncode()
            if n==12:
                require_stable(folder,60)
            rows = list(csv.reader(task.stdout.decode().splitlines()))
            if len(rows)!=7 or rows[-1][:2]!=["pool",str(n)]:
                raise ValueError("partial replay")
            measures = {}
            for name, row in zip(("P597",*suite17.MAPS,"paths6720","paths10142"),rows[:-1]):
                measures[name] = [float(row[3]),float(row[-1])]
            runs.append(dict(workers=n, sample=i, trial_first=bool(i%2), ms=measures, pool=list(map(int,rows[-1][2:]))))
    medians = {}
    for n in widths:
        values = [r["ms"] for r in runs if r["workers"]==n]
        medians[n] = {k:[round(statistics.median(v[k][i] for v in values),4) for i in (0,1)] for k in values[0]}
        print(n, medians[n])
    result = dict(kind="offline", build=build, maps=maps, runs=runs, median_ms=medians,
                  inputs={s:bench17.digest(src/s) for s in ("instances597.csv","objects594.hpp","data_path.cpp")})
    (folder/"replay.json").write_text(json.dumps(result,indent=2),encoding="utf8")


def distribution(values):
    import math
    if not values or not all(len(pair)==2 and all(math.isfinite(x) and 0<x<3600 for x in pair) for pair in values):
        raise ValueError("invalid duration")
    arms=list(zip(*values))
    a,b=map(statistics.median,arms)
    x,y=map(bench17.percentile,arms)
    return dict(pairs=len(values),median=[a,b],p95=[x,y],ratio=a/b,slower=b>a or y>x)


def score(groups):
    failures,missing,ratios,rows=[],[],{},[]
    for name in suite17.SCENARIOS:
        speeds=[]
        for fixture in suite17.MAPS:
            pairs=groups.get((fixture,name),[])
            if len(pairs)<20:
                missing.append([fixture,name,len(pairs)])
            if not pairs:
                continue
            for window in pairs[0]:
                stats=distribution([pair[window] for pair in pairs])
                rows.append(dict(map=fixture,target=name,window=window,**stats))
                if window==name:
                    speeds.append(stats['ratio'])
                if stats['slower']:
                    failures.append([fixture,name,window])
        if len(speeds)==3:
            ratios[name]=statistics.median(speeds)
            if ratios[name]<2:
                failures.append([name,"<2x"])
    return dict(rows=rows,failed=failures,missing=missing,ratios=ratios)


def activated(name,log,features,ticks=None):
    from foreground17 import activation
    if not activation(name,log) or any(t in log for t in ("captions18-fallback","pages18-fallback","phase18-","grid17-confirm-us","tree17-insert-fallback")):
        return False
    if ticks is not None:
        start,end=ticks
        if not 0<start<=end:return False
        log="\n".join(line for line in log.splitlines() if line.split(",",1)[0].isdigit()
                      and start<=int(line.split(",",1)[0])<=end)
    def positive(label, both=False):
        for row in csv.reader(log.splitlines()):
            if len(row)==4 and row[1]==label and int(row[2])+(int(row[3]) if both else 0)>0:
                return True
        return False
    if name in ("UI","Triggers"):
        prefix="trigger" if name=="Triggers" else "layout"
        if "tree-params" in features and not positive(prefix+"18-param",True):
            return False
        if "tree-pages" in features and not positive(prefix+"18-pages"):
            return False
        if "captions" in features and not positive(prefix+"18-captions"):
            return False
        return positive(prefix+"18-read",True)
    if "data-snapshot" in features and not positive("display18-queued"):
        return False
    if name in ("Models","Actors"):
        return (positive("visible17-hits",True) or positive("grid16-repeat",True)
                or positive("grid16-rect",True))
    return positive("data18-font")


OTHER=("Effects","Abilities","Behaviors","Weapons","Validators","Units","Import","AI",
       "Overview Manager","Cutscenes","Terrain","Browse","File/Open","XML View","Table View")


def extra_windows(maps):
    # A signed-off boolean cannot hide a slower peripheral window.
    for fixture in suite17.MAPS:
        windows=maps.get(fixture,{})
        if not set(OTHER)<=set(windows):
            return False
        for pairs in windows.values():
            if len(pairs)<20 or distribution(pairs)["slower"]:
                return False
    return True


def gate(folder):
    spec=json.loads((folder/"suite.json").read_text(encoding="utf8"))
    variant=spec["variant"]
    build=bench17.digest(DLL)
    workers=spec["workers"]
    features=variant.split("+")[1:]
    if (not variant.startswith("v018+") or not set(features)<=set(v18.FEATURES)
            or not {"layout-tree","trigger-tree","data-visible"}<=set(features)
            or workers not in v18.WIDTHS or not 1<=spec["pairs"]<=1000):
        raise ValueError("invalid suite")
    rejected=[]
    if spec["build"]!=build or (folder/"excluded-system.json").exists():
        rejected.append("changed build or host events")
    primary=spec.get("primary") is True
    seen=set()
    groups={}
    for fixture in suite17.MAPS:
        stamp=bench17.digest(suite17.FIXTURES/(fixture+".SC2Map"))
        for name in suite17.SCENARIOS:
            for i in range(spec["pairs"]):
                d=folder/fixture/name/str(i)
                if not d.exists():
                    continue
                try:
                    left,right=read(d/"a"),read(d/"b")
                    if (left["variant"]=="original")!=(i%2==0):
                        raise ValueError("order")
                    a,b=(right,left) if i%2 else (left,right)
                    if b.get("workers")!=workers or a.get("workers",0)!=0:
                        raise ValueError("worker mix")
                    log=(d/("a" if i%2 else "b")/"events.csv").read_text(encoding="utf8")
                    if not activated(name,log,features,b["samples"][-1]["action_ticks"]):
                        raise ValueError("inactive fast path or diagnostic")
                    suite17.check_pair(a,b,bench17.validate,seen,stamp,name,build,variant,primary)
                    pair={x["name"]:(x["seconds"],y["seconds"]) for x,y in zip(a["samples"],b["samples"])}
                    pair["workflow"]=(a["endToEnd"],b["endToEnd"])
                    groups.setdefault((fixture,name),[]).append(pair)
                except (OSError,ValueError,TypeError,KeyError,IndexError) as err:
                    rejected.append([fixture,name,i,str(err)])
    report=score(groups)
    proof=folder/"checks.json"
    hashes=json.loads(proof.read_text(encoding="utf8")) if proof.exists() else {}
    def proved(key):
        f=folder/(key+".json")
        if not f.is_file() or hashes.get(key)!=bench17.digest(f):
            return False
        data=json.loads(f.read_text(encoding="utf8"))
        if (data.get("passed") is not True or data.get("build")!=build
                or data.get("variant")!=variant or data.get("workers")!=workers):
            return False
        if key=="other_windows_median_and_p95":
            return extra_windows(data.get("maps",{}))
        if key=="individual_features":
            results=data.get("features",{})
            for feature in features:
                rows=results.get(feature,{}).get("maps",{})
                if not extra_windows(rows):
                    return False
                if any(not set(suite17.SCENARIOS).union({"Text","workflow"})<=set(rows[m])
                       for m in suite17.MAPS):
                    return False
            return True
        return True
    required=("editing_xml","undo_redo","save_reopen","memory","hangs","cache_limits",
              "warm_repeat","graphics","other_windows_median_and_p95","individual_features")
    pending=[x for x in required if not proved(x)]
    passed=primary and not (rejected or report["failed"] or report["missing"] or pending)
    report.update(status="Eligible" if passed else "Preview",primary=primary,automatic=False,
                  workers=workers,variant=variant,build=build,pending=pending,rejected=rejected)
    (folder/"gate.json").write_text(json.dumps(report,indent=2),encoding="utf8")
    print(report["status"],report["ratios"],"missing",len(report["missing"]),"rejected",len(rejected))
    return 0 if passed else 1


def launch(folder,args,env):
    v18.confirmed()
    require_stable(folder)
    t=time.monotonic()
    try:
        subprocess.run([sys.executable,"-B","-X","utf8",*args],cwd=bench17.ROOT,env=env,check=True)
    finally:
        require_stable(folder,time.monotonic()-t)


def suite(opts):
    v18.confirmed()
    if opts.primary and opts.pairs<20:
        raise ValueError("primary needs at least 20 pairs")
    if opts.primary:
        from foreground17 import last_input
        idle=last_input()
    folder=opts.folder
    features=opts.enable or v18.BASE
    v18.settings(features,opts.workers)
    variant="v018+"+"+".join(features)
    folder.mkdir(parents=True,exist_ok=False)
    spec=dict(build=bench17.digest(DLL),variant=variant,pairs=opts.pairs,
              primary=opts.primary,workers=opts.workers)
    (folder/"suite.json").write_text(json.dumps(spec,indent=2),encoding="utf8")
    for i in range(opts.pairs):
        for fixture in suite17.MAPS:
            for name in suite17.SCENARIOS:
                for side,arm in zip(("a","b"),((variant,"original") if i%2 else ("original",variant))):
                    if bench17.digest(DLL)!=spec["build"]:
                        raise ValueError("changed DLL")
                    d=folder/fixture/name/str(i)/side
                    path=suite17.FIXTURES/(fixture+".SC2Map")
                    if opts.primary:
                        if last_input()!=idle:
                            raise RuntimeError("user input")
                        args=["foreground17.py",d,path,arm,name,str(idle),str(opts.workers)]
                    else:
                        args=["live17.py",d,path,arm,"--dll",DLL,"--backend","legacy",
                              "--scenario",name,"--workers",str(opts.workers)]
                    launch(folder,args,os.environ.copy())
    return gate(folder)


def compare(folders):
    results=[]
    for folder in folders:
        if (folder/"suite.json").is_file():
            gate(folder)
            data=json.loads((folder/"gate.json").read_text(encoding="utf8"))
            results.append((folder,"suite",data["workers"],data["variant"],data["rows"]))
        else:
            data=review(folder)
            results.append((folder,data["fixture"],data["workers"],VARIANT,
                            [dict(map=data["fixture"][:8],target=x["name"],window=x["name"],
                                  ratio=x["ratio"],slower=x["slower"],pairs=x["pairs"]) for x in data["windows"]]))
    if len({r[1] for r in results})!=1:
        raise ValueError("incompatible experiments")
    failed=False
    for folder,_,workers,variant,rows in results:
        print(folder,variant,workers)
        for row in rows:
            if row["slower"] or row["window"]==row["target"]:
                print(row["map"],row["target"],row["window"],row["pairs"],
                      round(row["ratio"],3),"regression" if row["slower"] else "ok")
        failed |= not rows or any(row["slower"] for row in rows)
    return int(failed)


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("action",choices=("startup-workers","startup","run","review","replay","profile","suite","gate","compare"))
    parser.add_argument("folder",type=Path)
    parser.add_argument("--against",type=Path,nargs="+")
    parser.add_argument("--workers",type=int,choices=v18.WIDTHS,default=2)
    parser.add_argument("--sweep",type=int,choices=v18.WIDTHS,nargs="+")
    parser.add_argument("--pairs",type=int,default=3)
    parser.add_argument("--map",type=Path,default=bench17.DUST)
    parser.add_argument("--scenario",choices=suite17.SCENARIOS)
    parser.add_argument("--enable",nargs="+",choices=v18.FEATURES)
    parser.add_argument("--primary",action="store_true")
    parser.add_argument("--original",action="store_true")
    opts=parser.parse_args()
    opts.folder=opts.folder.resolve()
    if not 1<=opts.pairs<=1000:
        parser.error("invalid sample count")
    if opts.action=="startup-workers":
        from replay_startup018 import worker_replay
        worker_replay(opts.folder,opts.pairs)
        return 0
    if opts.action=="startup":
        from replay_startup018 import run as startup_replay
        startup_replay(opts.folder,opts.pairs,DLL)
        return 0
    if opts.action=="replay":
        replay(opts.folder,list(dict.fromkeys(opts.sweep or [opts.workers])),opts.pairs)
        return 0
    if opts.action=="compare":
        return compare([opts.folder,*(opts.against or [])])
    if opts.action=="gate":
        return gate(opts.folder)
    if opts.action=="suite":
        return suite(opts)
    if opts.action=="profile":
        if not opts.scenario:
            parser.error("choose --scenario")
        v18.confirmed()
        opts.folder.mkdir(parents=True,exist_ok=False)
        arm="original" if opts.original else "v018+"+"+".join(opts.enable or v18.BASE)
        launch(opts.folder,["live17.py",opts.folder/"run",opts.map.resolve(),arm,"--dll",DLL,
               "--scenario",opts.scenario,"--etw","--backend","legacy","--workers",str(opts.workers)],os.environ.copy())
        return 0
    if opts.action=="run":
        if opts.enable or opts.primary or opts.original:
            parser.error("run is the fixed isolated pilot. Use suite for selectable candidates")
        v18.confirmed()
        if len(pilot(opts.folder,opts.pairs,opts.map.resolve(strict=True),workers=opts.workers))!=opts.pairs:
            raise SystemExit("incomplete series")
    return int(not review(opts.folder)["no_observed_slowdown"])


if __name__=="__main__":
    sys.exit(main())
