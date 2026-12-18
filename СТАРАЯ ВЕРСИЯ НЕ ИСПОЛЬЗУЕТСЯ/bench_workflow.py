"""Verify native responses and first actions on a disposable Toolkit copy, never the active desktop."""
import argparse
import json
import os
from pathlib import Path
import time
import uuid

import modules
import toolkit
from bench_playback import worker_identity
from bench_scene_action import probe
from bench_visible import digest
from counters import snapshot

ROOT=Path(__file__).resolve().parent


def run(source, directory, cycles=1, compile_count=0, backend="vulkan"):
    directory.mkdir(parents=True,exist_ok=False)
    print(directory,flush=True)
    if not toolkit.local_sdk():
        raise RuntimeError("Prepared window toolkit required")
    os.environ["SC2_CATALOG_LOG"]=str(directory/"controls.log")
    os.environ["SC2_NATIVE_BIN"]=str(toolkit.SDK/"bin-release")
    os.environ["SC2_ACCEL_FRAME_TIMING"]="1"
    before=digest(source)
    from core import build, CACHE
    names=set()
    for locale in ("enUS","ruRU"):
        data,_=build(source,locale,CACHE)
        for row in data["rows"]:
            if row[0]=="Trigger":
                names.update(s.casefold() for s in (row[1],data["labels"].get(row[4])) if s)
    records=[]
    report=dict(map=source.name,source=before,records=records,compilations=[],
                sdk=digest(toolkit.SDK/"bin-release/SC2NativeBridge.dll"),
                context="owned private Toolkit, no live edits, no picker")
    def save():
        temp=directory/"out.tmp"
        temp.write_text(json.dumps(report,indent=2,ensure_ascii=False),"utf8")
        temp.replace(directory/"result.json")
    editor=toolkit.WarmEditor()
    try:
        start=time.perf_counter()
        editor.prepare(source,backend,"Data" if cycles else "Triggers")
        report.update(worker_identity(editor,backend),startupModule="Data" if cycles else "Triggers",startupSeconds=time.perf_counter()-start)
        save()
        for iteration in range(cycles):
            for name in ("UI","Triggers","Terrain","Data"):
                entry=dict(cycle=iteration+1,module=name)
                records.append(entry)
                start=time.perf_counter()
                modules.modules(editor.session,editor.receipt,name,timeout=240)
                entry['responsive']=time.perf_counter()-start
                if name in ("UI","Triggers"):
                    sub=directory/f"{iteration}-{name}"
                    sub.mkdir()
                    action=probe(editor.receipt,sub,module=name,trigger_names=names if name=="Triggers" else None)
                    entry["confirmed"]=action.pop("qpcSeconds")-start
                    entry["action"]=action
                elif name=="Data":
                    result=editor.execute(source,backend,"data",("Model","Marine"))
                    if not (result.get("identityVerified") and result.get("totalFields",0)>0
                            and (result.get("catalog"),result.get("objectId"))==("Model","Marine")):
                        raise ValueError("Inspector failed to confirm Model/Marine")
                    entry.update(confirmed=time.perf_counter()-start,cacheHit=result["acceleratorCacheHit"],
                                 fields=result["totalFields"])
                else:
                    path=editor.execute(source,backend,"terrain")
                    entry.update(confirmed=time.perf_counter()-start,pngSha256=digest(path))
                identity=worker_identity(editor,backend)
                if any(report[k]!=identity[k] for k in ("instance","created","pid")):
                    raise RuntimeError("Worker identity changed")
                sample=snapshot(report["pid"])
                entry["workingSetMiB"]=sample["workingSetMiB"]
                entry["handles"]=sample.get("handles")
                report["isolation"]=identity["isolation"]
                save()
                print(name,round(entry["confirmed"],3),flush=True)
        for _ in range(compile_count):
            result=editor.execute(source,backend,"triggers")
            report["compilations"].append({key:result.get(key) for key in
                ("status","verifiedCompilation","nativeGenerationVerified","nativeCompilePassed",
                 "compilerErrors","failureStage","error","triggerPreparation","prepareEditorSeconds","compileJobSeconds",
                 "stageSeconds","reusedVerifiedDocument","sourceSha256")})
            compile_step=result.get("steps",{}).get("compile",{})
            report["compilations"][-1]["compilerStep"]={key:compile_step.get(key) for key in
                ("status","nativeCompilePassed","compilerErrors")}
            save()
            if not result.get("verifiedCompilation"):
                raise RuntimeError("Native compile unconfirmed. See result.json")
        report["finished"]=True
    except Exception as exc:
        report["failure"]=str(exc)[:800]
        raise
    finally:
        editor.close()
        report["sourcePreserved"]=digest(source)==before
        save()
        if not report["sourcePreserved"]:
            raise RuntimeError("Source changed during run")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture",choices=("DangerZone","DustlineJunction"))
    parser.add_argument("--cycles",type=int,choices=range(0,21),default=1)
    parser.add_argument("--compile-count",type=int,choices=range(4),default=0)
    args=parser.parse_args()
    if not args.cycles and not args.compile_count:
        parser.error("Choose at least one operation")
    run(ROOT/".work/fixtures"/(args.fixture+".SC2Map"),ROOT/".work/workflows"/uuid.uuid4().hex,
        args.cycles,args.compile_count)
