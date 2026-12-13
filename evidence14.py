"""Validate independent sessions and export a label-free report."""
import ast
import json
from pathlib import Path
from statistics import median

def verify(root):
    runs=[]
    for name in ("index14f","plain14f","plain14g","index14g","index14h","plain14h"):
        folder=root/name
        lines=(folder/"trace.txt").read_text(encoding="utf-8").splitlines()
        assert "command Cutscenes exists False" in lines and "closed-folder True" in lines
        assert lines[-1]=="closed True"
        def pick(label):
            line,=[v for v in lines if v.startswith(label+" ")]
            return line.split(" ",3)
        _,reply,rows,raw=pick("Cutscenes")
        _,depth,digest=pick("selection")
        counts=ast.literal_eval(raw)
        assert counts[0]==65 and counts[1][:2]==[[25,12182],[26,10142]]
        assert int(depth)>1 and float(rows)>=float(reply)>0
        if runs:
            assert runs[0]["selection"]==digest and runs[0]["population"]==counts
        run=dict(run=name,textSeconds=float(pick("Text")[2]),replySeconds=float(reply),
                 rowsSeconds=float(rows),population=counts,selection=digest,branchDepth=int(depth))
        if name.startswith("index"):
            events=[line.split(",")[1:] for line in (folder/"events.csv").read_text().splitlines()]
            assert sum(e[0]=="index-reuse" for e in events)==(3 if name.endswith("f") else 4)
            assert ["index-ready","12182","12182" if name.endswith("f") else "0"] in events
            run["indexEvents"]=events
        runs.append(run)
    a,b=[median(r["rowsSeconds"] for r in runs if r["run"].startswith(prefix)) for prefix in ("plain","index")]
    return dict(controlSeconds=a,acceleratedSeconds=b,deltaSeconds=round(a-b,4),
                reductionPercent=round(100*(1-b/a),2),ratio=round(a/b,3),runs=runs)

if __name__=="__main__":
    result=verify(Path(".work/real132"))
    print({k:v for k,v in result.items() if k!="runs"})
    path=Path("evidence-v14")
    path.mkdir(exist_ok=True)
    (path/"sessions.json").write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
