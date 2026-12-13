from bench_v11_shapes import isolated,launch,calculate
from statistics import median
from pathlib import Path
import json

if __name__=="__main__":
    report={}
    with isolated() as (_,desk):
        for n in (600,2500):
            for flag in (8,0):
                rows=[]
                arms=("stock","dense13","early13")
                shapes=["1x1","5x1","10x2","20x1","24x2","25x1"]
                for i in range(6):
                    pair={}
                    order=arms[i%3:]+arms[:i%3]
                    for arm in order[::(-1)**i]:
                        run=launch(desk,arm,n,flag,shapes,1)
                        for r in run["rows"]:
                            assert r["confirmed"]==3*n
                            assert r["batch"]==int(r["stride"]<={"stock":0,"dense13":16,"early13":24}[arm]),(arm,r)
                        pair[arm]=[round(calculate(r,run["hz"])["ready"],4) for r in run["rows"]]
                    rows.append(pair)
                report[f"{n}-{flag}"]=rows
                Path(".work/trees131.json").write_text(json.dumps(report,indent=2))
                for j,shape in enumerate(shapes):
                    print(n,flag,shape,*(round(median(r[a][j] for r in rows),2) for a in arms),flush=True)
