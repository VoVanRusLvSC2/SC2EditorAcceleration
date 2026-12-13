"""Time the actual Picker queue from a request to a matching result message.

The controls are replaced with read-only values. No Tk or editor is created.
Only generated directory maps are indexed, using isolated cache directories.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import ctypes as c
from ctypes import wintypes as w
from functools import partial
import gc
import json
import os
from pathlib import Path
import queue
import threading
import time
from unittest.mock import patch
from bench_v10_profile import metrics,digest,utc,save,OUT
from bench_v10_pairs import stats
from bench_v10_edit import populate,change
import core
from workload import budget
from model_picker import Picker
from native import SearchIndex
from bench_v10_map import signature

clock=time.perf_counter
class Value:
    def __init__(self,value):self.value=value
    def get(self):return self.value

class Results(queue.SimpleQueue):
    enabled=True
    def put(self,item):
        super().put((*item,clock()))

def measure(doc,cache,case,expected,profile):
    with budget.condition:
        assert not budget.used
        budget.until=0
    core._last_document.cache_clear()
    core._library_components.cache_clear()
    core.components_cache=core.ComponentCache()
    p=Picker.__new__(Picker)
    p.finder=ThreadPoolExecutor(1)
    p.plan="auto"
    p.pid=os.getpid()
    p.events=Results()
    p.window=True
    p.closed=False
    p.version=1
    p.document=doc
    p.map_key=p.map_library=None
    p.generation=0
    p.diagnostic=False
    p.results=[]
    p.asset_query=""
    p.signature=("test",1,False)
    p.context=(None,True)
    p.scene_rows=[]
    p.search_job=None
    row=("Model","Voyager","Voyager.m3","test","Title")
    p.blocks=[([row],SearchIndex(["model voyager voyager.m3 test title"]))]
    p.query=Value("метка-новая")
    p.scope=Value("Data")
    started=threading.Event()
    queued=None
    before=budget.checkpoint
    def trace(*a,**kw):
        started.set()
        return before(*a,**kw)
    observed=[0,0]
    take=budget.slots
    from contextlib import contextmanager
    @contextmanager
    def slots(*a,**kw):
        with take(*a,**kw) as result:
            observed[0]=max(budget.used,observed[0])
            if clock()<budget.until:observed[1]=max(budget.used,observed[1])
            yield result
    model=case in ("models","back")
    env=dict(SC2_ACCEL_DEMAND=str(profile[0]),SC2_ACCEL_SEPARATE_MODELS=str(profile[1]))
    with patch.dict(os.environ,env),patch.object(core,"Library",partial(core.Library,cache=cache,game_cache=cache)),\
           patch.object(budget,"checkpoint",trace),patch.object(budget,"slots",slots):
        gc.collect()
        try:
            if case in ("queued","active","models","back"):
                budget.interact(.32)
            import time as _time
            cpu=_time.process_time()
            begin=clock()
            if case in ("queued","models","back"):
                queued=p.finder.submit(p.prepare_saved,(p.signature,p.version))
                assert started.wait(5)
            if case=="back":
                p.search()
            if model:
                p.query.value="voyager"
                p.scope.value="Модели"
            request=clock()
            p.search()
            p.search_job.result(timeout=30)
            final=None
            while not p.events.empty():
                kind,version,payload,stamp=p.events.get()
                if kind=="search_error":raise AssertionError(payload)
                if kind=="results" and version==p.generation:
                    assert final is None and len(payload)==1
                    if model:assert tuple(payload[0])==row
                    else:assert payload[0][0:2]==("Unit","Unit_0") and payload[0][4]=="Метка-новая",payload
                    final=stamp
            assert final is not None
            if queued:queued.result(timeout=30)
            end=clock()
            actual=p.map_library
            assert actual is not None and actual.keys[doc]==expected
            spent=1000*(_time.process_time()-cpu)
            usage=metrics(w.HANDLE(-1))
            checksum=signature(actual,[])
            return dict(ms=1000*(final-request),total=1000*(end-begin),cpu_ms=spent,
                   workers=observed[0],busy_workers=observed[1],rows=len(actual.rows),
                   handles=usage["handles"],private=usage["private"],rss=usage["peakRSS"],
                   digest=checksum,key=actual.keys[doc])
        finally:
            p.closed=True
            p.request_document(None)
            p.finder.shutdown(wait=True,cancel_futures=True)
            if getattr(p,"_model_finder",None):p._model_finder.shutdown(wait=True,cancel_futures=True)
            assert budget.used==0

def campaign(dest,args):
    dest.mkdir(parents=True)
    root=(Path(".work")/args.name).resolve()
    root.mkdir(parents=True)
    data=[]
    meta=dict(start=utc(),options=vars(args),versions={f:digest(f) for f in
        ["model_picker.py","workload.py","core.py","native.py","bin/SC2EditorAccelerator.dll",__file__]})
    # Strip absolute script paths from evidence.
    meta["versions"]={Path(k).name:v for k,v in meta["versions"].items()}
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    for n in args.sizes:
        doc=root/(str(n)+".SC2Map")
        populate(doc,n)
        change(doc,"changed-token","Метка-новая")
        key=core.fingerprint(doc,"ruRU")
        existing=root/f"prepared{n}"
        warm=core.Library(doc,cache=existing,game_cache=existing)
        expected=signature(warm,[])
        del warm
        for pair in range(args.pairs):
            for i in range(len(args.cases)):
                case=args.cases[(i+pair)%len(args.cases)]
                for slot in (0,1):
                    arm=slot^((pair+int(args.reverse))&1)
                    folder=existing if case=="saved" else root/f"{case}-{n}-{pair}-{arm}"
                    result=measure(doc,folder,case,key,args.options[arm].split(":"))
                    assert result["digest"]==expected
                    data.append(dict(scenario=case,op="first",pair=pair,slot=slot,arm=arm,n=n,width=0,**result))
                save(dest/"data.csv",data)
            assert core.fingerprint(doc,"ruRU")==key
            save(dest/"summary.csv",stats(data+[dict(r,op="total",ms=r["total"]) for r in data]))
            print(n,pair,flush=True)
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("--cases",nargs="+",default=["cold","saved","queued","active","models","back"])
    p.add_argument("--sizes",type=int,nargs="+",default=[1000])
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--options",nargs=2,default=["0:0","4:1"])
    p.add_argument("--reverse",action="store_true")
    args=p.parse_args()
    campaign(OUT/args.name,args)
