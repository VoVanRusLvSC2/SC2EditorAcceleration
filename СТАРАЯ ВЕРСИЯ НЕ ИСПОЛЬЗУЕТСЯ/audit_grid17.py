"""Diagnostic only. Pair exact native cell reads and writes in a private Editor."""
import argparse
import csv
import json
from pathlib import Path
import os
import subprocess
import sys
import time
from acceleration17 import HOME
from bench17 import ROOT,DUST,digest


def inspect(folder):
    run=json.loads((folder/"run.json").read_text(encoding="utf8"))
    if not run["complete"] or not run["valid"] or not run["instrumented"]:
        raise ValueError("unscored diagnostics require a valid run")
    counts={}
    events=[]
    for _,event,n,us in csv.reader((folder/"events.csv").read_text(encoding="utf8").splitlines()):
        events.append((event,int(n),int(us)))
        if event=="visible17-mismatch":raise ValueError("geometry mismatch")
        if event not in ("grid17-confirm-us","grid17-repeat-us","grid17-primary-us"):continue
        a,b=counts.get(event,(0,0))
        counts[event]=(a+int(n),b+int(us))
    n,confirm=counts["grid17-confirm-us"]
    m,write=counts["grid17-repeat-us"]
    if m!=n or n<=0:raise ValueError("unmatched native operations")
    data=dict(scenario=run["scenario"],library=run["library"],cells=n,read_us=confirm,write_us=write,
              difference_us=write-confirm,column0=counts.get("grid17-primary-us"))
    def total(label):
        return tuple(sum(row[i] for row in events if row[0]==label) for i in (1,2))
    if any(label=="grid17-observed" for label,_,_ in events):
        duplicate,total_us=total("grid17-equal-primary-us")
        changing,changed=total("grid17-notices")
        deviations,others=total("grid17-notice-other")
        if (not all(value==1 for label,value,_ in events if label=="grid17-observed")
                or changing!=duplicate or changed!=duplicate or deviations or others):
            raise ValueError("unverified first-column notifications")
        data.update(primary_repeats=duplicate,repeat_primary_us=total_us,
                    changing=changing,changed=changed,read_requests=total("grid17-observed")[1])
        if any(label=="grid17-shape" for label,_,_ in events):
            shape=total("grid17-shape")
            if shape[0]:raise ValueError("unexpected notification payload")
            data.update(notification_shape=shape,owner_us=total("grid17-parent-us")[1])
            nested=[(n,v) for label,n,v in events if label=="grid17-nested"]
            if nested:
                count,duration=total("grid17-nested-us")
                if count!=shape[1]:raise ValueError("incomplete nested events")
                data.update(nested_codes=sorted({n for n,_ in nested}),nested_owner=sum(v for _,v in nested),
                            nested_us=duration)
        if any(label=="grid17-primary-trial" for label,_,_ in events):
            reused,normal=total("grid17-primary-trial")
            a,left=total("grid17-control-us")
            b,right=total("grid17-reused-us")
            c,extra=total("grid17-probe-us")
            if (not a or a!=b or b!=reused or normal!=a+64 or duplicate!=normal+b or
                min(left,right)<=0 or c+duplicate!=counts.get("grid17-primary-us",(-1,0))[0] or
                data.get("nested_owner")!=0 or data.get("nested_codes")!=[4289] or
                data.get("notification_shape")!=(0,normal)):
                raise ValueError("unbalanced native and experimental rows")
            data.update(interleaved=a,native_us=left,trial_us=right,miss_us=extra)
    (folder/"timing.json").write_text(json.dumps(data,indent=2),encoding="utf8")
    print(data)
    return data


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--scenario",choices=("Actors","Models"),required=True)
    parser.add_argument("--map",type=Path,default=DUST)
    parser.add_argument("--interleave",action="store_true",help="private Models duplicate-write experiment")
    opts=parser.parse_args()
    if opts.interleave and opts.scenario!="Models":parser.error("--interleave requires Models")
    base=HOME/"diagnostic-data"
    dll=base/"bin/SC2EditorCatalog17.dll"
    target=base/opts.scenario/time.strftime("%Y%m%d-%H%M%S")
    before=digest(dll)
    subprocess.run([sys.executable,"-B","-X","utf8",ROOT/"live17.py",target,opts.map.resolve(),
                    "v17+data-labels+data-visible","--scenario",opts.scenario,"--dll",dll,"--backend","legacy"],
                   cwd=ROOT,env=dict(os.environ,SC2_V17_DATA_AUDIT="1",SC2_V17_PRIMARY_TRIAL=str(int(opts.interleave))),check=True)
    report=inspect(target)
    if report["library"]!=before:raise ValueError("DLL changed")
    if opts.interleave and not report.get("interleaved"):raise ValueError("no paired trial")


if __name__=="__main__":main()
