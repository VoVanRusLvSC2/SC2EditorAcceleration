"""Profile read-only XML component types. No assets, previews or renderer."""
from collections import defaultdict
from pathlib import Path
import gc
import json
import time
from bench_v10_profile import OUT, save, digest, utc
from bench_v10_pairs import p95
import core
from archive import opened, read_open

MAPS=(Path("../.work/fixtures/DustlineJunction.SC2Map"),Path("../.work/fixtures/DangerZone.SC2Map"))

def components(doc):
    doc=doc.resolve()
    names=core.archive_names(doc)
    with opened(doc) as h:
        for name in names:
            category=core.kind(name,"ruRU")
            if category in ("doc","trigger","catalog","layout","text"):
                yield category,name,read_open(h,name)

def profile():
    folder=OUT/"xml-sources"
    folder.mkdir(exist_ok=False,parents=True)
    records=[]
    meta=dict(start=utc(),code=digest("core.py"),maps={})
    for doc in MAPS:
        identity=digest(doc)
        meta["maps"][doc.stem]=identity
        source=defaultdict(list)
        for k,name,blob in components(doc):
            source[k].append((name,blob))
        for i in range(7):
            for category in sorted(source,reverse=bool(i%2)):
                entries=source[category]
                gc.collect()
                start=time.perf_counter_ns()
                answers=[core.parse_component(name,blob,"ruRU") for name,blob in entries]
                ms=(time.perf_counter_ns()-start)/1e6
                rows=sum(len(a[0]) for a in answers)
                warnings=sum(len(a[3]) for a in answers)
                del answers
                records.append(dict(map=doc.stem,kind=category,iteration=i,components=len(entries),rows=rows,
                                    bytes=sum(len(blob) for _,blob in entries),warnings=warnings,ms=ms))
        assert digest(doc)==identity
        save(folder/"data.csv",records)
        for category in sorted(source):
            entries=[r for r in records if r["map"]==doc.stem and r["kind"]==category]
            print(doc.stem,category,entries[0]["bytes"],entries[0]["rows"],
                  round(sorted(r["ms"] for r in entries)[3],3),flush=True)
    meta["end"]=utc()
    (folder/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    profile()
