"""Paired native TreeView replay. No Editor process or visible desktop."""
from statistics import median
import json
from pathlib import Path
import subprocess

def run(name):
    lines=subprocess.check_output([str(Path(".work",name+".exe").resolve())],timeout=45).decode().splitlines()
    result={}
    for line in lines:
        kind,mode,count,width,fill,expand,again,visits,*_=line.split(",")
        assert kind=="tree" and mode=="2"
        result[count+"x"+width]=[float(fill),float(expand),int(visits),float(fill)+float(expand)]
    assert len(result)==4
    return result

pairs=[{k:run(k) for k in ("before","after")[::(-1)**i]} for i in range(10)]
Path(".work/tree12.json").write_text(json.dumps(pairs,indent=2))
for key in pairs[0]["before"]:
    for k in ("before","after"):
        print(key,k,*(round(median(p[k][key][j] for p in pairs),3) for j in range(4)))
    print("wins",sum(p["before"][key][-1]>p["after"][key][-1] for p in pairs))
