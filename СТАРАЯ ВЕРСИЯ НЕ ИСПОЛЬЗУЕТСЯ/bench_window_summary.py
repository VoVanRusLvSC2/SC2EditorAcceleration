"""Summarize paired private Toolkit runs. This is not a stock-renderer benchmark."""
import argparse
import json
from pathlib import Path
from statistics import median


def paired(rows):
    if not rows or len(rows)%2:
        raise ValueError("Expected complete base/boost pairs")
    base,boost=[],[]
    for i in range(0,len(rows),2):
        a,b=rows[i:i+2]
        if a["boost"]==b["boost"]:
            raise ValueError("Incomplete scheduling pair")
        low,high=(b,a) if a["boost"] else (a,b)
        for value in (low,high):
            s=value["schedule"]
            if s["original"]!=s["after"] or s["during"]!=s["requested"]:
                raise ValueError("CPU priority was not confirmed and restored")
        if high["schedule"]["during"]==low["schedule"]["during"]:
            raise ValueError("No priority difference")
        base.append(low["seconds"])
        boost.append(high["seconds"])
    differences=[a-b for a,b in zip(base,boost)]
    return dict(pairs=len(base),base=median(base),boost=median(boost),
                wins=sum(d>0 for d in differences),pairedSaving=median(differences),
                raw=list(zip(base,boost)))


def compare(folder):
    trials={}
    for mode in ("off","on"):
        trial=json.loads((folder/mode/"result.json").read_text("utf8"))
        # A recorded cancellation probe after all timed samples is not a timing sample.
        # Keep it visible in the summary, and reject failures during any measured cycle.
        interrupt=folder/mode/"interrupt-test.json"
        stopped_after=(interrupt.exists()
                       and trial.get("failure")=="Warm route was not confirmed"
                       and trial.get("warmSmoke",{}).get("status")=="module-changed"
                       and json.loads(interrupt.read_text("utf8"))["afterTimedRecords"]==len(trial["records"]))
        if (trial["catalog"]!=(mode=="on") or not trial.get("sourcePreserved")
                or ((not trial.get("finished") or trial.get("failure")) and not stopped_after)
                or bool(sum(trial["events"].values()))!=(mode=="on")):
            raise ValueError("Missing or invalid control evidence")
        if trial["isolation"]["visibleWindowsOnUserDesktopPeak"] or trial["isolation"]["editorForegroundSamples"]:
            raise ValueError("Desktop isolation not confirmed")
        trials[mode]=trial
    for key in ("map","source","initial","sdk","actualBackend","context"):
        if trials["off"][key]!=trials["on"][key]:
            raise ValueError("Unmatched "+key)
    if len(trials["on"]["records"])!=len(trials["off"]["records"]):
        raise ValueError("Partial pair")
    if trials["off"]["instance"]==trials["on"]["instance"]:
        raise ValueError("Workers must be independent")
    result={k:trials["on"][k] for k in ("map","source","initial","sdk","context")}
    result["journal"]=folder.name
    result["startupSeconds"]={k:v["startup"] for k,v in trials.items()}
    result["controls"]=trials["on"]["events"]
    result["modules"]={}
    for name in ("UI","Triggers","Terrain","Data"):
        entries={}
        for key,trial in trials.items():
            rows=[row for row in trial["records"] if row["module"]==name]
            if [r["cycle"] for r in rows]!=list(range(len(rows))) or not rows or rows[0]["boost"]:
                raise ValueError("Missing or unordered measurements")
            entries[key]=dict(firstResponse=rows[0]["seconds"],firstCPU=rows[0]["cpuSeconds"],
                              memoryAtFirstResponseMiB=rows[0]["workingSetMiB"],
                              repeat=paired(rows[1:]) if len(rows)>1 else None)
        entries["firstSavingSeconds"]=entries["off"]["firstResponse"]-entries["on"]["firstResponse"]
        result["modules"][name]=entries
    result["warmSmoke"]={k:v.get("warmSmoke") for k,v in trials.items()}
    result["postTimingFailure"]={k:v.get("failure") for k,v in trials.items()}
    return result


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders",nargs="+",type=Path)
    args=parser.parse_args()
    print(json.dumps([compare(p) for p in args.folders],indent=2))
