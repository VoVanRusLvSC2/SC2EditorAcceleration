"""Export aggregates and content digests only. Never copy a menu, map or ETL."""
import argparse
import csv
import hashlib
import json
from pathlib import Path


def export(paths,output):
    output.parent.mkdir(exist_ok=True,parents=True)
    with output.open("x",encoding="utf-8",newline="") as stream:
        writer=csv.writer(stream,lineterminator="\n")
        writer.writerow(["session","variant","library_sha256","map_sha256","exe_sha256","desktop",
                         "instrumented","complete","valid_run","cpu_ok","max_background","action","check",
                         "response_s","checked_s","control_digest","cpu_cumulative_s","peak_mib","bytes_read"])
        for path in paths:
            run=json.loads((path/"run.json").read_text(encoding="utf8"))
            for s in run["samples"]:
                proc=s["process"]
                digest=hashlib.sha256(json.dumps(s["evidence"],sort_keys=True).encode()).hexdigest()
                writer.writerow([path.parent.name+"/"+path.name,run["variant"],run.get("library",""),
                                 run["digest"],run["editor"],run["desktop"],run.get("instrumented",False),
                                 run["complete"],run['valid'],max(run["load"])<=25,max(run["load"]),s["name"],s["check"],
                                 s.get("reply",""),s["seconds"],digest,round(proc["cpuSeconds"],4),
                                 round(proc["peakWorkingSetMiB"],2),proc["io"].get("readBytes","")])


if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("output",type=Path)
    p.add_argument("runs",type=Path,nargs="+")
    args=p.parse_args()
    export(args.runs,args.output)
