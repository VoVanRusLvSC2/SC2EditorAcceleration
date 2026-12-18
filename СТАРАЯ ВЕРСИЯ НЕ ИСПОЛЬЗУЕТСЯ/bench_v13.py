"""Paired first use on isolated Win32 controls. Never starts the Editor."""
from bench_v11_shapes import isolated,launch,calculate
from pathlib import Path
from statistics import median
import json

def sample(desk,arm,flags,n,shapes,script="default",middle=None):
    data=launch(desk,arm,n,flags,shapes,1,script,middle)
    result=[]
    for r in data["rows"]:
        assert r["confirmed"]==3*n and r["fast"]==1
        expected=(arm=="dense13" and r["stride"]<=16 or r["stride"]==1) and not flags&240
        if script!="default" or middle:
            expected=False
        assert r["batch"]==int(expected),(arm,flags,n,script,r)
        result.append(round(calculate(r,data["hz"])["ready"],4))
    return result

def main():
    report={}
    with isolated() as (_,desk):
        for flags in (8,0):
            rows=[]
            for i in range(8):
                rows.append({a:sample(desk,a,flags,2500,["10x2","5x1","25x1"])
                             for a in ("flat12","dense13")[::(-1)**i]})
            report[flags]=rows
            for j in range(3):
                print(flags,j,*(median(r[a][j] for r in rows) for a in ("flat12","dense13")),
                      sum(r["flat12"][j]>r["dense13"][j] for r in rows),flush=True)
        for flag in (8,264,520,776,24,40,72,136):
            sample(desk,"dense13",flag,500,["10x2","1x1","16x1","17x1"])
        for script in ("emoji","last","han","arabic"):
            sample(desk,"dense13",8,500,["10x2"],script)
        sample(desk,"dense13",8,500,["10x2"],middle=(200,200,40))
    Path(".work/dense13.json").write_text(json.dumps(report,indent=2))

if __name__=="__main__":
    main()
