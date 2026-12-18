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
    for _,event,n,us in csv.reader((folder/"events.csv").read_text(encoding="utf8").splitlines()):
        if event=="visible17-mismatch":raise ValueError("geometry mismatch")
        if event not in ("grid17-confirm-us","grid17-repeat-us","grid17-primary-us"):continue
        a,b=counts.get(event,(0,0))
        counts[event]=(a+int(n),b+int(us))
    n,confirm=counts["grid17-confirm-us"]
    m,write=counts["grid17-repeat-us"]
    if m!=n or n<=0:raise ValueError("unmatched native operations")
    data=dict(scenario=run["scenario"],library=run["library"],cells=n,read_us=confirm,write_us=write,
              difference_us=write-confirm,column0=counts.get("grid17-primary-us"))
    (folder/"timing.json").write_text(json.dumps(data,indent=2),encoding="utf8")
    print(data)
    return data


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--scenario",choices=("Actors","Models"),required=True)
    parser.add_argument("--map",type=Path,default=DUST)
    opts=parser.parse_args()
    base=HOME/"diagnostic-data"
    dll=base/"bin/SC2EditorCatalog17.dll"
    target=base/opts.scenario/time.strftime("%Y%m%d-%H%M%S")
    before=digest(dll)
    subprocess.run([sys.executable,"-B","-X","utf8",ROOT/"live17.py",target,opts.map.resolve(),
                    "v17+data-labels+data-visible","--scenario",opts.scenario,"--dll",dll,"--backend","legacy"],
                   cwd=ROOT,env=dict(os.environ,SC2_V17_DATA_AUDIT="1"),check=True)
    if inspect(target)["library"]!=before:raise ValueError("DLL changed")


if __name__=="__main__":main()
