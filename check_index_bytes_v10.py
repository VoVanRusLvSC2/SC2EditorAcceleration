"""Verify every compressed index and component in paired synthetic map runs."""
import argparse
from hashlib import sha256
import csv
import json
from pathlib import Path
import zlib
from bench_v10_profile import OUT, utc, save

def compare(dest,campaigns):
    dest.mkdir(parents=True)
    stats=dict(start=utc(),sets=campaigns,files=0,uncompressed=0,zip_differences=0)
    rows=[]
    for run in campaigns:
        root=Path(".work")/run
        assert root.resolve().parent==Path(".work").resolve()
        left,right=root/"cache0",root/"cache1"
        def inventory(base):
            return {p.relative_to(base) for p in base.rglob("*.z")}
        names=inventory(left)
        assert names and names==inventory(right)
        keys=set()
        for name in sorted(names):
            n,epoch,kind,file=name.parts
            a=(left/name).read_bytes()
            b=(right/name).read_bytes()
            raw=zlib.decompress(a)
            if a!=b:
                stats["zip_differences"]+=1
                assert zlib.decompress(b)==raw,(run,name)
            rows.append(dict(run=run,n=n,epoch=epoch,kind=kind,key=name.stem,raw=len(raw),
                             sha256=sha256(raw).hexdigest(),compressed_same=int(a==b),
                             a_size=len(a),b_size=len(b)))
            stats["uncompressed"]+=len(raw)
            stats["files"]+=1
            if kind=="index":
                keys.add((n,name.stem))
        with (OUT/run/"data.csv").open("r",encoding="utf-8-sig",newline="") as stream:
            observed={(row["n"],row["key"]) for row in csv.DictReader(stream)}
        assert keys==observed, (run,len(keys),len(observed))
        save(dest/"data.csv",rows)
    stats["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(stats,indent=2),"utf8")
    print(stats)
if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("campaigns",nargs="+")
    a=p.parse_args()
    compare(OUT/a.name,a.campaigns)
