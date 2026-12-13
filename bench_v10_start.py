"""Trace the saved-document and model indexers on disposable fixture copies."""
import argparse
import hashlib
import json
import os
import shutil
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from unittest.mock import patch
from contextlib import ExitStack
from bench_v10_profile import OUT, digest, save, utc

def profile(reference, fixtures, lab):
    sys.path.insert(0,str(reference))
    os.environ.update(SC2_ACCEL_CACHE=str(lab/"cache"), SC2_ACCEL_XML_KIB="0")
    import core, archive, model_catalog, native, launch_cache
    assert Path(core.__file__).resolve().parent==reference
    assert core.ARCHIVE.is_file()
    samples=[]
    summary=[]
    origin=None
    def mark(event,start,**extra):
        samples.append(dict(fixture=doc.stem,scenario=scenario,event=event,
                            start_ms=1000*(start-origin),duration_ms=1000*(time.perf_counter()-start),
                            thread=threading.current_thread().name,**extra))
    def measure(name,fn):
        def measured(*a,**kw):
            t=time.perf_counter()
            result=fn(*a,**kw)
            detail={}
            if name in ("fingerprint","build","model-build","stamp","key"):
                detail["source"]=Path(a[0]).name
            if name in ("read-open","decompress","json","compress","parse"):
                if isinstance(result,bytes):detail["outputBytes"]=len(result)
                if isinstance(a[0],bytes):detail["inputBytes"]=len(a[0])
            mark(name,t,**detail)
            return result
        return measured
    def trace():
        session=ExitStack()
        for mod,fn,name in [(core,"fingerprint","fingerprint"),(core,"run","inspect"),
                            (core,"build","build"),(model_catalog,"build","model-build"),
                            (core,"parse_component","parse"),(archive,"read_open","read-open"),
                            (launch_cache,"index_key","key"),(model_catalog,"source_stamp","stamp"),
                            (core.zlib,"decompress","decompress"),(core.zlib,"compress","compress"),
                            (core.json,"loads","json"),(native.SearchIndex,"__init__","search-index")]:
            session.enter_context(patch.object(mod,fn,measure(name,getattr(mod,fn))))
        return session
    meta=dict(start=utc(),native=digest(native.DLL),core=digest(reference/"core.py"),
              launch=digest(reference/"launch_cache.py"),processXml=False,workers=native.WORKERS)
    for fixture in ("DustlineJunction","DangerZone"):
        source=fixtures/(fixture+".SC2Map")
        doc=lab/source.name
        before=digest(source)
        shutil.copyfile(source,doc)
        assert before==digest(doc)
        def document():
            t=time.perf_counter()
            lib=core.Library(doc,cache=lab/"cache",game_cache=lab/"cache")
            mark("library",t,rows=len(lib.rows))
            hits=lib.search("a")
            mark("first-document-result",t,hits=len(hits))
            return lib,hits
        def models():
            t=time.perf_counter()
            it=model_catalog.batches(doc,installed=False)
            try:
                rows=next(it)
                mark("first-model-batch",t,rows=len(rows))
                return rows
            finally:
                it.close()
        expected=None
        for scenario in ("empty","warm-sequential","warm-concurrent","primed","reuse","after-expiry"):
            if scenario!="reuse":
                launch_cache._warm=None
            origin=time.perf_counter()
            with trace():
                if scenario=="primed":
                    launch_cache.prime(doc)
                if scenario in ("empty","warm-sequential"):
                    result=document()
                    model=models()
                else:
                    with ThreadPoolExecutor(1) as pool:
                        first=pool.submit(models)
                        result=document()
                        model=first.result()
            elapsed=1000*(time.perf_counter()-origin)
            lib,hits=result
            checksum=hashlib.sha256(json.dumps([lib.rows,lib.terms,hits,model],ensure_ascii=False,
                                                sort_keys=True).encode()).hexdigest()
            if expected is None: expected=checksum
            assert checksum==expected
            rows=[s for s in samples if s['fixture']==fixture and s['scenario']==scenario]
            reads=[r for r in rows if r["event"]=="fingerprint" and r["source"]==doc.name]
            summary.append(dict(fixture=fixture,scenario=scenario,rows=len(lib.rows),models=len(model),
                                digest=checksum,hash_count=len(reads),hash_thread_ms=sum(r["duration_ms"] for r in reads),
                                elapsed_ms=elapsed))
            print(fixture,scenario,len(reads),round(elapsed,2),flush=True)
            save(OUT/"start9-summary.csv",summary)
            (OUT/"start9-events.jsonl").write_text("".join(json.dumps(s)+"\n" for s in samples),"utf8")
        assert digest(doc)==before==digest(source)
    meta["end"]=utc()
    (OUT/"start9-meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("reference",type=Path)
    p.add_argument("fixtures",type=Path)
    args=p.parse_args()
    lab=Path(".work")/f"startup9-{os.getpid()}"
    lab.mkdir(parents=True)
    profile(args.reference.resolve(strict=True),args.fixtures.resolve(strict=True),lab.resolve())
