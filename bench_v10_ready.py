"""Replay the CPU work of preparing a model search. No editor or window.
Passive local CASC cache copies only. Never fetch dependencies or render assets.
"""
import argparse
import ctypes
import functools
import gc
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack, contextmanager
from bench_v10_profile import OUT, metrics, save, digest, utc
from bench_v10_map import file_hash, checksum
from bench_v10_pairs import stats

CASES=("local-empty","launch-empty","launch-saved","serial","concurrent","defer",
       "model-only","reuse","ready-document")
CLOCK=time.perf_counter

def worker(build,cache):
    os.environ["SC2_ACCEL_CACHE"]=str(cache)
    sys.path.insert(0,str(build))
    import catalog_launch, core, native, model_catalog, launch_cache
    from model_picker import searchable
    from casc import catalog_root
    assert Path(core.__file__).resolve().parent==build and Path(native.__file__).resolve().parent==build
    assert model_catalog.CACHE==core.CACHE==cache
    def unavailable(*a,**kw):
        raise RuntimeError("Missing offline cache copy. This trial cannot request new data.")
    model_catalog.casc_reader=unavailable
    exe=core.GAME/"Support64/SC2Editor_x64.exe"
    def trial(task):
        doc=Path(task["doc"])
        op=task["scenario"]
        assert doc.is_file()
        if op in ("local-empty","launch-empty"):
            key=core.fingerprint(doc,"ruRU")
            # Only the single generated row file inside this trial's copy.
            (cache/"model-rows-v1"/(key+".z")).unlink(missing_ok=True)
        if op!="reuse":
            launch_cache._warm=None
        else:
            assert launch_cache.index_key(doc,"ruRU")==task["key"]
        gc.collect()
        handle=ctypes.wintypes.HANDLE(-1)
        before=metrics(handle)
        cpu=time.process_time()
        start=CLOCK()
        def stamp():return 1000*(CLOCK()-start)
        def synthetic_read():
            actual=file_hash(doc)
            return stamp(),actual
        def search_models():
            first=None
            prepared=None
            all_rows=[]
            blocks=[]
            matches=[]
            queue={}
            for rows in model_catalog.batches(doc,installed=False,watched=queue):
                if prepared is None:prepared=stamp()
                if not rows:continue
                texts=[searchable(row) for row in rows]
                idx=native.SearchIndex(texts)
                flags=idx.find(["m3"])
                hit=flags.find(1)
                if hit>=0 and first is None:first=stamp()
                matches.append(bytes(flags))
                blocks.append(len(rows))
                all_rows.extend(rows)
            return first,stamp(),prepared,blocks,all_rows,matches,queue
        verify=None
        reader=None
        document=None
        prime=None
        if op in ("launch-empty","launch-saved","serial","concurrent","defer"):
            if op!="serial":
                prime=launch_cache.prime(doc)
            assert catalog_launch.compatibility(exe)=="compatible"
            verify=stamp()
        if op=="serial":
            prime=launch_cache.prime(doc)
        if op=="concurrent":
            with ThreadPoolExecutor(1) as pool:
                job=pool.submit(synthetic_read)
                result=search_models()
                reader=job.result()
        else:
            if op=="defer":reader=synthetic_read()
            result=search_models()
        if op=="ready-document":
            lib=core.Library(doc,cache=cache,game_cache=cache)
            hits=lib.search("a")
            document=(stamp(),hits)
        if prime is not None:
            prime.result(timeout=30)
        wall=stamp()
        cpu=1000*(time.process_time()-cpu)
        after=metrics(handle)
        first,ready,prepared,blocks,rows,masks,queue=result
        assert first is not None and model_catalog.current_sources(queue)
        assert b"".join(masks)==bytes("m3" in searchable(row) for row in rows)
        if reader:assert reader[1]==task["sha"]
        return dict(total=wall,first=first,ready=ready,local=prepared,verify=verify,
                    read=reader[0] if reader else None,document=document[0] if document else None,
                    blocks="|".join(map(str,blocks)),result=checksum(rows),count=len(rows),
                    search=hashlib.sha256(b"".join(masks)).hexdigest(),
                    docHits=checksum(document[1]) if document else None,watched=len(queue),
                    cpu_ms=cpu,private=after["private"],rss=after["peakRSS"],
                    delta=after["private"]-before["private"],handles=after["handles"],
                    handles_delta=after["handles"]-before["handles"])
    print(json.dumps({"started":True,"build":digest(build/"bin/SC2EditorAccelerator.dll")}),flush=True)
    for line in sys.stdin:
        print(json.dumps(trial(json.loads(line))),flush=True)

