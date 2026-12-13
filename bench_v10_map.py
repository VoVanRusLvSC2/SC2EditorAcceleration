"""V9/V10 saved-map trials. Child processes only load the CPU modules.

The optional foreground task reads the fixture and checks its SHA. Its completion
is NOT an editor/map-ready event. No game process, scene or device is created.
"""
import argparse
import csv
import ctypes
import functools
import gc
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
import time
from concurrent.futures import ThreadPoolExecutor

from bench_v10_profile import OUT, digest, run, save, utc, metrics
from bench_v10_pairs import stats

CLOCK=time.perf_counter
COLD=("together","competing","later","separate")
SCENARIOS=("empty","saved","sequential","concurrent","prime","foreground-first",
           "foreground-overlap","primed-repeat","unprimed-repeat")
FIXTURES=("DustlineJunction","DangerZone")

def file_hash(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f,"sha256").hexdigest()

def checksum(value):
    return hashlib.sha256(json.dumps(value,ensure_ascii=False,sort_keys=True).encode()).hexdigest()

def signature(lib,model):
    return checksum([lib.rows,lib.terms,lib.warnings,[(k,list(v[0])) for k,v in lib.groups.items()],
                     list(lib.paths.items()),sorted(lib.references.items()),sorted(lib.symbol_references.items()),
                     sorted(lib.properties.items()),model,
                     [(group,query,lib.search(query,group))
                       for group in lib.groups for query in ("a","мар","unit","zzzzzz","/")]])

def trial(build,document,cache,scenario):
    os.environ["SC2_ACCEL_CACHE"]=str(cache)
    sys.path.insert(0,str(build))
    import core, model_catalog, native, launch_cache
    assert Path(core.__file__).resolve().parent==build and Path(native.DLL).resolve().parent.parent==build
    assert core.CACHE==cache and model_catalog.CACHE==cache
    reads=[]
    if scenario in COLD:
        full=core.fingerprint
        def count(path,*args,**kwargs):
            if path==document:
                reads.append(CLOCK())
            return full(path,*args,**kwargs)
        core.fingerprint=count
        if getattr(model_catalog,"fingerprint",None) is full:
            model_catalog.fingerprint=count
    def load_doc():
        lib=core.Library(document,cache=cache,game_cache=cache)
        result=lib.search("a")
        return lib,result,CLOCK()
    def load_models():
        source=model_catalog.batches(document,installed=False)
        try:
            return next(source),CLOCK()
        finally:
            source.close()
    def foreground():
        return file_hash(document),CLOCK()
    if scenario in ("primed-repeat","unprimed-repeat"):
        if scenario=="primed-repeat":
            launch_cache.prime(document)
        load_doc()
        load_models()
        gc.collect()
    h=ctypes.wintypes.HANDLE(-1)
    before=metrics(h)
    start_cpu=time.process_time()
    start=CLOCK()
    wall=launch_cache.prime(document) if scenario in ("prime","foreground-overlap") else None
    load=None
    model=None
    if scenario=="foreground-first":
        load=foreground()
        wall=launch_cache.prime(document)
    if scenario in ("concurrent","prime","foreground-overlap","foreground-first","together","competing","later"):
        with ThreadPoolExecutor(2) as pool:
            if scenario=="later":
                d=pool.submit(load_doc)
                time.sleep(.060)
            m=pool.submit(load_models)
            if scenario=="later":
                lib,hits,ready=d.result()
            elif scenario in ("foreground-overlap","competing"):
                d=pool.submit(load_doc)
                load=foreground()
                lib,hits,ready=d.result()
            else:
                lib,hits,ready=load_doc()
            model,mready=m.result()
    else:
        lib,hits,ready=load_doc()
        if scenario!="saved":
            model,mready=load_models()
    if wall is not None:
        wall.result(timeout=30)
    done=CLOCK()
    cpu=time.process_time()-start_cpu
    usage=metrics(h)
    assert hits==lib.search("a")
    if load:
        assert load[0]==os.environ["SC2_FIXTURE_SHA"]
    def ms(timestamp):
        return 1000*(timestamp-start)
    result=dict(ms=ms(done),hashes=len(reads) if scenario in COLD else None,doc_ms=ms(ready),model_ms=ms(mready) if model is not None else None,
                read_ms=ms(load[1]) if load else None,cpu_ms=cpu*1000,private=usage["private"],
                delta=usage["private"]-before["private"],rss=usage["peakRSS"],
                handles=usage["handles"],handle_delta=usage["handles"]-before["handles"],
                rows=len(lib.rows),models=len(model) if model is not None else None,
                digest=signature(lib,model),search=checksum(hits))
    print(json.dumps(result),flush=True)

