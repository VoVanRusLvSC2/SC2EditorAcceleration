"""Only the native shapes fixture is launched. Verify first selection and dependent value."""
from bench_v11_shapes import isolated,launch,check,calculate
from pathlib import Path
import json
from statistics import median

def run():
    pairs=[]
    with isolated() as (_,name):
        for flags in (0,8):
            for i in range(8):
                pair={}
                for arm in ("plain-read","flat12")[::(-1)**i]:
                    shapes=["1x1","10x2"]
                    sample=launch(name,arm,2000,flags,shapes,0)
                    check(sample,arm,2000,flags,shapes,0)
                    pair[arm]=[calculate(r,sample["hz"])["ready"] for r in sample["rows"]]
                pairs.append(pair)
            for j in (0,1):
                group=pairs[-8:]
                print(flags,j,*(round(median(p[a][j] for p in group),3) for a in ('plain-read','flat12')),
                      sum(p["plain-read"][j]>p["flat12"][j] for p in group))
        for flags in (16,32,64,128):
            check(launch(name,"flat12",256,flags,["1x1"],0),"flat12",256,flags,["1x1"],0)
    Path(".work/flat12.json").write_text(json.dumps(pairs,indent=2))

if __name__=="__main__":
    run()