@contextmanager
def worker_process(build,cache,opts,script=__file__):
    env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_ACCEL_","SC2_CATALOG_"))}
    env.update(opts)
    args=[sys.executable,"-B","-X","utf8",str(Path(script).resolve()),"--worker",str(build),str(cache)]
    with sp.Popen(args,stdin=sp.PIPE,stdout=sp.PIPE,text=True,encoding="utf-8",env=env) as proc:
        try:
            state=json.loads(proc.stdout.readline())
            assert state["started"] and state["build"]==digest(build/"bin/SC2EditorAccelerator.dll")
            def command(**payload):
                proc.stdin.write(json.dumps(payload)+"\n")
                proc.stdin.flush()
                line=proc.stdout.readline()
                if not line:
                    raise RuntimeError("Offline worker ended")
                return json.loads(line)
            yield command
        finally:
            proc.stdin.close()
            try:proc.wait(20)
            except sp.TimeoutExpired:
                proc.kill()
                proc.wait()

def report(data):
    totals=[]
    for row in data:
        for key in ("first","ready","local","total","read","verify","document"):
            if row[key] is not None:
                totals.append(dict(row,op=key,ms=row[key]))
    return stats(totals)

def campaign(name,builds,fixtures,cache_path,scenarios,pairs,reverse,settings,documents):
    import core
    from casc import catalog_root
    dest=OUT/name
    dest.mkdir(parents=True)
    root=(Path(".work")/name).resolve()
    root.mkdir(parents=True)
    meta=dict(start=utc(),scenarios=scenarios,pairs=pairs,reverse=reverse,
              settings=settings,builds=[{f:digest(b/f) for f in ("bin/SC2EditorAccelerator.dll","native.py",
                         "launch_cache.py","core.py","model_catalog.py","archive_identity.py",
                         "model_picker.py","archive_manifest.py") if (b/f).is_file()} for b in builds])
    reference=catalog_root(cache_path)/"model-index-v2"
    assert reference.is_dir()
    meta["deps"]={p.relative_to(reference).as_posix():digest(p) for p in reference.rglob("*.z")}
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    sha=json.loads((OUT/"environment.json").read_text("utf8"))["sources"]
    all_trials=[]
    with ExitStack() as stack:
        workers=[]
        for i,b in enumerate(builds):
            cache=root/f"cache{i}"
            folder=catalog_root(cache)/"model-index-v2"
            shutil.copytree(reference,folder)
            assert meta["deps"]=={p.relative_to(folder).as_posix():digest(p) for p in folder.rglob("*.z")}
            workers.append(stack.enter_context(worker_process(b,cache,settings[i])))
        for title in documents:
            source=fixtures/(title+".SC2Map")
            doc=root/source.name
            assert file_hash(source)==sha[source.name]
            shutil.copyfile(source,doc)
            values=dict(doc=str(doc),sha=sha[source.name],key=core.fingerprint(doc,"ruRU"))
            warm=[w(scenario="ready-document",**values) for w in workers]
            checkkeys=("blocks","result","count","search","watched")
            assert all(warm[0][k]==warm[1][k] for k in checkkeys+("docHits",))
            for pair in range(pairs):
                for i in range(len(scenarios)):
                    case=scenarios[(i+pair)%len(scenarios)]
                    for slot in (0,1):
                        arm=slot^((pair+int(reverse))&1)
                        row=workers[arm](scenario=case,**values)
                        assert all(row[k]==warm[0][k] for k in checkkeys)
                        if case=="ready-document":assert row["docHits"]==warm[0]["docHits"]
                        all_trials.append(dict(scenario=title+"-"+case,n=doc.stat().st_size,width=0,
                                               pair=pair,arm=arm,slot=slot,**row))
                    save(dest/"data.csv",all_trials)
                print(title,pair,warm[0]["blocks"],flush=True)
                save(dest/"summary.csv",report(all_trials))
            assert file_hash(source)==sha[source.name]==file_hash(doc)
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    if len(sys.argv)>1 and sys.argv[1]=="--worker":
        worker(Path(sys.argv[2]),Path(sys.argv[3]))
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("base",type=Path)
        p.add_argument("fixtures",type=Path)
        p.add_argument("cache",type=Path)
        p.add_argument("--target",type=Path,default=Path("."))
        p.add_argument("--pairs",type=int,default=7)
        p.add_argument("--cases",nargs="+",choices=CASES,default=CASES)
        p.add_argument("--reverse",action="store_true")
        p.add_argument("--options",default="{}")
        p.add_argument("--maps",nargs="+",default=["DustlineJunction","DangerZone"])
        a=p.parse_args()
        campaign(a.name,[a.base.resolve(),a.target.resolve()],a.fixtures.resolve(),a.cache.resolve(),
                 a.cases,a.pairs,a.reverse,[{},json.loads(a.options)],a.maps)