def summarize(rows):
    by= []
    for row in rows:
        for metric in ("ms","doc_ms","model_ms","read_ms","process_ms"):
            if row.get(metric) is not None:
                by.append(dict(row,op=metric,ms=float(row[metric])))
    return stats(by)

def benchmark(name,builds,fixtures,scenarios,pairs,documents,reverse,share=None):
    dest=OUT/name
    dest.mkdir(parents=True)
    work=(Path(".work")/name).resolve()
    work.mkdir(parents=True)
    measurements=[]
    config=dict(start=utc(),share=share,scenarios=scenarios,pairs=pairs,reverse=reverse,
                builds=[{f:digest(b/f) for f in ("bin/SC2EditorAccelerator.dll","native.py",
                         "launch_cache.py","core.py","model_catalog.py","archive_identity.py") if (b/f).is_file()}
                         for b in builds])
    (dest/"meta.json").write_text(json.dumps(config,indent=2),"utf8")
    hashes=json.loads((OUT/"environment.json").read_text("utf8"))["sources"]
    for title in documents:
        src=fixtures/(title+".SC2Map")
        doc=work/src.name
        assert file_hash(src)==hashes[src.name]
        shutil.copyfile(src,doc)
        assert file_hash(doc)==hashes[src.name]
        env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_ACCEL_","SC2_CATALOG_"))}
        env.update(SC2_FIXTURE_SHA=hashes[src.name],TMP=str(work),TEMP=str(work))
        cache=work/("warm-"+title)
        def execute(build,folder,op,arm=0):
            if share:
                env["SC2_ACCEL_SHARE_VERIFY"]=share[arm]
            args=[sys.executable,"-B","-X","utf8",str(Path(__file__).resolve()),
                  "--child",str(build),str(doc),str(folder),op]
            output,meta=run(args,env)
            data=json.loads(output.strip().splitlines()[-1])
            return dict(data,start=meta["start"],end=meta["end"],process_ms=meta["wall_ms"],
                        process_cpu=meta["cpu_ms"],peak_rss=meta["peakRSS"],peak_private=meta["private"])
        expected=execute(builds[0],cache,"empty")
        for pair in range(pairs):
            for i in range(len(scenarios)):
                op=scenarios[(i+pair)%len(scenarios)]
                reference=None
                for slot in (0,1):
                    arm=(pair+int(reverse))%2 ^ slot
                    folder=(work/f"{op}-{title}-{pair}-{arm}") if op=="empty" or op in COLD else cache
                    data=execute(builds[arm],folder,op,arm)
                    assert data["rows"]==expected["rows"] and data["search"]==expected["search"]
                    if op!="saved":
                        assert data["digest"]==expected["digest"],(op,title,pair,arm,data["digest"])
                    if reference is None:
                        reference=data["digest"]
                    assert data["digest"]==reference
                    row=dict(scenario=title+"-"+op,n=doc.stat().st_size,width=0,pair=pair,slot=slot,arm=arm,**data)
                    measurements.append(row)
                    save(dest/"data.csv",measurements)
                print(title,pair,op,*[round(r["ms"],2) for r in measurements[-2:]],flush=True)
            save(dest/"summary.csv",summarize(measurements))
        assert file_hash(doc)==hashes[src.name]==file_hash(src)
    config["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(config,indent=2),"utf8")

if __name__=="__main__":
    if len(sys.argv)>1 and sys.argv[1]=="--child":
        trial(*map(Path,sys.argv[2:5]),sys.argv[5])
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("base",type=Path)
        p.add_argument("fixtures",type=Path)
        p.add_argument("--target",type=Path,default=Path("."))
        p.add_argument("--cases",nargs="+",choices=SCENARIOS+COLD,default=SCENARIOS)
        p.add_argument("--pairs",type=int,default=7)
        p.add_argument("--maps",nargs="+",default=FIXTURES)
        p.add_argument("--reverse",action="store_true")
        p.add_argument("--share",nargs=2,choices=("0","1"))
        args=p.parse_args()
        benchmark(args.name,[args.base.resolve(strict=True),args.target.resolve(strict=True)],
                  args.fixtures.resolve(strict=True),args.cases,args.pairs,args.maps,args.reverse,args.share)
