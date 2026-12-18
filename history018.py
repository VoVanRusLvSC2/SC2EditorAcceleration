"""Historical diagnostics only. Counters span adjacent checks, including automation."""
import csv
from pathlib import Path
from statistics import median

SOURCE = Path(__file__).parent/"evidence-v17"
SETS = (
    ("Dustline","editor",("runs/pair1","runs/pair2","runs/pair3","runs/pair4"),None),
    ("Nightfall","editor",tuple(f"archive/case{i}" for i in range(5,11)),{"Console","Browse"}),
    ("Dustline-Nightfall","cutmap-runs",("cutmap/map4Base3","cutmap/map4Trial3"),{"File/Open"}),
)


def intervals(rows):
    prev_cpu=prev_bytes=0
    for r in rows:
        if (r["valid_run"]!="True" or r["complete"]!="True" or r["cpu_ok"]!="True"
                or r["instrumented"]!="False" or not 0<=float(r["max_background"])<=25):
            raise ValueError("unusable session")
        cpu=float(r["cpu_cumulative_s"])
        read=int(r["bytes_read"])
        if not (cpu>=prev_cpu and read>=prev_bytes and float(r["checked_s"])>0):
            raise ValueError("invalid counters")
        yield dict(r,cpu=cpu-prev_cpu,read=read-prev_bytes,wait=float(r["checked_s"]))
        prev_cpu,prev_bytes=cpu,read


def summarize(series,source,names,keep):
    with (SOURCE/(source+".csv")).open(encoding="utf-8-sig") as src:
        all_rows=list(csv.DictReader(src))
    runs=[list(intervals(r for r in all_rows if r["session"]==name)) for name in names]
    if not all(runs) or len({tuple((r["action"],r["check"]) for r in run) for run in runs})!=1:
        raise ValueError("different actions")
    for run in runs:
        if len({(r["variant"],r["library_sha256"]) for r in run})!=1:
            raise ValueError("build changed")
    for a,b in zip(runs[::2],runs[1::2],strict=True):
        if (a[0]["variant"]=="original")== (b[0]["variant"]=="original"):
            raise ValueError("invalid pair")
    if len({(r["variant"],r["library_sha256"]) for run in runs for r in run})!=2:
        raise ValueError("mixed configurations")
    for group in zip(*runs,strict=True):
        row=group[0]
        if keep and row["action"] not in keep:
            continue
        if len({(r["exe_sha256"],r["map_sha256"],r["desktop"]) for r in group})!=1:
            raise ValueError("different environments")
        same=bool(row["control_digest"]) and len({r["control_digest"] for r in group})==1
        result=dict(series=series,action=row["action"],check=row["check"],pairs=len(group)//2,
                    same_control=same,desktop=row["desktop"])
        for label in ("original","preview17"):
            subset=[r for r in group if (r["variant"]=="original")==(label=="original")]
            for k in ("wait","cpu","read"):
                result[label+"_"+k]=round(median(r[k] for r in subset),5)
        yield result


def export(path):
    rows=[r for spec in SETS for r in summarize(*spec)]
    with path.open("x",encoding="utf8",newline="") as out:
        writer=csv.DictWriter(out,fieldnames=rows[0],lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


if __name__=="__main__":
    import sys
    export(Path(sys.argv[1]))
