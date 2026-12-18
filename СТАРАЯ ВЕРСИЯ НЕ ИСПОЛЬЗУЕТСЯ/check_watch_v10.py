"""Detect identical NTFS metadata after equal-size replacement on scratch files."""
from pathlib import Path
import json
import os
import tempfile
from time import perf_counter_ns
from unittest.mock import patch
import native
import model_catalog as catalog
from bench_v10_profile import OUT, save, digest, utc
from bench_v10_pairs import stats

def run(name,count=1000):
    dest=OUT/name
    dest.mkdir(exist_ok=False,parents=True)
    records=[]
    meta=dict(start=utc(),dll=digest(native.DLL),code=digest("model_catalog.py"),iterations=count,arms=[])
    with tempfile.TemporaryDirectory(dir=Path(".work").resolve()) as folder:
        root=Path(folder)
        stable=root/"stable.SC2Mod"
        stable.write_bytes(bytes(1024*1024))
        # Counterfactual without the guard, in the same scratch directory.
        # The extra hash itself can let the NTFS clock move to the next tick.
        p=root/"raw.SC2Mod"
        baseline=[]
        for i in range(count):
            p.write_bytes(b"a")
            old=native.archive_stamp(p)
            stamp=p.stat()
            p.write_bytes(b"b")
            os.utime(p,ns=(stamp.st_atime_ns,stamp.st_mtime_ns))
            new=native.archive_stamp(p)
            assert old and new
            baseline.append(dict(attempt=i,same=int(old==new),changeBefore=old[-1],changeAfter=new[-1]))
        save(dest/"unguarded.csv",baseline)
        meta["rawMisses"]=sum(r["same"] for r in baseline)
        print("Raw collisions",meta["rawMisses"],flush=True)
        for enabled in (1,0):
            with patch.dict(os.environ,SC2_ACCEL_NATIVE_STAMP=str(enabled)):
                p=root/("Пример"+str(enabled)+".SC2Mod")
                same=misses=invalid=0
                for i in range(count):
                    old=i.to_bytes(8,"little")
                    new=bytes(v^255 for v in old)
                    p.write_bytes(old)
                    prev=catalog.source_stamp(p)
                    stamp=p.stat()
                    p.write_bytes(new)
                    os.utime(p,ns=(stamp.st_atime_ns,stamp.st_mtime_ns))
                    after=catalog.source_stamp(p)
                    invalid+=int(not catalog.current_sources({p:after}))
                    same+=int(prev[:6]==after[:6])
                    misses+=int(prev==after)
                    records.append(dict(native=enabled,attempt=i,fieldsEqual=int(prev[:6]==after[:6]),
                                        guardBefore=int(len(prev)==7),guardAfter=int(len(after)==7),
                                        missed=int(prev==after),written=prev[3],oldChange=prev[5],
                                        newChange=after[5]))
                save(dest/"collisions.csv",records)
                meta["arms"].append(dict(native=enabled,equal=same,missed=misses,invalid=invalid))
                print(meta["arms"][-1],flush=True)
                assert not misses and not invalid
        # Compare an established read-only stamp to the complete guard on
        # already settled inputs. Each timed value includes 128 requests.
        p=stable
        path=root/"missing.SC2Mod"
        raw=[]
        for i in range(21):
            for file in (path,p):
                value=catalog.source_stamp(file)
                for slot in (0,1):
                    arm=(i&1)^slot
                    duration=0
                    for j in range(128):
                        t=perf_counter_ns()
                        if arm:
                            observed=catalog.source_stamp(file)
                        else:
                            record=native.archive_stamp(file)
                            assert record is not False
                            observed=catalog._watch_fields(record) if record is not None else None
                        duration+=perf_counter_ns()-t
                        assert observed==value
                    raw.append(dict(scenario="present" if file==p else "missing",n=128,width=0,
                                    pair=i,slot=slot,arm=arm,op="recheck",ms=duration/1e6))
        save(dest/"data.csv",raw)
        save(dest/"summary.csv",stats(raw))
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    import sys
    run(sys.argv[1])
