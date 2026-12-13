"""Measure cancellation from a different Python thread, without a UI or a device."""
from concurrent.futures import ThreadPoolExecutor
import argparse
import json
import threading
import time
from bench_v10_profile import OUT, digest, save, utc
from bench_v10_search import active, load_v9, native, V9, result_positions
from bench_v10_pairs import stats

def trial(module,index,pool,team):
    entered=threading.Event()
    superseded=threading.Event()
    def cancelled():
        if not entered.is_set():
            entered.set()
        return superseded.is_set()
    def task():
        try:
            # Absent query requires the entire view. Half the terms share a prefix.
            result=result_positions(index,("assets","no_such_item_xyz"),team,cancelled)
            ended=time.perf_counter_ns()
            assert result==[]
            return ended,False
        except InterruptedError:
            return time.perf_counter_ns(),True
    old=getattr(index,"_recent",None)
    before=index._previous
    start=time.perf_counter_ns()
    work=pool.submit(task)
    assert entered.wait(10)
    moment=time.perf_counter_ns()
    superseded.set()
    ended,interrupted=work.result(timeout=30)
    assert not module.budget.used
    if interrupted:
        assert old is getattr(index,"_recent",None)
        assert before is index._previous
    return dict(ms=max(0,ended-moment)/1e6,dispatched=(moment-start)/1e6,previous_ms=(ended-start)/1e6,
                aborted=int(interrupted),already_finished=int(ended<=moment))

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("name")
    parser.add_argument("--options",type=json.loads,default={})
    parser.add_argument("--pairs",type=int,default=7)
    parser.add_argument("--events",type=int,default=16)
    parser.add_argument("--size",type=int,default=280000)
    parser.add_argument("--teams",type=int,nargs="+",default=[1,2,4,8,16])
    parser.add_argument("--steps",type=int,nargs="+",default=[16384,32768,65536,131072])
    parser.add_argument("--original",action="store_true")
    args=parser.parse_args()
    folder=OUT/args.name
    folder.mkdir(exist_ok=False,parents=True)
    reference=load_v9(V9) if args.original else native
    meta=dict(start=utc(),args=vars(args),versions=[(digest(mod.DLL),digest(mod.__file__))
                                                   for mod in (reference,native)])
    (folder/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    n=args.size
    rows=[f"assets/models/unit/Поиск/{i:08d}/no_such_item/{i%1024}.m3" for i in range(n)]
    with active({} if args.original else args.options,reference):
        base=reference.SearchIndex(rows)
    with active(args.options,native):
        candidate=native.SearchIndex(rows)
    records=[]
    with ThreadPoolExecutor(1) as pool:
        for team in args.teams:
            for step in args.steps:
                for pair in range(args.pairs):
                    for slot in (0,1):
                        arm=(pair&1)^slot
                        module,index=(native,candidate) if arm else (reference,base)
                        config={**args.options,"PAGE_STEP":step} if arm else ({} if args.original else args.options)
                        with active(config,module):
                            if pair==0:trial(module,index,pool,team)
                            for event in range(args.events):
                                r=trial(module,index,pool,team)
                                records.append(dict(arm=arm,pair=pair,slot=slot,event=event,
                                               scenario=f"team{team}",op="cancel",width=step,n=n,**r))
                save(folder/"data.csv",records)
                # If a query won the race it cannot be counted as a zero-cost cancellation.
                aborted=[r for r in records if r["aborted"]]
                if aborted:
                    save(folder/"summary.csv",stats(aborted))
                print(team,step,len(aborted),len(records),flush=True)
    meta.update(end=utc(),cancelled=sum(r["aborted"] for r in records),events=len(records))
    (folder/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
if __name__=="__main__":
    main()
