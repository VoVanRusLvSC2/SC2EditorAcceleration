"""Offline pre-launch cost only. Never creates an Editor process or registers a module."""
import time,threading,os,statistics,csv
import argparse
from acceleration17 import DLL,OpeningIdentity,catalog_launch,command
from opening_io import prepare
from bench17 import DUST
from pathlib import Path


def measure(target):
    catalog_launch.LIBRARY=DLL
    os.environ["SC2_ACCEL_CATALOG"]="1"
    if target.exists():raise FileExistsError(target)
    src=DUST.with_name("NightfallEvacuation.SC2Map")
    cmd=command(src,'Text')
    rows=[]
    for i in range(6):
        for mode in (["old","direct"] if i%2==0 else ["direct","old"]):
            ready=threading.Event()
            result=[]
            def done(action,**items):
                result.append(items.get("bytes"))
                ready.set()
            start=time.perf_counter()
            stop=prepare(src,done)
            if mode=='old':
                with OpeningIdentity(cmd[0]) as identity:
                    if catalog_launch.compatibility(Path(cmd[0]),identity)!='compatible':raise RuntimeError('version mismatch')
            elapsed=time.perf_counter()-start
            if not ready.wait(5) or result!=[src.stat().st_size]:raise RuntimeError("local read incomplete")
            stop.set()
            rows.append((i,mode,round(elapsed*1000,3),result[0]))
            time.sleep(0.15)
    with target.open('x',encoding='utf8',newline='') as f:
        out=csv.writer(f,lineterminator='\n');out.writerow(['pair','stage','setup_ms','map_bytes']);out.writerows(rows)
    for m in ['old','direct']:print(m,statistics.median(r[2] for r in rows if r[1]==m))


if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("output",type=Path)
    measure(p.parse_args().output)
