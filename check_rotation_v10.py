"""Long-running CPU-only test of document replacement, eviction and correct reopening."""
import argparse
from contextlib import ExitStack
import ctypes
import gc
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import time
from bench_v10_map import signature,file_hash
from bench_v10_pairs import stats
from bench_v10_profile import utc,save,OUT,metrics,digest
from bench_v10_ready import worker_process

def serve(build,cache):
    sys.path.insert(0,str(build))
    os.environ["SC2_ACCEL_CACHE"]=str(cache)
    import core,model_catalog,native
    assert Path(core.__file__).resolve().parent==build and native.DLL.resolve().parent.parent==build
    assert core.CACHE==cache and model_catalog.CACHE==cache
    print(json.dumps(dict(started=True,build=digest(native.DLL))),flush=True)
    def step(doc):
        lib=core.Library(doc,cache=cache,game_cache=cache)
        hits=lib.search("a")
        generator=model_catalog.batches(doc,installed=False)
        try:block=next(generator)
        finally:generator.close()
        ready=time.perf_counter()
        assert hits==lib.search("a")
        return ready,dict(key=lib.keys[doc],result=signature(lib,block),rows=len(lib.rows),models=len(block))
    for line in sys.stdin:
        job=json.loads(line)
        path=Path(job["path"])
        if job.get("missing"):
            try:step(path)
            except (FileNotFoundError,OSError,ValueError):
                print(json.dumps({"missing":True}),flush=True)
                continue
            raise ValueError("A removed file was accepted")
        cpu=time.process_time()
        start=time.perf_counter()
        ready,data=step(path)
        elapsed=time.process_time()-cpu
        gc.collect()
        m=metrics(ctypes.wintypes.HANDLE(-1))
        print(json.dumps(dict(**data,ms=1000*(ready-start),validation_cpu_ms=1000*elapsed,
                              private=m["private"],rss=m["peakRSS"],handles=m["handles"])),flush=True)

def campaign(args):
    out=OUT/args.name
    out.mkdir(parents=True)
    roots=[args.base.resolve(strict=True),args.target.resolve(strict=True)]
    names=["DustlineJunction","NightfallEvacuation","DangerZone"]
    sources=[(args.fixtures/(n+".SC2Map")).resolve(strict=True) for n in names]
    sums=json.loads((OUT/"environment.json").read_text("utf8"))["sources"]
    meta=dict(start=utc(),pairs=args.pairs,width=12,sources=sums,
              builds=[{n:digest(r/n) for n in ("bin/SC2EditorAccelerator.dll","native.py",
                   "core.py","launch_cache.py","model_catalog.py")} for r in roots])
    save_meta=lambda:(out/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    save_meta()
    assert all(file_hash(p)==sums[p.name] for p in sources)
    data=[]
    with tempfile.TemporaryDirectory(dir=Path(".work").resolve()) as tmp,ExitStack() as stack:
        root=Path(tmp)
        storage=[root/f"Копия {i}.SC2Map" for i in range(12)]
        files={}
        def arrange(i,k):
            doc=storage[i]
            name=sources[k]
            if doc.exists():old=doc.stat().st_mtime_ns
            else:old=None
            scratch=root/"change.tmp"
            shutil.copyfile(name,scratch)
            if old is not None:os.utime(scratch,ns=(old,old))
            assert file_hash(scratch)==sums[name.name]
            os.replace(scratch,doc)
            proof=hashlib.sha256(f"v5-index-3|{doc}|ruRU".encode())
            with doc.open("rb") as stream:hashlib.file_digest(stream,lambda:proof)
            files[i]=(k,proof.hexdigest())
        for i in range(12):arrange(i,2 if i in (4,10) else i%2)
        workers=[stack.enter_context(worker_process(b,root/f"cache{i}",{},__file__)) for i,b in enumerate(roots)]
        def measure(i,arm):
            event=workers[arm](path=str(storage[i]))
            assert event["key"]==files[i][1]
            return event
        for i in range(12):
            assert measure(i,0)["result"]==measure(i,1)["result"]
        for pair in range(args.pairs):
            k=1-files[0][0]
            if pair%4==0:
                # The only deletion is of an owned, generated copy under this temporary directory.
                storage[0].unlink()
                for w in workers:assert w(path=str(storage[0]),missing=True)["missing"]
            arrange(0,k)
            for i in range(12):
                for op in ("switch","repeat"):
                    previous=None
                    for slot in (0,1):
                        arm=slot^(pair&1)
                        event=measure(i,arm)
                        assert previous is None or previous==event["result"]
                        previous=event["result"]
                        data.append(dict(scenario=names[files[i][0]],n=storage[i].stat().st_size,
                                     width=12,pair=pair,slot=slot,arm=arm,event=i,op=op,**event))
            save(out/"data.csv",data)
            print("rotation",pair+1,len(data),flush=True)
        for i,path in enumerate(storage):
            assert file_hash(path)==sums[sources[files[i][0]].name]
    assert all(file_hash(p)==sums[p.name] for p in sources)
    save(out/"summary.csv",stats(data))
    meta.update(end=utc(),queries=len(data),missing_per_build=(args.pairs+3)//4)
    save_meta()

if __name__=="__main__":
    if not __debug__:raise SystemExit("Run without -O")
    if len(sys.argv)>1 and sys.argv[1]=="--worker":serve(*map(Path,sys.argv[2:4]))
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("base",type=Path)
        p.add_argument("fixtures",type=Path)
        p.add_argument("--target",type=Path,default=Path("."))
        p.add_argument("--pairs",type=int,default=22)
        campaign(p.parse_args())
