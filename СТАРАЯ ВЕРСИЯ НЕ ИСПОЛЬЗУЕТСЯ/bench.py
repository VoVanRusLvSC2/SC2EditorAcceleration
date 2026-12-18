import argparse
import hashlib
import json
import statistics
import tempfile
import time
from pathlib import Path
from core import Library, read
from native import terrain_image


def timed(fn):
    start = time.perf_counter()
    result = fn()
    return (time.perf_counter()-start)*1000, result


def bench(path):
    with path.open("rb") as stream:
        digest = hashlib.file_digest(stream,"sha256").hexdigest()
    series = {key: [] for key in ("buildIndexMs","reuseIndexMs","serialQueryBatchMs","parallelQueryBatchMs",
                                  "firstQueryMs","repeatQueryMs","terrainWarpMs")}
    for trial in range(5):
        with tempfile.TemporaryDirectory() as cache:
            cold, first = timed(lambda: Library(path, cache=cache))
            warm, index = timed(lambda: Library(path, cache=cache))
            assert first.rows == index.rows
            series["buildIndexMs"].append(cold)
            series["reuseIndexMs"].append(warm)
            query = next((r[1] for r in index.rows if r[0]=="Unit"), index.rows[0][1])
            t, rows = timed(lambda: index.search(query))
            series["firstQueryMs"].append(t)
            assert rows
            t, cached = timed(lambda: index.search(query))
            assert rows == cached
            series["repeatQueryMs"].append(t)
            terms = [row[1].casefold().split() for row in index.rows[::max(1,len(index.rows)//60)]]
            def queries(workers):
                return [index.native_index.find(term, workers) for term in terms]
            assert queries(1) == queries(3)
            measurements = {}
            for workers in ((1,3) if trial % 2 else (3,1)):
                measurements[workers] = timed(lambda:queries(workers))
            assert measurements[1][1] == measurements[3][1]
            series["serialQueryBatchMs"].append(measurements[1][0])
            series["parallelQueryBatchMs"].append(measurements[3][0])
            blob = read(path,"t3HeightMap")
            t, image = timed(lambda:terrain_image(blob,True))
            assert image.convert("L").getextrema()[0] != image.convert("L").getextrema()[1]
            series["terrainWarpMs"].append(t)
    with path.open("rb") as f:
        assert hashlib.file_digest(f,"sha256").hexdigest() == digest
    return {"map":path.name,"sha256":digest,"rows":len(index.rows),"sourceWarnings":index.warnings,
            "samples":series,"median":{k:statistics.median(v) for k,v in series.items()}}


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("maps",type=Path,nargs="+")
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    args.out.write_text(json.dumps([bench(p) for p in args.maps],ensure_ascii=False,indent=2),encoding="utf8")
