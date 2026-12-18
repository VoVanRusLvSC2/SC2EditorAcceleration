"""V17 launcher and explicit allow-list. No promoted default until live gates pass."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import time
import re
import locale
import catalog_launch
from direct_open import command,FLAGS
from opening_identity import OpeningIdentity
from session13 import monitor, warm_install, module_name

HOME=Path(os.environ.get("SC2_V17_HOME",r"L:\SC2_Acceleration\P279"))
DLL=HOME/"bin/SC2EditorCatalog17.dll"
FEATURES=("assets","grid","links","jump","scene","priority","archive","layout-index","trigger-index","layout-tree","trigger-tree","data-index","data-parallel","data-labels","data-visible","map-open","scene-reuse")
PROMOTED=()

def window_label(title):
    if title in ("Archive Browser","Браузер архивов"):
        return "Browse"
    if title in ("Console - StarCraft II Editor","Консоль - StarCraft II Editor"):
        return "Console"
    return module_name(title)


def settings(features,workers=2):
    if not set(features)<=set(FEATURES) or workers not in (1,2,4,8):
        raise ValueError("Invalid V17 experiment")
    def flag(name):return str(int(name in features))
    jump=str(int(bool(set(features)&{"jump","data-index","data-parallel"})))
    for module in ("layout","trigger"):
        if len(set(features)&{"links",module+"-index",module+"-tree"})>1:
            raise ValueError("Выберите один режим дерева для "+module)
    first=str(int(bool(set(features)&{"grid","data-labels","data-visible"})))
    grid=str(int(first=="1" or jump=="1"))
    scene=bool(set(features)&{"scene","scene-reuse"})
    return dict(SC2_V17_MAP_OPEN=flag("map-open"),SC2_V17_SCENE_REUSE=flag("scene-reuse"),
                SC2_V17_LAYOUT_INDEX=flag("layout-index"),SC2_V17_TRIGGER_INDEX=flag("trigger-index"),
                SC2_V17_LAYOUT_TREE=flag("layout-tree"),SC2_V17_TRIGGER_TREE=flag("trigger-tree"),
                SC2_ACCEL_CATALOG="1",SC2_V17_WORKERS=str(workers),
                SC2_V17_BROWSE=flag("archive"),SC2_V17_ARCHIVE=flag("archive"),SC2_V17_ASSETS=flag("assets"),SC2_V16_GRID=grid,
                SC2_V16_FIRST_GRID=first,SC2_V17_DATA_VISIBLE=flag("data-visible"),SC2_V16_LINKS=flag("links"),
                SC2_V16_TREE="0",SC2_V16_CELLS=flag("data-labels"),SC2_V16_COMMANDS=flag("priority"),
                SC2_V17_DATA_INDEX=flag("data-index"),SC2_V17_DATA_PARALLEL=flag("data-parallel"),
                SC2_V17_JUMP=jump,SC2_V16_JUMP=jump,SC2_SCENE15=str(int(scene)),
                SC2_V14_ASSETS=str(int(bool("assets" in features or scene))),
                SC2_V14_DISK="0",SC2_V11_DISPATCH="1")

def prune(folder,retain=7):
    if not folder.is_dir():
        return
    files=[f for f in folder.glob("assets-*.dat") if re.fullmatch(r"assets-[a-f0-9]{64}\.dat",f.name)
           and not f.is_symlink() and f.is_file()]
    for path in sorted(files,key=lambda p:p.stat().st_mtime,reverse=True)[retain:]:
        path.unlink(missing_ok=True)

def asset_cache(path,features):
    # The DLL compares every ordered (parent, label) before reusing a complete index.
    # This is the actual input, including changes due to locale, archives and mods.
    folder=HOME/"assets-v17"
    try:
        folder.mkdir(parents=True,exist_ok=True)
        prune(folder)
        with path.open("rb") as f:
            identity=hashlib.file_digest(f,"sha256")
        identity.update(repr((catalog_launch.SUPPORTED,17,sorted(features),locale.getlocale())).encode())
        return folder/("assets-"+identity.hexdigest()+".dat")
    except (OSError,ValueError):
        return None

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("map",type=Path,nargs='?')
    parser.add_argument('--monitor',action='store_true')
    parser.add_argument('--preload',action='store_true')
    parser.add_argument("--module",choices=FLAGS,default="Text")
    parser.add_argument("--mode",choices=("Auto","Original","Experimental"),default="Auto")
    parser.add_argument("--enable",nargs="+",choices=FEATURES)
    parser.add_argument("--workers",type=int,choices=(1,2,4,8),default=2)
    opts=parser.parse_args()
    if opts.mode!="Experimental" and opts.enable:
        parser.error("--enable requires Experimental")
    if opts.mode=="Experimental" and not opts.enable:
        parser.error("Choose --enable")
    features=opts.enable if opts.mode=="Experimental" else PROMOTED if opts.mode=="Auto" else ()
    if opts.preload and opts.mode!="Experimental":
        parser.error("--preload requires Experimental")
    started=time.perf_counter()
    if opts.monitor:
        os.environ["SC2_V13_REPORT"]="1"
        folder=HOME/"primary"
        folder.mkdir(parents=True,exist_ok=True)
        stem=time.strftime("%Y%m%d-%H%M%S")+"-"+str(os.getpid())
        os.environ["SC2_ACCEL_LAUNCH_LOG"]=str(folder/(stem+".jsonl"))
        os.environ["SC2_V13_MARKS"]=str(folder/(stem+".csv"))
        catalog_launch.record("launch17",mode=opts.mode,features=features,preload=opts.preload)
    cmd=command(opts.map,opts.module) if opts.map else [
        (catalog_launch.GAME/"Support64/SC2Editor_x64.exe").resolve(strict=True),"-product","SC2"]
    catalog_launch.LIBRARY=DLL
    if not features:
        print("Запуск штатного редактора. Активных проверенных ускорений нет или версия не поддерживается.")
        process=subprocess.Popen(cmd,cwd=Path(cmd[0]).parent)
        if opts.monitor:monitor(process.pid,started,catalog_launch.record,identify=window_label)
        return
    # Map-only read-ahead has no in-process component. Launch the stock
    # command immediately and avoid preparing a DLL that would only measure
    # future File/Open dialogs. Keep the optional monitored path below.
    if opts.map and set(features)=={"map-open"} and not opts.monitor:
        from opening_io import prepare
        if opts.preload:warm_install(catalog_launch.record)
        stop=prepare(opts.map,catalog_launch.record)
        try:
            process=subprocess.Popen(cmd,cwd=Path(cmd[0]).parent)
            try:process.wait(timeout=2)
            except subprocess.TimeoutExpired:pass
        finally:
            stop.set()
        return
    os.environ.update(settings(features,opts.workers))
    print("V17 Experimental",*features,flush=True)
    if not opts.monitor:
        os.environ["SC2_V13_REPORT"]="0"
    if opts.preload:
        warm_install(catalog_launch.record)
    if opts.map and "map-open" in features and "assets" not in features:
        from opening_io import prepare
        prepare(opts.map,catalog_launch.record)
    with OpeningIdentity(cmd[0]) as identity:
        index=asset_cache(opts.map,features) if opts.map and "assets" in features else None
        with catalog_launch.start_editor(cmd,pending=identity,controls17=True,index17=index) as pid:
            monitor(pid,started,catalog_launch.record,identify=window_label)

if __name__=="__main__":
    try:
        main()
    except Exception as exc:
        import sys
        if sys.stderr is not None:
            raise
        from tkinter import messagebox
        messagebox.showerror("SC2 Editor Acceleration V17",str(exc))
