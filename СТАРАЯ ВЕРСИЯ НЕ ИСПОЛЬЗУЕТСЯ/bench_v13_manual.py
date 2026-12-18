"""First selection on a real Win32 tree, with no extension and with two policies."""
from bench_v11_shapes import isolated,launch,calculate,check
from pathlib import Path
from statistics import median
from itertools import permutations
import json

if __name__=="__main__":
    results=[]
    arms=("stock","flat12","dense13")
    shapes=["1x1","5x1","10x2"]
    with isolated() as (_,desk):
        for order in permutations(arms):
            row={}
            for arm in order:
                run=launch(desk,arm,4000,8,shapes,1)
                check(run,arm,4000,8,shapes,1)
                row[arm]=[round(calculate(r,run["hz"])["ready"],4) for r in run["rows"]]
            results.append(row)
            print(row,flush=True)
    Path(".work/manual13.json").write_text(json.dumps(results,indent=2))
    for j in range(3):
        print(shapes[j],*(median(r[a][j] for r in results) for a in arms))
