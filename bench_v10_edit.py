"""Synthetic saved maps, alternating edits, and complete Library construction.

Every pair observes the same immutable directory revision. No game, GUI,
external dependencies, or map writes outside the generated run directory.
"""
import argparse
import ctypes
import gc
import hashlib
import json
import os
from pathlib import Path
import sys
import time
from contextlib import ExitStack
from bench_v10_profile import metrics,digest,utc,save,OUT
from bench_v10_map import signature
from bench_v10_ready import worker_process
from bench_v10_pairs import stats

DOMAINS=("Unit","Button","Model","Actor","Effect","Abil","Behavior","Sound","Upgrade","Weapon")
def populate(doc,n,split=10,extra=0):
    game=doc/"Base.SC2Data/GameData"
    game.mkdir(parents=True)
    (doc/"ruRU.SC2Data/LocalizedData").mkdir(parents=True)
    (doc/"DocumentInfo").write_text("<DocInfo><Dependencies/></DocInfo>","utf8")
    (doc/"Triggers").write_text('<TriggerData><Element Type="Trigger" Id="A"><Value value="Unit_0"/></Element></TriggerData>',"utf8")
    (doc/"Base.SC2Data/Example.SC2Layout").write_text(
        '<Desc><Frame type="Panel" name="Контейнер"><Frame name="Alpha"/><Frame name="Alpha"/></Frame></Desc>',"utf8")
    for i in range(extra):
        name=game/f"Batch{i:05d}Data.xml"
        name.write_text(f'<Catalog><CUnit id="batch_{i}"><Name value="B/{i}"/></CUnit></Catalog>',"utf8")
    for pos,domain in enumerate(DOMAINS[:split]):
        with (game/(domain+"Data.xml")).open("w",encoding="utf8") as file:
            file.write("<Catalog>")
            for i in range(pos,n,split):
                file.write(f'<C{domain} id="{domain}_{i}"><Name value="U/{i}"/>'
                           f'<Field value="{i%143}"/><Unit value="Unit_{i//10*10}"/>'
                           f'<Type value="Tests/Model {i%40}"/><Flag value="1"/></C{domain}>')
            file.write("</Catalog>")

def change(doc,step,label):
    (doc/"ruRU.SC2Data/LocalizedData/GameStrings.txt").write_text(
        f"U/0={label}\nTrigger/Name/A=Пуск\n","utf8")
    file=doc/"Base.SC2Data/GameData/UnitData.xml"
    text=file.read_text("utf8")
    start=text.index('<Field value="')+len('<Field value="')
    end=text.index('"',start)
    file.write_text(text[:start]+step+text[end:],"utf8")

def worker(build,cache):
    sys.path.insert(0,str(build))
    os.environ["SC2_ACCEL_CACHE"]=str(cache)
    from bench_v10_job import CpuFamily
    family=CpuFamily()
    import core,native
    assert Path(core.__file__).resolve().parent==build
    print(json.dumps({"started":True,"build":digest(build/"bin/SC2EditorAccelerator.dll")}),flush=True)
    def trial(task):
        doc=Path(task["doc"])
        n=task["n"]
        active=cache/str(n)/str(task["epoch"])
        if task["op"]=="initial":
            core.components_cache=core.ComponentCache()
            if hasattr(core,"snapshots"):
                core.snapshots.cache_clear()
            if hasattr(core,"_library_components"):
                core._library_components.cache_clear()
            if hasattr(core,"_last_document"):
                core._last_document.cache_clear()
        gc.collect()
        h=ctypes.wintypes.HANDLE(-1)
        before=metrics(h)
        a=family.snapshot()
        cpu=time.process_time()
        start=time.perf_counter()
        lib=core.Library(doc,cache=active,game_cache=cache)
        built=time.perf_counter()
        match=lib.search(task["label"],"Data")
        prop=lib.search(task["change"],"Data")
        end=time.perf_counter()
        cpu=time.process_time()-cpu
        b=family.snapshot()
        after=metrics(h)
        assert len(match)==1 and lib.rows[match[0]][:3]==("Unit","Unit_0",task["label"])
        assert task["change"] in lib.rows[match[0]][6]
        assert len(lib.rows)==n+4+task.get("extra",0),(n,len(lib.rows))
        assert len(lib.search("Alpha","UI"))==2
        frozen=core.snapshots().size if hasattr(core,"snapshots") else 0
        if hasattr(core,"_library_components"):
            frozen+=core._library_components().size+getattr(core._library_components(),"text_size",0)
        data=signature(lib,[])
        key=lib.keys[doc]
        return dict(ms=(end-start)*1000,build_ms=(built-start)*1000,query_ms=(end-built)*1000,
                    cpu_ms=b[0]-a[0],local_cpu_ms=cpu*1000,spawned=b[1]-a[1],
                    peak_family_commit=b[2],live_after=b[3],private=after["private"],rss=after["peakRSS"],
                    delta=after["private"]-before["private"],handles=after["handles"],
                    handles_delta=after["handles"]-before["handles"],result=data,key=key,rows=len(lib.rows),
                    file_bytes=(active/"index"/(key+".z")).stat().st_size,
                    json_cache=core.components_cache.size,frozen_cache=frozen)
    for line in sys.stdin:
        print(json.dumps(trial(json.loads(line))),flush=True)
    family.close()

