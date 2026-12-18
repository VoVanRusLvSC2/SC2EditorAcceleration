"""Fresh-process priority runs. Gate a single DLL, protocol and feature configuration."""
import json
from pathlib import Path
from statistics import median
import subprocess
import sys
import time
from acceleration17 import HOME,DLL,FEATURES,settings
from priority17 import SCENARIOS
import math

MAPS=("DustlineJunction","NightfallEvacuation","DangerZone")
ROOT=Path(__file__).resolve().parent
FIXTURES=ROOT.parent/".work/fixtures"
CANDIDATE="v17+data-labels+data-visible+layout-tree+trigger-tree"
PROOFS=("other_p95","editing_xml","undo_redo","save_reopen","memory","hangs","cache_limits","warm_repeat")


def check_pair(left,right,validate,seen,fixture,scenario,build,variant,primary):
    a,b=(left,right) if left["variant"]=="original" else (right,left)
    validate(a,b)
    if a["digest"]!=fixture or a.get("scenario")!=scenario or b["variant"]!=variant or b["library"]!=build:
        raise ValueError("different fixture, scenario, features or binary")
    if primary:
        if any(not (0<r.get('endToEnd',0)<3600 and math.isfinite(r['endToEnd']) and r['endToEnd']+.01>=sum(s['seconds'] for s in r['samples'])) for r in (a,b)):
            raise ValueError('incomplete elapsed time')
        if not a.get("orderedContent") or a["orderedContent"]!=b.get("orderedContent"):
            raise ValueError("different full content")
        if a["desktop"]!="primary" or not b.get("activated"):raise ValueError("primary confirmation missing")
        version="0.18" if variant.startswith("v018+") else "V17"
        if a["cache"]!=f"empty {version} / OS unmanaged":raise ValueError("missing cold start")
        for r in (a,b):
            display=r["samples"][-1].get("presentation")
            if not display or not display["visible"] or not display["focused"]:
                raise ValueError("unverified display")
        if a["samples"][-1]["presentation"]!=b["samples"][-1]["presentation"]:
            raise ValueError("different display")
    identities=set()
    for r in (a,b):
        ids={(s["process"]["pid"],s["process"]["created"]) for s in r["samples"]}
        if len(ids)!=1 or ids & (seen|identities):raise ValueError("reused process")
        identities.update(ids)
    seen.update(identities)
    return [(r["samples"][-1]["seconds"],r.get("endToEnd",sum(s["seconds"] for s in r["samples"]))) for r in (a,b)]


def score(pairs,minimum=20):
    medians={}
    missing=[]
    failures=[]
    rows=[]
    for scenario in SCENARIOS:
        ratios=[]
        for name in MAPS:
            samples=pairs.get((scenario,name),[])
            if len(samples)<minimum:missing.append((scenario,name,len(samples)))
            if not samples:continue
            base,trial,start,end=[median(p[i][j] for p in samples) for j in (0,1) for i in (0,1)]
            ratio=base/trial
            ratios.append(ratio)
            rows.append([scenario,name,len(samples),base,trial,ratio,start,end])
            if trial>1.05*base or end>1.05*start:failures.append([scenario,name,"regression"])
        if len(ratios)==3:
            medians[scenario]=median(ratios)
            if medians[scenario]<2:failures.append([scenario,"<2x"])
    return dict(medians=medians,missing=missing,failed=failures,rows=rows)


