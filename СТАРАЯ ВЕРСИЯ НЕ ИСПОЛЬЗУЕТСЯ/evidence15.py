"""Verify isolated real-window trials. No identifying map content in the output."""
import ast
import hashlib
import json
from pathlib import Path
from statistics import median
import zipfile

ROOT=Path(__file__).resolve().parent
LAB=ROOT/".work/real132"
RUNS=("plain15e","final15e","final15f","plain15f","plain15g","final15gc")

def require(value,reason):
    if not value:
        raise ValueError(reason)

def inspect(folder,expected=None):
    lines=(folder/"trace.txt").read_text(encoding="utf-8").splitlines()
    def one(name):
        line,=[v for v in lines if v.startswith(name+" ")]
        return line.split(" ",3)
    require("command Cutscenes exists False" in lines and "closed-folder True" in lines and
            lines[-1]=="closed True",folder.name)
    _,reply,rows,raw=one("Cutscenes")
    _,depth,digest=one("selection")
    population=ast.literal_eval(raw)
    require(population[0]==65 and population[1][:2]==[[25,12182],[26,10142]],"rows")
    require(int(depth)>1 and float(rows)>=float(reply)>0,"timing")
    run=dict(run=folder.name,textSeconds=float(one("Text")[2]),replySeconds=float(reply),
             rowsSeconds=float(rows),population=population,selection=digest,branchDepth=int(depth))
    if any(v.startswith("filter ") for v in lines):
        require(one("restored")[1]=="12182" and one("filter")[1]=="161","filter")
        run["filterDigest"]=one("filtered-digest")[1]
    if folder.name.startswith("plain"):
        require(not any(v.startswith("dll ") for v in lines),"unexpected extension")
    else:
        run["dll"]=one("dll")[1]
        if expected:require(run["dll"]==expected,"packaged DLL mismatch")
        events=[line.split(",")[1:] for line in (folder/"events.csv").read_text().splitlines()]
        require(not any(e[0] in ("scene-failure","scene-eager") for e in events),"fallback")
        if folder.name.startswith("ref14"):
            require(run["dll"]=="1ca5c65d639feb1ae8571a6c4e9b49ee871f901fac57f96a81c73c1481085448","reference mismatch")
            require(["asset-tree","25","0"] in events and
                    events.count(["index-reuse","12182","0"])==4,"V14 inactive")
            return run
        boundary=events.index(["scene-children","1","31"])
        opening=events[:boundary]
        require(opening.count(["scene-count","12182","30"])>=2,"native rows")
        require(opening.count(["scene-topology","12182","0"])==1,"first hierarchy")
        require(opening.count(["scene-topology","12182","12182"])==3,"reuse")
        require(opening.count(["scene-reset","12182","30"])==3,"refreshes")
        cold=opening.count(["index-build","12182","0"])
        require(cold<=1 and opening.count(["index-reuse","12182","0"])==4-cold,"index work")
        require(["index-ready","12182","12182" if cold else "0"] in opening,"index load")
        if "filterDigest" in run:
            require(["scene-count","161","161"] in events[boundary:] and
                    ["index-reuse","12182","0"] in events[boundary:],"restore")
        run.update(indexBuilds=cold,openingEvents=opening+[events[boundary]])
    return run

def verify(archive):
    with zipfile.ZipFile(archive) as z:
        dll=hashlib.sha256(z.read("bin/SC2EditorCatalog.dll")).hexdigest()
    runs=[inspect(LAB/name,dll) for name in RUNS]
    require([v["indexBuilds"] for v in runs if "dll" in v]==[1,0,0],"cache state")
    filtered=inspect(LAB/"plain15c")
    require(runs[-1]["filterDigest"]==filtered["filterDigest"],"filtered names and order")
    reference=[inspect(LAB/name,dll if name.startswith("new") else None)
               for name in ("ref14x","new15x","plain15x","plain15y","new15y","ref14y")]
    for run in runs+reference+[filtered]:
        for field in ("population","selection","branchDepth"):
            require(run[field]==runs[0][field],field)
    controls=runs+[v for v in reference if not v["run"].startswith("ref")]
    pairs=[]
    for i in range(0,len(controls),2):
        baseline,candidate=sorted(controls[i:i+2],key=lambda v:"dll" in v)
        require("dll" not in baseline and "dll" in candidate,"arm order")
        t,u=baseline["rowsSeconds"],candidate["rowsSeconds"]
        pairs.append(dict(control=baseline["run"],candidate=candidate["run"],
                          savedSeconds=round(t-u,4),reductionPercent=round(100*(1-u/t),2)))
    a,b=[median(v["rowsSeconds"] for v in controls if ("dll" in v)==flag) for flag in (False,True)]
    return dict(controlSeconds=a,acceleratedSeconds=b,deltaSeconds=round(a-b,4),
                reductionPercent=round(100*(1-b/a),2),ratio=round(a/b,3),runs=runs,
                filterControl=filtered,reference=reference,pairs=pairs,
                medianSavedSeconds=median(v["savedSeconds"] for v in pairs),
                medianReductionPercent=median(v["reductionPercent"] for v in pairs))

if __name__=="__main__":
    result=verify(ROOT/".work/dist15/SC2-Editor-Acceleration-V15-x64.zip")
    print({k:v for k,v in result.items() if k not in ("runs","filterControl","reference")})
    path=ROOT/"evidence-v15"
    path.mkdir(exist_ok=True)
    (path/"sessions.json").write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
