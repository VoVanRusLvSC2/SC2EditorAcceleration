"""Separate Python import/setup and duplicate archive reads from native window timings."""
import argparse
import json
from pathlib import Path
import statistics
import subprocess
import sys
import time

ROOT=Path(__file__).resolve().parent


def run(before,document,count):
    sample=(
        'import sys,time; start=time.perf_counter(); import editor_start,catalog_launch; '
        'cmd=editor_start.command(sys.argv[1],"Terrain"); '
        'assert catalog_launch.compatible(catalog_launch.Path(cmd[0])); '
        'print(time.perf_counter()-start)'
    )
    setup=[]
    for i in range(count):
        result={}
        for tag,path in ([("old",before),("current",ROOT)][::(-1 if i%2 else 1)]):
            output=subprocess.check_output([sys.executable,"-B","-X","utf8","-c",sample,str(document)],
                                           cwd=path,creationflags=subprocess.CREATE_NO_WINDOW)
            result[tag]=float(output)*1000
        setup.append(result)
    from launch_cache import prime,index_key
    from core import fingerprint
    digest=fingerprint(document,"ruRU")
    reads=[]
    for i in range(count):
        result={}
        for mode in (["old","current"][::(-1 if i%2 else 1)]):
            start=time.perf_counter()
            if mode=="old":
                keys=[fingerprint(document,"ruRU") for _ in range(2)]
            else:
                pending=prime(document)
                if pending is None:
                    raise RuntimeError("Read-ahead disabled")
                keys=[index_key(document,"ruRU") for _ in range(2)]
                if pending.result()[1]!=digest:
                    raise RuntimeError("Read-ahead did not produce the expected fingerprint")
            if keys!=[digest,digest]:
                raise RuntimeError("Mismatched archive key")
            result[mode]=(time.perf_counter()-start)*1000
        reads.append(result)
    def summary(data):
        return dict(samplesMs=data,beforeMs=statistics.median(r["old"] for r in data),
                    currentMs=statistics.median(r["current"] for r in data),
                    pairedSavingMs=statistics.median(r["old"]-r["current"] for r in data),
                    wins=sum(r["old"]>r["current"] for r in data))
    return dict(map=document.name,setup=summary(setup),twoIndexKeys=summary(reads))


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before",type=Path)
    parser.add_argument("document",type=Path)
    parser.add_argument("--pairs",type=int,choices=range(1,51),default=7)
    args=parser.parse_args()
    print(json.dumps(run(args.before.resolve(strict=True),args.document.resolve(strict=True),args.pairs),indent=2))
