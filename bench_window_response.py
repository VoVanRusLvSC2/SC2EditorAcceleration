"""Time the original module menu to first confirmed window response on an owned Toolkit copy."""
import argparse
import json
import os
from pathlib import Path
import time
import uuid
from unittest.mock import patch

from bench_playback import worker_identity
from bench_visible import digest
from counters import snapshot
import modules
from open_cpu import opening_cpu
import toolkit

ROOT=Path(__file__).resolve().parent
ROUTE=("UI","Triggers","Terrain","Data")


def measure(source,enabled,folder,pairs=3,*,reverse=False,launch_profile=None):
    if not toolkit.local_sdk():
        raise RuntimeError("Prepared SDK required")
    folder.mkdir(exist_ok=False,parents=True)
    before=digest(source)
    controls=folder/"catalog.log"
    report=dict(map=source.name,source=before,catalog=enabled,records=[],initial="Text",
                sdk=digest(toolkit.SDK/"bin-release/SC2NativeBridge.dll"),
                context="Owned isolated Toolkit Vulkan, no picker, menu to active window WM_NULL, no editing")
    def save():
        temp=folder/"tmp.json"
        temp.write_text(json.dumps(report,indent=2,ensure_ascii=False),"utf8")
        temp.replace(folder/"result.json")
    editor=toolkit.WarmEditor()
    print(folder,flush=True)
    try:
        with patch.dict(os.environ,SC2_ACCEL_CATALOG="1" if enabled else "0",
                        SC2_CATALOG_LOG=str(controls),SC2_NATIVE_BIN=str(toolkit.SDK/"bin-release")):
            start=time.perf_counter()
            if launch_profile is None:
                editor.prepare(source,"vulkan",report["initial"])
            else:
                from bench_launch_profile import prepare
                prepare(editor,source,folder,report,start,launch_profile)
            report["startup"]=time.perf_counter()-start
        who=worker_identity(editor,"vulkan")
        report.update(who)
        pid=who["pid"]
        save()
        with modules.private_desktop(editor.receipt) as desk:
            def active():
                return [(h,t) for h,t in modules.frames(desk,pid,menu_only=False)
                        if modules.active_frame(h) and modules.map_caption(t)]
            # Startup sometimes leaves the Messages window active. Confirm Text first.
            modules.window_module(desk,pid,report["initial"],timeout=60)
            frames=active()
            if len(frames)!=1 or not frames[0][1].startswith(report["initial"]+" - ["):
                raise RuntimeError("Initial module or active document not confirmed")
            doc=modules.map_caption(frames[0][1])
            seen={}
            pattern=[launch_profile=="boost"]+[b for i in range(pairs) for b in
                             ((True,False) if (i+int(reverse))%2 else (False,True))]
            for i,boost in enumerate(pattern):
                for name in ROUTE:
                    time.sleep(.20)
                    state=snapshot(pid)
                    schedule={}
                    with opening_cpu(pid,who["created"],boost,schedule):
                        now=time.perf_counter()
                        result=modules.window_module(desk,pid,name,timeout=210)
                        seconds=time.perf_counter()-now
                    after=snapshot(pid)
                    current=active()
                    if (len(current)!=1 or modules.map_caption(current[0][1])!=doc or
                        not current[0][1].startswith(name+" - [") or result.get("alreadyActive")
                        or seen.setdefault(name,current[0][0])!=current[0][0]
                        or not after or after["created"]!=who["created"]
                        or schedule.get("after")!=schedule["original"]):
                        raise RuntimeError("Window, CPU class or process identity changed")
                    record=dict(module=name,cycle=i,boost=boost,seconds=seconds,
                                cpuSeconds=after["cpuSeconds"]-state["cpuSeconds"],
                                workingSetMiB=after["workingSetMiB"],handles=after["handles"],schedule=schedule)
                    report["records"].append(record)
                    print(i,name,round(seconds,3),"boost" if boost else "base",flush=True)
                    save()
            # Exercise the optional preparation route, separate from all timed pairs.
            report["timingComplete"]=True
            save()
            if pairs:
                from warm_windows import WarmWindows
                def track(event,**fields):
                    print(event,fields.get("module",fields.get("reason")),round(fields["elapsed"],3),flush=True)
                route=WarmWindows(pid,doc,"Data",log=track)
                while not route.reason:
                    route.tick(desk,lambda frame:modules.active_frame(frame))
                    time.sleep(.075)
                report["warmSmoke"]=dict(status=route.reason,modules=route.completed)
                if route.reason!="complete" or route.completed!=["Data","UI","Triggers","Terrain","Data"]:
                    raise RuntimeError("Warm route was not confirmed")
        worker_identity(editor,"vulkan")
        report["finished"]=True
    except Exception as exc:
        report["failure"]=str(exc)[:300]
        raise
    finally:
        editor.close()
        log=controls.read_text("utf8") if controls.exists() else ""
        report["events"]={tag:log.count(tag) for tag in
            ("attached-ui","attached-triggers","attached-widths","attached-tree","width-hits","module-deferred")}
        report["sourcePreserved"]=digest(source)==before
        save()
        if not report["sourcePreserved"] or (not enabled and "attached-" in log):
            raise RuntimeError("Source changed or extension active in control")
    return report


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture",choices=("DangerZone","DustlineJunction"))
    parser.add_argument("--order",choices=("off-on","on-off","on","off"),default="off-on")
    parser.add_argument("--pairs",type=int,choices=range(0,11),default=3)
    args=parser.parse_args()
    base=ROOT/".work/response"/uuid.uuid4().hex
    source=ROOT/".work/fixtures"/(args.fixture+".SC2Map")
    for n,mode in enumerate(args.order.split("-")):
        measure(source,mode=="on",base/mode,args.pairs,reverse=bool(n))
