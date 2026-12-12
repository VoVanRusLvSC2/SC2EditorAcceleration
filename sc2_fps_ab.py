"""Serial, private Toolkit A/B measurement. Never controls a running Editor."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import statistics
import struct
import subprocess
import sys
import tempfile
import time
import uuid

import bench_playback
import bench_terrain_motion
from core import GAME, atomic
import toolkit

REVISION = "ecda0a7d777634f474ecf89a512b96b46df5f423"
GRAPHICS = "0ac2eb56ba61c13aa8377c336dc45cfaf71c64d22f5927964003fa5a94a2dd5a"
ROOT = Path(__file__).resolve().parent
MODES = {"A":("vulkan",16),"B":("vulkan",0),"L":("legacy",-1)}


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream,"sha256").hexdigest()


def dump(path, obj):
    atomic(path,json.dumps(obj,indent=2,ensure_ascii=False).encode())


def order(group, legacy):
    return (("LAB","BAL","ALB","BLA","ABL","LBA") if legacy else ("AB","BA"))[group%(6 if legacy else 2)]


def check_sdk(sdk):
    revision = subprocess.check_output(["git","-C",sdk,"rev-parse","HEAD"],timeout=10).decode().strip()
    if revision != REVISION or digest(sdk/"src/graphics_bridge.cpp") != GRAPHICS:
        raise ValueError("Unknown Toolkit revision or graphics source")
    subprocess.run(["git","-C",sdk,"apply","--reverse","--check",ROOT/"toolkit-window-start.patch"],
                   timeout=15,check=True)
    if digest(sdk/"src/catalog_controls.h")!=digest(ROOT/"catalog_controls.h"):
        raise ValueError("Unmatched catalog source")
    binaries = sdk/"bin-release"
    files = ["HiddenEditorHost.exe","SC2StartupBootstrap.dll","SC2NativeBridge.dll",
             "SC2NativeBridge.exe","RenderCapture.exe","renderers/dxvk/d3d9.dll"]
    result = {f:digest(binaries/f) for f in files}
    if result[files[-1]] != json.loads((sdk/"vendor/dxvk/manifest.json").read_text())["dllSHA256"]:
        raise ValueError("Wrong DXVK binary")
    return result


def verify(report, log, mode, run_id, terrain, profile):
    backend, sleep = MODES[mode]
    marker=f"ab-v1 {run_id} pid={report.get('pid')} backend={backend} sleep={sleep} profile={int(profile)} "
    if log.count(marker)!=1 or report.get("actualBackend")!=backend or report.get("backend")!=backend:
        raise ValueError("Missing or inconsistent DLL/backend evidence")
    if not report.get("instance") or not report.get("created") or report.get("error"):
        raise ValueError("Unverified worker")
    passes=report["passes"]
    if [p["passNumber"] for p in passes]!=[1,2]:
        raise ValueError("Expected first and repeat passes")
    if passes[0]["endTick"]>=passes[1]["startTick"]:
        raise ValueError("Overlapping or reversed passes")
    for item in passes:
        if not item["viewport"] or not item["root"] or any(
            passes[0][key]!=item[key] for key in ("viewport","root","viewportSize","frequency")
        ):
            raise ValueError("Changed viewport")
        if not (item["startTick"]<=item["firstTick"]<item["lastTick"]<=item["endTick"]):
            raise ValueError("Out-of-window samples")
        if item["durationSeconds"]<29 or (item["endTick"]-item["startTick"])/item["frequency"]<29.99:
            raise ValueError("Truncated interval")
        if item["frames"]!=len(item["frameMs"])+1 or min(item["frameMs"])<=0:
            raise ValueError("Missing or duplicate frames")
        samples=item["positions" if terrain else "sceneTimes"]
        if len(set(samples))<2 or (not terrain and (len(samples)!=30 or not any(y>x for x,y in zip(samples,samples[1:])))):
            raise ValueError("No motion or incomplete scene")


def phases(folder, report, mode):
    files=list(folder.rglob("*.frames"))
    if len(files)!=1:
        raise ValueError("Ambiguous frame logs")
    frames=[tuple(map(int,line.split(b","))) for line in files[0].read_bytes().splitlines()]
    phase=files[0].with_suffix(".phases")
    raw=phase.read_bytes() if phase.exists() else b""
    rows=list(struct.iter_unpack("<5q",raw))
    for item in report["passes"]:
        ticks=[t for t,w,r in frames if w==item["viewport"] and r==item["root"]
               and item["firstTick"]<=t<=item["lastTick"]]
        if len(ticks)!=item["frames"] or any(a>=b for a,b in zip(ticks,ticks[1:])):
            raise ValueError("Viewport evidence mismatch")
        if mode=="L":
            continue
        selected=set(ticks)
        mine=[row for row in rows if row[0] in selected]
        if [row[0] for row in mine]!=ticks:
            raise ValueError("Offscreen phase coverage gap")
        within=[row for row in rows if ticks[0]<=row[0]<ticks[-1]]
        item["offscreenPerInterval"]=len(within)/(len(ticks)-1)
        item["renderThreads"]=sorted({row[-1] for row in mine})
        for i,name in enumerate(("beforeSubmit","query","sleep")):
            values=sorted((r[i+1]-r[i])*1000/item["frequency"] for r in mine)
            item[name+"Ms"]={"mean":statistics.mean(values),"p95":values[math.ceil(len(values)*.95)-1]}


def worker(params, mode, folder):
    import win32job
    import win32api
    job=win32job.CreateJobObject(None,"SC2Bench-"+uuid.uuid4().hex)
    flags=win32job.QueryInformationJobObject(job,win32job.JobObjectExtendedLimitInformation)
    flags["BasicLimitInformation"]["LimitFlags"] |= win32job.JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    win32job.SetInformationJobObject(job,win32job.JobObjectExtendedLimitInformation,flags)
    win32job.AssignProcessToJobObject(job,win32api.GetCurrentProcess())
    job.Detach()  # Keep the job until this worker process has actually exited.
    toolkit.SDK=params.sdk
    if not toolkit.local_sdk():
        raise RuntimeError("External SDK not permitted in comparison")
    os.environ["SC2_NATIVE_BIN"]=str(params.sdk/"bin-release")
    backend=MODES[mode][0]
    if params.terrain:
        bench_terrain_motion.run(params.map,backend,folder)
    else:
        bench_playback.run(params.map,backend,folder,params.scene)


def attempt(args,folder,mode):
    trial=uuid.uuid4().hex
    meta={"run":trial,"mode":mode,"ok":False,"phase":"starting"}
    folder.mkdir()
    dump(folder/"attempt.json",meta)
    start=time.monotonic()
    try:
        with tempfile.TemporaryDirectory(dir=folder,ignore_cleanup_errors=True) as work:
            env=dict(os.environ,SC2_ACCEL_AB_RUN=trial,SC2_ACCEL_WORKER_DIR=work,
                     SC2_ACCEL_INVOKE_PROFILE=str(int(args.profile)),SC2_ACCEL_AB_SLEEP=str(MODES[mode][1]),
                     SC2_ACCEL_PRIVATE_SHADER_CACHE="1",SC2_ACCEL_FRAME_TIMING="1")
            cmd=[sys.executable,"-X","utf8",__file__,args.map,"--sdk",args.sdk,"--out",folder,
                 "--worker",mode,"--scene",args.scene]
            if args.terrain:
                cmd.append("--terrain")
            try:
                meta["phase"]="worker"
                with (folder/"worker.log").open("w") as stream:
                    proc=subprocess.run(cmd,env=env,stdout=stream,stderr=subprocess.STDOUT,timeout=args.timeout)
                meta["exit"]=proc.returncode
            finally:
                logs=list(Path(work).rglob("*.graphics.log"))
                log=logs[0].read_text("utf8",errors="replace") if len(logs)==1 else ""
                meta["evidence"]=[l for l in log.splitlines() if l.startswith(("ab-v1 ","adapter ","device-timing "))]
                if args.profile:
                    (folder/"queue.txt").write_text("\n".join(l for l in log.splitlines() if l.startswith("invoke256 ")))
                result=folder/"capture/result.json"
                for suffix in ("frames","phases"):
                    for raw in Path(work).rglob("*."+suffix):
                        if raw.stat().st_size<16*1024*1024:
                            shutil.copyfile(raw,folder/("evidence."+suffix))
                if result.exists():
                    report=json.loads(result.read_text("utf8"))
                    meta["error"]=report.get("error")
                    meta["completedPasses"]=len(report["passes"])
                dump(folder/"attempt.json",meta)
            if proc.returncode:
                raise RuntimeError(meta.get("error") or "Worker failed, see worker.log")
            meta["phase"]="validate"
            verify(report,log,mode,trial,args.terrain,args.profile)
            phases(Path(work),report,mode)
            dump(result,report)
            meta.update(ok=True,phase="done")
    except Exception as exc:
        meta["error"]=str(exc)
    finally:
        meta["elapsed"]=time.monotonic()-start
        dump(folder/"attempt.json",meta)
    return meta


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("map",type=Path)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--sdk",type=Path,default=toolkit.SDK)
    parser.add_argument("--pairs",type=int,default=2)
    parser.add_argument("--timeout",type=int,default=600)
    parser.add_argument("--terrain",action="store_true")
    parser.add_argument("--legacy",action="store_true")
    parser.add_argument("--profile",action="store_true")
    parser.add_argument("--scene",type=Path,default=GAME/"GameCinematicFinalBoss.SC2Cutscene")
    parser.add_argument("--worker",choices=MODES,help=argparse.SUPPRESS)
    args=parser.parse_args()
    args.sdk=args.sdk.resolve(strict=True)
    args.map=args.map.resolve(strict=True)
    args.out=args.out.resolve()
    if not args.terrain:
        args.scene=args.scene.resolve(strict=True)
    if args.worker:
        worker(args,args.worker,args.out/"capture")
        return
    if args.pairs<1 or args.timeout<1:
        parser.error("Use positive limits")
    args.out.mkdir(parents=True,exist_ok=True)
    manifest=args.out/"configuration.json"
    config=dict(map=digest(args.map),sdk=check_sdk(args.sdk),terrain=args.terrain,legacy=args.legacy,
                scene=None if args.terrain else digest(args.scene),profile=args.profile,
                editor=digest(GAME/"Support64/SC2Editor_x64.exe"),revision=REVISION,graphics=GRAPHICS,
                scripts={p.name:digest(p) for p in [Path(__file__),Path(bench_playback.__file__),
                         Path(bench_terrain_motion.__file__),Path(toolkit.__file__)]})
    if manifest.exists() and json.loads(manifest.read_text("utf8"))!=config:
        raise RuntimeError("Configuration changed, use a separate results directory")
    dump(manifest,config)
    for group in range(args.pairs):
        for mode in order(group,args.legacy):
            folder=args.out/f"{group+1}-{mode}"
            if folder.exists():
                print("Retaining prior attempt",folder.name,flush=True)
                continue
            if mode=="L" and group and not json.loads((args.out/"1-L/attempt.json").read_text("utf8")).get("ok"):
                folder.mkdir()
                dump(folder/"attempt.json",dict(mode=mode,ok=False,skipped="legacy pilot failed"))
                continue
            if digest(args.map)!=config["map"] or (not args.terrain and digest(args.scene)!=config["scene"]):
                raise RuntimeError("Fixture changed")
            if shutil.disk_usage(args.out).free<1200*1024**2:
                raise RuntimeError("Not enough free space for the next private worker")
            print("Starting",folder.name,flush=True)
            meta=attempt(args,folder,mode)
            print(meta["ok"],meta.get("error"),flush=True)
            if digest(args.map)!=config["map"]:
                raise RuntimeError("Source changed")
            if not meta["ok"] and mode!="L":
                raise SystemExit("Inspect failed experiment before continuing")


if __name__=="__main__":
    main()