def campaign(name,builds,opts,pairs,sizes,reverse,cases,split=10,extra=0):
    dest=OUT/name
    dest.mkdir(parents=True)
    root=(Path(".work")/name).resolve()
    root.mkdir(parents=True)
    trials=[]
    settings=[{"SC2_ACCEL_XML_KIB":"0",**o} for o in opts]
    meta=dict(start=utc(),cpu="Windows job (parent and children)",sizes=sizes,pairs=pairs,reverse=reverse,settings=settings,cases=cases,split=split,extra=extra,
              builds=[{f:digest(b/f) for f in ("bin/SC2EditorAccelerator.dll","native.py",
                         "launch_cache.py","core.py","model_catalog.py","frozen_components.py","row_assembly.py",
                         "source_manifest.py","component_queue.py","component_json.py","gc_phase.py")
                         if (b/f).is_file()} for b in builds])
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    for n in sizes:
        with ExitStack() as stack:
            workers=[stack.enter_context(worker_process(b,root/f"cache{i}",settings[i],__file__))
                     for i,b in enumerate(builds)]
            doc=root/(str(n)+".SC2Map")
            populate(doc,n,split,extra)
            epoch=0
            for pair in range(pairs):
                if "initial" in cases or pair==0:
                    epoch+=1
                    step=f"changed-token-{pair:05d}-a"
                    label=f"Метка-{pair:05d}-A"
                    change(doc,step,label)
                    if "initial" not in cases:
                        warm=[fn(doc=str(doc),extra=extra,n=n,epoch=epoch,op="initial",label=label,change=step) for fn in workers]
                        assert warm[0]["result"]==warm[1]["result"]
                for op in cases:
                    if op=="translation":
                        label=f"Метка-{pair:05d}-B"
                        (doc/"ruRU.SC2Data/LocalizedData/GameStrings.txt").write_text(
                            f"U/0={label}\nTrigger/Name/A=Пуск\n","utf8")
                    if op=="component":
                        step=f"changed-token-{pair:05d}-b"
                        change(doc,step,label)
                    expected=None
                    for slot in (0,1):
                        arm=slot^((pair+int(reverse))&1)
                        data=workers[arm](doc=str(doc),extra=extra,n=n,epoch=epoch,op=op,label=label,change=step)
                        check=(data["key"],data["result"])
                        if expected is not None:assert check==expected,(n,op,pair)
                        expected=check
                        trials.append(dict(scenario="edited",op=op,n=n,width=0,pair=pair,arm=arm,slot=slot,**data))
                    save(dest/"data.csv",trials)
                print(n,pair,"ok",flush=True)
                save(dest/"summary.csv",stats(trials))
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    if len(sys.argv)>1 and sys.argv[1]=="--worker":
        worker(Path(sys.argv[2]),Path(sys.argv[3]))
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("--base",type=Path,default=Path("."))
        p.add_argument("--target",type=Path,default=Path("."))
        p.add_argument("--cases",nargs="+",default=["initial","translation","component","same"])
        p.add_argument("--sizes",type=int,nargs="+",default=[1000,5000,20000,50000])
        p.add_argument("--pairs",type=int,default=7)
        p.add_argument("--reverse",action="store_true")
        p.add_argument("--extra",type=int,default=0)
        p.add_argument("--split",type=int,choices=range(1,11),default=10)
        p.add_argument("--control",default="{}")
        p.add_argument("--options",default='{"SC2_ACCEL_FREEZE":"ro"}')
        a=p.parse_args()
        campaign(a.name,[a.base.resolve(),a.target.resolve()],[json.loads(a.control),json.loads(a.options)],
                 a.pairs,a.sizes,a.reverse,a.cases,a.split,a.extra)
