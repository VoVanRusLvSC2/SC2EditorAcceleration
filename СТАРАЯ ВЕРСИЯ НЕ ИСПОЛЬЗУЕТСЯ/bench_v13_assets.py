"""Paired CPU-only replay of text-only asset list messages."""
from pathlib import Path
import subprocess
from statistics import median
import json

def replay(arm):
    path=Path(".work",arm+".exe").resolve()
    lines=subprocess.check_output([str(path)],timeout=30).decode().splitlines()
    return {k:[float(a),float(b)] for k,a,b in (s.split() for s in lines)}

runs=[{arm:replay(arm) for arm in ("old13","new13")[::(-1)**i]} for i in range(10)]
Path(".work/list13.json").write_text(json.dumps(runs,indent=2))
for k in ("169","8192"):
    print(k,*(median(r[a][k][1] for r in runs) for a in ("old13","new13")),
          sum(r["old13"][k][1]>r["new13"][k][1] for r in runs))
