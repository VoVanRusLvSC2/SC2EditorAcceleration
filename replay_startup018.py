"""CPU-only launcher experiment. No CreateProcess, DLL activation or GUI probes."""
import csv
import ctypes as c
import json
import statistics
import threading
import time
from pathlib import Path

import catalog_launch
import opening_io
import startup018
import suite17
from bench17 import SUPPORTED, digest
from direct_open import command, FLAGS
from opening_identity import OpeningIdentity


kernel=c.WinDLL("kernel32",use_last_error=True)
kernel.GetCurrentThread.restype=c.c_void_p
kernel.GetCurrentProcess.restype=c.c_void_p
kernel.QueryThreadCycleTime.argtypes=[c.c_void_p,c.POINTER(c.c_uint64)]
kernel.GetProcessIoCounters.argtypes=[c.c_void_p,c.POINTER(c.c_uint64)]


def counters():
    cycles=c.c_uint64()
    io=(c.c_uint64*6)()
    if not kernel.GetProcessIoCounters(kernel.GetCurrentProcess(),io):
        raise c.WinError(c.get_last_error())
    if not kernel.QueryThreadCycleTime(kernel.GetCurrentThread(),c.byref(cycles)):
        raise c.WinError(c.get_last_error())
    return cycles.value,io[3]


def measure(path,module,mode):
    cancel=threading.Event()
    started=time.perf_counter_ns()
    start_cycles,start_bytes=counters()
    if mode=="linear17":
        count=opening_io.read_ahead(path,cancel)
        if count!=min(path.stat().st_size,opening_io.LIMIT):
            raise ValueError("partial linear read")
        result=dict(bytes=count,regions=len(opening_io.regions(path.stat().st_size)),
                    matched=0,selected=0,status="complete")
    else:
        result=startup018.read_map(path,module,cancel)
    end_cycles,end_bytes=counters()
    result.update(thread_cycles=end_cycles-start_cycles,process_read_bytes=end_bytes-start_bytes,
                  elapsed_ms=round((time.perf_counter_ns()-started)/1e6,5))
    if result["status"]!="complete" or result["selected"]!=result["matched"]:
        raise ValueError(f"incomplete read {result}")
    return result


def setup(path,mode):
    # Mirror the removed 0.18 map-only prerequisite, without loading the DLL.
    started=time.perf_counter_ns()
    args=command(path,"Text")
    if mode=="previous018":
        with OpeningIdentity(args[0]) as identity:
            if catalog_launch.compatibility(Path(args[0]),identity)!="compatible":
                raise ValueError("unsupported build or missing previous DLL")
    elif mode!="direct018":
        raise ValueError("invalid setup")
    return round((time.perf_counter_ns()-started)/1e6,5)


def write(path,rows):
    with path.open("x",encoding="utf8",newline="") as out:
        writer=csv.DictWriter(out,fieldnames=rows[0],lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def run(folder,pairs,library):
    folder.mkdir(parents=True,exist_ok=False)
    inputs={k:suite17.FIXTURES/(k+".SC2Map") for k in suite17.MAPS}
    def hashes():
        return {k:digest(path) for k,path in inputs.items()}
    stamps=hashes()
    exe=Path(command(next(iter(inputs.values())),"Text")[0])
    if digest(exe)!=SUPPORTED:
        raise ValueError("wrong editor")
    previous=catalog_launch.LIBRARY
    rows=[]
    launches=[]
    try:
        catalog_launch.LIBRARY=library
        for pair in range(pairs):
            order=["previous018","direct018"]
            if pair%2:
                order.reverse()
            for mode in order:
                launches.append(dict(pair=pair+1,mode=mode,setup_ms=setup(next(iter(inputs.values())),mode)))
            for name,path in inputs.items():
                modules=("Text","Terrain") if path.stat().st_size>startup018.SMALL else ("Text",)
                for module in modules:
                    modes=["linear17","selected18"]
                    if pair%2:
                        modes.reverse()
                    for mode in modes:
                        row=measure(path,module,mode)
                        rows.append(dict(map=name,module=module,pair=pair+1,mode=mode,**row))
    finally:
        catalog_launch.LIBRARY=previous
    coverage=[]
    for name,path in inputs.items():
        for module in FLAGS:
            info=startup018.read_map(path,module,threading.Event())
            if info["status"]!="complete" or info["selected"]!=info["matched"]:
                raise ValueError("incomplete coverage")
            coverage.append(dict(map=name,module=module,**info))
    if stamps!=hashes() or digest(exe)!=SUPPORTED:
        raise ValueError("input changed")
    write(folder/"reads.csv",rows)
    write(folder/"setup.csv",launches)
    write(folder/"modules.csv",coverage)
    report=dict(editor=SUPPORTED,inputs=stamps,pairs=pairs,editor_launched=False,
                setup_ms={},reads={})
    for mode in ("previous018","direct018"):
        report["setup_ms"][mode]=statistics.median(r["setup_ms"] for r in launches if r["mode"]==mode)
    for r in rows:
        key=(r["map"],r["module"],r["mode"])
        label=" ".join(key)
        if label not in report["reads"]:
            same=[x for x in rows if (x["map"],x["module"],x["mode"])==key]
            report["reads"][label]={k:statistics.median(x[k] for x in same)
                                    for k in ("bytes","thread_cycles","process_read_bytes","elapsed_ms")}
    result=json.dumps(report,indent=2)
    (folder/"startup.json").write_text(result,encoding="utf8")
    print(result)
