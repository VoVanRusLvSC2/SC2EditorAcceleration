"""Differential replay, including overlapping calls sharing a single group view."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from functools import lru_cache
import hashlib
import itertools
import json
import random
from unittest.mock import patch

import native
from bench_v10_profile import OUT,digest,utc

def replay(seed,size,count,workers):
    rng=random.Random(seed)
    rows=[f"юнит {k:06} {'common' if k%29 else 'эльф'} {'archer' if k%19 else 'mage'}"
          for k in range(size)]
    base=native.SearchIndex(rows)
    positions=[rng.randrange(size) for _ in range(size*5//7)]
    group=base.subset(positions)
    views=[base,group]
    inputs=[rows,[rows[p] for p in positions]]
    terms=((),("юнит",),("юнит","эльф"),("эльф","ю"),("эльф","mage"),("эльф","mage","1"),
           ("эльф","mage","archer"),("mage","7"),("7","mage","1"),("7","mage","11"),("archer","эльф"),
           ("0",),("0","common"),("common","0","0"),("нет",),("нет","1"),("11",),("11","1","1"),("1","001"),
           ("архив",),("архив","0"),("",),("","0"),("эльф",),("эльф","1"),("эльф","1","0"),("эльф","0"))
    @lru_cache(maxsize=128)
    def expected(view,query):
        return [i for i,s in enumerate(inputs[view]) if all(t in s for t in query)]
    schedule=[]
    i=0
    while len(schedule)<count:
        i=rng.randrange(len(terms)) if rng.random()<.25 else (i+1)%len(terms)
        schedule.append((int(rng.random()<.43),terms[i],rng.choice((1,5,97,399,400,401,800,1021)),
                         rng.choice((1,2,4,8,16)),rng.randrange(6)))
    for view in range(2):
        for query in terms:
            expected(view,query)
    def job(params):
        view,query,limit,cpu,kind=params
        idx=views[view]
        full=expected(view,query)
        want=full[:limit]
        if kind==0:
            it=idx.iter_positions(query,workers=cpu)
            found=list(itertools.islice(it,limit))
            it.close()
        elif kind==1:
            found=list(idx.iter_positions(query,limit=limit,workers=cpu))
        elif kind==2:
            stream=idx.iter_positions(query,workers=cpu)
            head=list(itertools.islice(stream,3))
            idx.positions(["эльф"],workers=cpu)
            found=head+list(itertools.islice(stream,max(0,limit-len(head))))
            want=full[:max(3,limit)]
        else:
            found=idx.positions(query,limit,workers=cpu)
        if found!=want:
            raise AssertionError((params,size,len(found),len(want),found[:8],want[:8]))
        return len(found)
    with ThreadPoolExecutor(workers) as pool:
        result=list(pool.map(job,schedule))
    assert native.budget.used==0 and native.budget.waiting==0
    return dict(n=size,jobs=count,threads=workers,seed=seed,returned=sum(result),
                digest=hashlib.sha256(json.dumps(result).encode()).hexdigest())

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("name")
    parser.add_argument("--count",type=int,default=300)
    parser.add_argument("--sizes",type=int,nargs="+",default=[8191,8192,32769,65535,65536,65537,99991,280000])
    parser.add_argument("--teams",type=int,nargs="+",default=[1,6])
    args=parser.parse_args()
    folder=OUT/args.name
    folder.mkdir(parents=True)
    data=dict(start=utc(),dll=digest(native.DLL),code=digest(native.__file__),trials=[])
    for size in args.sizes:
        hashes=set()
        for workers in args.teams:
            trial=replay(21+size,size,args.count,workers)
            hashes.add(trial["digest"])
            print(size,workers,trial["returned"],flush=True)
            data["trials"].append(trial)
        assert len(hashes)==1
        (folder/"checks.json").write_text(json.dumps(data,indent=2),"utf8")
    data["end"]=utc()
    (folder/"checks.json").write_text(json.dumps(data,indent=2),"utf8")

if __name__=="__main__":
    main()
