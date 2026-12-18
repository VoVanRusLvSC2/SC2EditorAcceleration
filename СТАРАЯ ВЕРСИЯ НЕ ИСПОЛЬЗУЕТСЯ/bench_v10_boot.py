"""Crossover measurements of launcher CPU stages in fresh interpreters."""
import argparse
import json
import os
from pathlib import Path
import shutil
import sys
import core
from casc import catalog_root
from bench_v10_profile import OUT,digest,utc,run,save
from bench_v10_map import file_hash
from bench_v10_pairs import stats

VARIANTS=("modules","reader","dependencies","full","late-win32","default")

def report(data):
    measures=[]
    for row in data:
        for key in ("command","prime_request","verify_start","verified","can_create",
                    "picker","local","first","ready","process_ms"):
            measures.append(dict(row,op=key,ms=row[key]))
    return stats(measures)

def campaign(name,base,target,fixtures,cache,variants,pairs,documents,cold,reverse):
    folder=(Path(".work")/name).resolve()
    folder.mkdir(parents=True)
    dest=OUT/name
    dest.mkdir(parents=True)
    builds=(base,target)
    hashes=json.loads((OUT/"environment.json").read_text("utf8"))["sources"]
    meta=dict(start=utc(),cold=cold,variants=variants,pairs=pairs,reverse=reverse,
              script=digest("boot_cpu_worker.py"),builds=[
              {f:digest(b/f) for f in ("bin/SC2EditorAccelerator.dll","native.py","core.py",
                                        "model_catalog.py","launch_cache.py","catalog_launch.py")} for b in builds])
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")
    cache_copy=folder/"cache"
    source=catalog_root(cache)/"model-index-v2"
    assert source.is_dir()
    shutil.copytree(source,catalog_root(cache_copy)/"model-index-v2")
    trials=[]
    env={k:v for k,v in os.environ.items() if not k.startswith(("SC2_ACCEL_","SC2_CATALOG_"))}
    env.update(SC2_ACCEL_CACHE=str(cache_copy),TEMP=str(folder),TMP=str(folder))
    for title in documents:
        src=fixtures/(title+".SC2Map")
        path=folder/src.name
        assert file_hash(src)==hashes[src.name]
        shutil.copyfile(src,path)
        key=core.fingerprint(path,"ruRU")
        def work(build,mode):
            if cold:
                (cache_copy/"model-rows-v1"/(key+".z")).unlink(missing_ok=True)
            out,timing=run([sys.executable,"-B","-X","utf8",str(Path("boot_cpu_worker.py").resolve()),
                            str(build),str(path),mode],env,timeout=90)
            data=json.loads(out)
            assert data["key"]==key
            return dict(data,start=timing["start"],end=timing["end"],process_ms=timing["wall_ms"],
                        cpu_ms=timing["cpu_ms"],rss=timing["peakRSS"],private=timing["private"],
                        handles=timing["handles"])
        reference=work(base,"default")
        for pair in range(pairs):
            for i in range(len(variants)):
                test=variants[(i+pair)%len(variants)]
                for slot in (0,1):
                    arm=slot^((pair+int(reverse)+variants.index(test))&1)
                    mode=test if arm else "default"
                    data=work(builds[arm],mode)
                    assert data["result"]==reference["result"] and data["blocks"]==reference["blocks"]
                    trials.append(dict(scenario=title+"-"+test,n=path.stat().st_size,width=0,
                                       mode=mode,pair=pair,slot=slot,arm=arm,**data))
                    save(dest/"data.csv",trials)
            print(title,pair,reference["blocks"],flush=True)
            save(dest/"summary.csv",report(trials))
        assert file_hash(src)==hashes[src.name]==file_hash(path)
    meta["end"]=utc()
    (dest/"meta.json").write_text(json.dumps(meta,indent=2),"utf8")

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("name")
    p.add_argument("fixtures",type=Path)
    p.add_argument("cache",type=Path)
    p.add_argument("--base",type=Path,default=Path("."))
    p.add_argument("--target",type=Path,default=Path("."))
    p.add_argument("--pairs",type=int,default=7)
    p.add_argument("--maps",nargs="+",default=["DustlineJunction","DangerZone"])
    p.add_argument("--variants",nargs="+",choices=VARIANTS,default=VARIANTS[:-1])
    p.add_argument("--cold",action="store_true")
    p.add_argument("--reverse",action="store_true")
    a=p.parse_args()
    campaign(a.name,a.base.resolve(),a.target.resolve(),a.fixtures.resolve(),a.cache.resolve(),
             a.variants,a.pairs,a.maps,a.cold,a.reverse)