def audit(folder,validate,digest,primary=True):
    info=json.loads((folder/"suite.json").read_text(encoding="utf8"))
    seen=set()
    pairs={}
    rejected=[]
    build=digest(DLL)
    if primary and info.get("primary") is not True:rejected.append("isolated suite")
    if not info["variant"].startswith("v17+"):raise ValueError("invalid experiment")
    settings(info["variant"].split("+")[1:])
    if info["build"]!=build:rejected.append("DLL changed")
    for name in MAPS:
        fixture=digest(FIXTURES/(name+".SC2Map"))
        for scenario in SCENARIOS:
            for i in range(info["pairs"]):
                d=folder/name/scenario/str(i)
                if not d.exists():continue
                try:
                    left,right=[json.loads((d/k/"run.json").read_text(encoding="utf8")) for k in ("a","b")]
                    if (left["variant"]=="original")!=(i%2==0):raise ValueError("order")
                    if primary:
                        from foreground17 import activation
                        run=d/("b" if i%2==0 else "a")
                        if not activation(scenario,(run/"events.csv").read_text(encoding="utf8")):
                            raise ValueError("activation missing or fallback")
                    pair=check_pair(left,right,validate,seen,fixture,scenario,build,info["variant"],primary)
                    pairs.setdefault((scenario,name),[]).append(pair)
                except (ValueError,OSError,KeyError,IndexError,TypeError) as err:
                    rejected.append([name,scenario,i,str(err)])
    report=score(pairs)
    report["rejected"]=rejected
    report["primary"]=primary
    proofs=folder/"checks.json"
    checks=json.loads(proofs.read_text(encoding="utf8")) if proofs.is_file() else {}
    def proved(key):
        if checks.get("build")!=build or checks.get("variant")!=info["variant"]:return False
        path=folder/(key+".json")
        if not path.is_file() or checks.get(key)!=digest(path):return False
        value=json.loads(path.read_text(encoding="utf8"))
        return value.get("passed") is True and value.get("build")==build and value.get("variant")==info["variant"]
    report["pending"]=[key for key in PROOFS if not proved(key)]
    passed=primary and not any(report[k] for k in ("failed","missing","pending","rejected"))
    report["status"]="Eligible" if passed else "Preview"
    (folder/"gate.json").write_text(json.dumps(report,indent=2,ensure_ascii=False),encoding="utf8")
    print(report["status"],"missing",len(report["missing"]),"rejected",len(rejected),
          "failures",report["failed"],"pending",report["pending"],folder)
    return 0 if passed else 1


def gate(opts,validate,digest):
    folder=opts.folder
    if not folder:
        choices=sorted((HOME/"suites").glob("*/suite.json"))
        if not choices:
            print("Preview · нет полных серий. Требуются 20 пар для каждого из 15 сочетаний карты и действия.")
            return 1
        folder=choices[-1].parent
    return audit(folder,validate,digest)


def run(opts,validate,digest):
    if not opts.cold or not opts.pairs or opts.scenario or opts.modules is not None or any(
        (opts.etw,opts.browse,opts.reopen,opts.actions)):
        raise ValueError("use --suite priority --cold --pairs N without additional actions")
    variant=CANDIDATE if opts.variant=="original" else opts.variant
    if not variant.startswith("v17+") or not set(variant.split("+")[1:])<=set(FEATURES):
        raise ValueError("unknown candidate")
    settings(variant.split("+")[1:])
    if opts.primary and opts.backend!="legacy":raise ValueError("primary always uses the installed renderer")
    if opts.primary and opts.pairs<20:raise ValueError("use 20 or more primary pairs")
    if opts.primary:
        from foreground17 import last_input
        idle=last_input()
    folder=HOME/"suites"/time.strftime("%Y%m%d-%H%M%S")
    folder.mkdir(parents=True)
    spec=dict(build=digest(DLL),variant=variant,primary=opts.primary,pairs=opts.pairs)
    (folder/"suite.json").write_text(json.dumps(spec,indent=2),encoding="utf8")
    print(folder,flush=True)
    for i in range(opts.pairs):
        for name in MAPS:
            source=FIXTURES/(name+".SC2Map")
            for scenario in SCENARIOS:
                order=(variant,"original") if i%2 else ("original",variant)
                for side,arm in zip(("a","b"),order):
                    if digest(DLL)!=spec["build"]:raise ValueError("DLL changed mid-series")
                    d=folder/name/scenario/str(i)/side
                    args=[sys.executable,"-B","-X","utf8"]
                    if opts.primary:
                        if last_input()!=idle:
                            print("Input detected between trials. Stopping.")
                            return 2
                        args.extend([ROOT/"foreground17.py",d,source,arm,scenario,str(idle)])
                    else:
                        args.extend([ROOT/"live17.py",d,source,arm,"--dll",DLL,
                                     "--scenario",scenario,"--backend",opts.backend])
                    print(i,name,scenario,arm,flush=True)
                    status=subprocess.run(args,cwd=ROOT).returncode
                    if status:
                        audit(folder,validate,digest,opts.primary)
                        return status
    result=audit(folder,validate,digest,opts.primary)
    return result if opts.primary else int(bool(json.loads((folder/"gate.json").read_text(encoding="utf8"))["rejected"]))
