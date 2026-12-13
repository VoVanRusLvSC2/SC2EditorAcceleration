"""Verify paired runs and aggregate complete control workloads from raw events.

Retain raw CSVs including outliers. Time excludes validation loops unless the
scenario explicitly includes a check as part of the end of the user action.
"""
from collections import defaultdict
import csv
import json
import sys
from bench_v10_profile import OUT, save
from bench_v10_pairs import stats
from bench_v10_sessions import ADDITIVE, PEAK

GROUPS={
    "cold":{"dataBrowse":"cold sameObject switchObject returnObject",
            "dataEdits":"singleEdit bulkEdit sortAndMeasure",
            "dataTotal":"cold sameObject switchObject returnObject singleEdit bulkEdit sortAndMeasure theme"},
    "fill":{"catalogToPage":"fill filter show firstPage",
            "catalogTotal":"fill filter show firstPage cleanup"},
    "hiddenFill":{"paletteFirst":"hiddenFill reveal openGroup",
                  "completeReset":"removeSet joined",
                  "paletteTotal":"hiddenFill reveal openGroup return removeSet joined replace reopen release"},
    "broaden":{"typingTotal":"broaden narrow unchanged"},
}
def collect(name):
    folder=OUT/name
    meta=json.loads((folder/"meta.json").read_text("utf8"))
    assert meta["end"]>meta["start"]
    def read(file):
        with (folder/file).open("r",encoding="utf-8-sig",newline="") as src:
            yield from csv.DictReader(src)
    def key(row):
        return row["scenario"],int(row["n"]),int(row["width"]),int(row["pair"]),int(row["arm"])
    runs={key(r):r for r in read("runs.csv") if int(r["pair"])>=0}
    buckets=defaultdict(list)
    for row in read("data.csv"):
        buckets[key(row)].append(row)
    expected={(*case,p,a) for case in meta["scenarios"] for p in range(meta["pairs"]) for a in range(2)}
    assert set(buckets)==set(runs)==expected
    order=set()
    data=[]
    for group,rows in buckets.items():
        s,n,w,i,a=group
        run=runs[group]
        partner=s,n,w,i,1-a
        assert run["slot"]!=runs[partner]["slot"]
        order.add((i^a^int(run["slot"]))&1)
        def identity(batch):
            return [(r["op"],r["sequence"],r["hash"]) for r in batch]
        assert identity(rows)==identity(buckets[partner])
        assert sum(row["op"]=="destroyed" for row in rows)==1
        for title,pattern in GROUPS[rows[0]["op"]].items():
            names=set(pattern.split())
            events=[row for row in rows if row["op"] in names]
            assert {r["op"] for r in events}==names
            if "singleEdit" in names:
                assert sum(r["op"]=="singleEdit" for r in events)==110
            if "narrow" in names:
                assert len(events)==120
            output={**events[-1],"op":title}
            for k in ADDITIVE+("hits","misses"):
                output[k]=sum(float(e[k]) for e in events)
            for k in PEAK:
                output[k]=max(int(e[k]) for e in events)
            assert output["ms"]<=float(run["wall_ms"])+.001
            data.append(output)
    assert len(order)==1
    save(folder/"session-data.csv",data)
    save(folder/"session-summary.csv",stats(data))
    print(name,len(buckets),"isolated runs",len(data),"observed sequences")
if __name__=="__main__":
    for folder in sys.argv[1:]:
        collect(folder)
