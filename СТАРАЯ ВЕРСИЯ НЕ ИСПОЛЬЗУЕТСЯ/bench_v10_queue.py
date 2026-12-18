"""CPU-only parser backlog and generation switch. One fresh process per arm."""
import argparse, json, os, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from time import perf_counter as clock, process_time
from threading import Lock, Event
from bench_v10_profile import utc, OUT, run, digest, save
from bench_v10_pairs import stats
from component_queue import ordered_components


def worker(case, n, width, workers):
    from core import parse_component
    from workload import budget
    stop = Event()
    lock = Lock()
    done, submitted = 0, 0
    when = None
    content = b'<Catalog><CUnit id="A"><Name value="U/1"/></CUnit></Catalog>'
    def parse(i):
        nonlocal done, when
        with budget.slots(workers, cancelled=stop.is_set):
            data = parse_component("Base.SC2Data/GameData/UnitData.xml", content, "ruRU")
            with lock:
                done += 1
                if case == "switch" and done == 32:
                    when = clock()
                    stop.set()
            return i, data

    class Pool(ThreadPoolExecutor):
        def submit(self,*args,**kw):
            nonlocal submitted
            submitted += 1
            return super().submit(*args,**kw)
    count = 0
    wall = clock()
    cpu = process_time()
    try:
        with Pool(max_workers=workers) as pool:
            for i,data in ordered_components(pool, parse, range(n), width, stop.is_set):
                assert i == count and data[0][0][1] == "A"
                count += 1
    except InterruptedError:
        assert stop.is_set()
    elapsed = clock()
    assert not budget.used
    if case=="switch":
        assert stop.is_set() and 32<=done<=32+workers-1 and count<=done
    else:
        assert done==count==n
    from bench_v10_profile import metrics
    from ctypes import c_void_p
    sample = metrics(c_void_p(-1))
    print(json.dumps(dict(private=sample["peakCommit"],rss=sample["peakRSS"],
                     handles=sample["handles"],ms=(elapsed-wall)*1000, cpu_ms=(process_time()-cpu)*1000, submitted=submitted,
                     parsed=done, accepted=count, lag=(elapsed-when)*1000 if when else 0)))

def campaign(args):
    folder=OUT/args.name
    folder.mkdir(parents=True)
    metadata=dict(start=utc(),settings=vars(args),sha256={p:digest(Path(p)) for p in
                    ("core.py","component_queue.py","workload.py","bench_v10_queue.py")})
    data=[]
    for n in args.sizes:
        for i in range(args.pairs):
            for case in args.cases:
                for slot in (0,1):
                    arm=slot^((i+int(args.reverse))&1)
                    width=(args.a,args.b)[arm]
                    stdout,info=run([sys.executable,"-B",__file__,"--worker",case,
                                     str(n),str(width),str(args.workers)],os.environ.copy())
                    result=json.loads(stdout)
                    result["process_ms"]=info["wall_ms"]
                    data.append(dict(scenario="components",op=case,n=n,width=args.workers,pair=i,arm=arm,
                                     slot=slot,window=width,**result))
                    if case=="switch":
                        data.append({**data[-1],"op":"drain","ms":result["lag"]})
            save(folder/"data.csv", data)
            save(folder/"summary.csv", stats(data))
            print(n,i,"ok",flush=True)
    metadata["end"]=utc()
    (folder/"meta.json").write_text(json.dumps(metadata,indent=2),"utf8")

if __name__=="__main__":
    if sys.argv[1]=="--worker":
        worker(sys.argv[2],*map(int,sys.argv[3:]))
    else:
        p=argparse.ArgumentParser()
        p.add_argument("name")
        p.add_argument("--cases",nargs="+",default=["normal","switch"])
        p.add_argument("--pairs",type=int,default=7)
        p.add_argument("--workers",type=int,default=8)
        p.add_argument("--a",type=int,default=0)
        p.add_argument("--b",type=int,default=32)
        p.add_argument("--sizes",type=int,nargs="+",default=[1000,5000])
        p.add_argument("--reverse",action="store_true")
        campaign(p.parse_args())
