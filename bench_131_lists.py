from pathlib import Path
import json
from statistics import median
import subprocess

def run(arm):
    result=subprocess.check_output([str(Path(".work/new13.exe").resolve()),arm],timeout=45)
    return {k:float(end) for k,fill,end in (line.split() for line in result.decode().splitlines())}

if __name__=="__main__":
    arms=("stock","v131")
    rows=[{a:run(a) for a in arms[::(-1)**i]} for i in range(8)]
    Path(".work/lists131.json").write_text(json.dumps(rows,indent=2))
    for k in rows[0]["stock"]:
        print(k,*(median(r[a][k] for r in rows) for a in arms),sum(r["stock"][k]>r["v131"][k] for r in rows))
