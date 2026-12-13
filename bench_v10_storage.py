"""Independent crossover trials for safe serialization and in-memory row ownership."""
import argparse
import ctypes
import functools
import gc
import hashlib
import json
from pathlib import Path
import time
import zlib
import os
from bench_v10_profile import utc,metrics,save,OUT
from bench_v10_pairs import stats
from core import atomic

def rows(n):
    payload=[]
    for i in range(n):
        ident=f"Alpha_{i:06d}"
        model="Units/Terran/Marine.m3" if i%7 else "Тест/База.m3"
        xml=f'<CUnit id="{ident}"><LifeMax value="{i%253}"/><Model value="{model}"/><Flag value="1"/></CUnit>'
        payload.append(["Unit",ident,"CUnit","Base.SC2Data/GameData/UnitData.xml","Unit/Name/"+ident,
                        model,xml,[str(i%253),model,"1"],["Flag","LifeMax","Model"]])
    return dict(rows=payload,labels={"Unit/Name/Alpha_000000":"Морпех"},warnings=[],deps=[],assets={})

def encode(data,codec):
    compact=codec=="compact"
    payload=json.dumps(data,ensure_ascii=False,separators=(",",":") if compact else None).encode()
    if codec=="raw":return payload
    if codec=="blocks":
        step=512*1024
        return [zlib.compress(payload[i:i+step],1) for i in range(0,len(payload),step)]
    return zlib.compress(payload,1 if compact else int(codec))

def decode(value,codec):
    if codec=="raw":return json.loads(value)
    if codec=="blocks":return json.loads(b"".join(zlib.decompress(b) for b in value))
    return json.loads(zlib.decompress(value))

def experiment(name,cases,sizes,pairs):
    dest=OUT/name
    dest.mkdir(parents=True)
    work=Path(".work")/name
    work.mkdir(parents=True)
    trial=work/"index.tmp"
    output=[]
    h=ctypes.wintypes.HANDLE(-1)
    meta=dict(start=utc(),pairs=pairs,sizes=sizes,cases=cases)
    for n in sizes:
        data=rows(n)
        plain=encode(data,"raw")
        for codec in cases:
            for i in range(pairs):
                for slot in (0,1):
                    arm=slot^(i&1)
                    method=codec if arm else "1"
                    gc.collect()
                    t0=time.process_time()
                    start=time.perf_counter()
                    blob=encode(data,method)
                    encoded=time.perf_counter()
                    size=sum(map(len,blob)) if isinstance(blob,list) else len(blob)
                    if method!="blocks" and codec!="blocks":
                        atomic(trial,blob)
                        written=time.perf_counter()
                        blob=trial.read_bytes()
                    else:
                        written=encoded
                    loaded=time.perf_counter()
                    restored=decode(blob,method)
                    end=time.perf_counter()
                    cpu=time.process_time()-t0
                    mem=metrics(h)
                    assert restored==data
                    values={"encode":encoded-start,"decode":end-loaded,"roundtrip":end-start}
                    if codec!="blocks":
                        values.update(write=written-encoded,read=loaded-written)
                    for key,value in values.items():
                        output.append(dict(scenario=codec,op=key,n=n,width=0,arm=arm,pair=i,slot=slot,ms=1000*value,
                                           bytes=size,original=len(plain),cpu_ms=1000*cpu,
                                           rss=mem["peakRSS"],private=mem["private"],handles=mem["handles"]))
                    del restored,blob
            save(dest/"data.csv",output)
            save(dest/"summary.csv",stats(output))
            print(n,codec,flush=True)
        del data,plain
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("--cases",nargs="+",default=["0","3","6","raw","compact","blocks"])
    p.add_argument("--sizes",nargs="+",type=int,default=[1000,5000,20000,50000])
    p.add_argument("--pairs",type=int,default=7)
    a=p.parse_args()
    experiment(a.name,a.cases,a.sizes,a.pairs)
