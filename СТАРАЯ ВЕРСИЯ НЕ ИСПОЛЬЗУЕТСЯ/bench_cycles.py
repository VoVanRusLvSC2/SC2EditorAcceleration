"""Measure only local component indexing, search and height preview on disposable copies."""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import tempfile
import time

import win32api
import win32process

import core
import native


def usage():
    handle = win32api.GetCurrentProcess()
    info = win32process.GetProcessMemoryInfo(handle)
    total = ctypes.c_uint()
    if not ctypes.windll.kernel32.GetProcessHandleCount(ctypes.c_void_p(int(handle)),ctypes.byref(total)):
        raise ctypes.WinError()
    import threading
    return dict(private=info.get("PrivateUsage",info["PagefileUsage"]),working=info["WorkingSetSize"],
                handles=total.value, pythonThreads=threading.active_count(),
                gui=[ctypes.windll.user32.GetGuiResources(ctypes.c_void_p(int(handle)),i) for i in (0,1)])


def one(path,cache,preview):
    start = time.perf_counter()
    result,key = core.build(path,"ruRU",cache)
    rows = [json.dumps(row,ensure_ascii=False,sort_keys=True).casefold() for row in result["rows"]]
    index = native.SearchIndex(rows)
    ready = time.perf_counter()
    query = "marine" if any("marine" in row for row in rows) else next((r[:24] for r in rows if r),None)
    if not query:
        raise ValueError("No searchable records")
    begin = time.perf_counter()
    hits = index.find([query])
    found = time.perf_counter()
    if not any(hits) or list(hits)!=[int(query in r) for r in rows]:
        raise ValueError("Search verification failed")
    image = latency = None
    if preview:
        t = time.perf_counter()
        with native.terrain_image(core.read(path,"t3HeightMap"),software=True) as bitmap:
            image = hashlib.sha256(bitmap.tobytes()).hexdigest()
        latency = time.perf_counter()-t
    return dict(map=path.name,key=key,rows=len(rows),hits=sum(hits),marine=query=="marine",
                result=hashlib.sha256(hits).hexdigest(),image=image,indexSeconds=ready-start,
                searchSeconds=found-begin,previewSeconds=latency)


def run(directory,cycles,preview,fixtures):
    directory.mkdir(parents=True,exist_ok=False)
    original = [fixtures/(name+".SC2Map") for name in ("DangerZone","DustlineJunction")]

    def hashes(paths):
        return [hashlib.sha256(p.read_bytes()).hexdigest() for p in paths]

    expected = hashes(original)
    values = {}
    report = dict(sources=expected,samples=[],preview=preview)
    try:
        with tempfile.TemporaryDirectory(dir=directory) as tmp:
            root = Path(tmp)
            copies = [Path(shutil.copyfile(p,root/p.name)) for p in original]
            if hashes(copies)!=expected:
                raise ValueError("Wrong copies")
            for number in range(cycles+1):
                sample = dict(cycle=number,actions=[])
                report["samples"].append(sample)
                for path in [*copies,copies[0]]:
                    action = one(path,root/"cache",preview)
                    sample["actions"].append(action)
                    check = [action[k] for k in ("key","rows","result","image")]
                    if values.setdefault(path,check)!=check:
                        raise ValueError("Different output after re-opening")
                time.sleep(.2)
                sample.update(usage())
    except Exception as exc:
        report["error"] = str(exc)
        raise
    finally:
        report["sourcesUnchanged"] = expected == hashes(original)
        (directory/"cycles.json").write_text(json.dumps(report,indent=2),"utf8")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out",type=Path)
    parser.add_argument("--cycles",type=int,default=20)
    parser.add_argument("--preview",action="store_true")
    parser.add_argument("--fixtures",type=Path,default=Path(__file__).resolve().parent/".work/fixtures")
    args=parser.parse_args()
    run(args.out,args.cycles,args.preview,args.fixtures)
