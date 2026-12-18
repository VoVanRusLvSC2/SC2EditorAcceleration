"""0.18 Preview. No automatic promotion from microbenchmarks or isolated runs."""
import argparse
import os
from pathlib import Path
import subprocess
import time

import acceleration17 as old
import catalog_launch
from direct_open import command, FLAGS
from opening_identity import OpeningIdentity

HOME = Path(os.environ.get("SC2_V18_HOME", r"L:\SC2_Acceleration\P279\0.18\cpu"))
DLL = HOME / "bin/SC2EditorCatalog018.dll"
WIDTHS = (1, 2, 4, 8, 12)
EXTRA = ("captions", "reserve", "data-snapshot", "tree-pages","tree-params","asset-groups")
FEATURES = (*old.FEATURES, *EXTRA)
LAUNCH_ONLY = ("startup-index",)
BASE = ("layout-tree", "trigger-tree", "data-visible", "priority")
PROMOTED = ()


def confirmed():
    if os.environ.get("SC2_V18_STABLE_HOST") != "1":
        raise RuntimeError("Испытания 0.18 приостановлены до выяснения причин перезапусков и подтверждения стабильности")


def settings(features, workers, metrics=False):
    if workers not in WIDTHS or not set(features) <= set(FEATURES) or len(set(features)) != len(features):
        raise ValueError("invalid experiment")
    if "asset-groups" in features and "assets" not in features:
        raise ValueError("asset-groups needs assets")
    if "data-snapshot" in features and not {"data-visible","data-parallel"}<=set(features):
        raise ValueError("data-snapshot needs data-visible and data-parallel")
    if set(features).intersection(("captions","reserve","tree-pages","tree-params")) and not set(features).intersection(("layout-tree", "trigger-tree")):
        raise ValueError("tree optimizations require a module tree")
    if workers == 12:
        confirmed()
    flags = old.settings([x for x in features if x not in EXTRA])
    flags.update(SC2_V18_ASSET_GROUPS=str(int("asset-groups" in features)),
                 SC2_V18_TREE_PARAMS=str(int("tree-params" in features)),
                 SC2_V18_TREE_PAGES=str(int("tree-pages" in features)),
                 SC2_V17_WORKERS=str(workers), SC2_V18_READS="1", SC2_V18_FONT="1",
                 SC2_V18_METRICS=str(int(metrics)), SC2_V18_CAPTIONS=str(int("captions" in features)),
                 SC2_V18_SNAPSHOT=str(int("data-snapshot" in features)),
                 SC2_V18_RESERVE=str(int("reserve" in features)), SC2_V17_DATA_AUDIT="0")
    return flags


def select(mode, features=(), workers=None):
    if mode == "Experimental":
        if not features:
            raise ValueError("specify --enable")
        return tuple(features), 2 if workers is None else workers
    if features or workers is not None:
        raise ValueError("use Experimental for overrides")
    if mode == "Original":
        return (), 0
    if mode == "Auto":
        return PROMOTED, 2 if PROMOTED else 0
    if mode not in ("Performance", "Maximum"):
        raise ValueError("unknown mode")
    return (*BASE, "captions", "reserve", "data-snapshot", "data-index", "data-parallel"), (8 if mode == "Performance" else 12)


def launch(cmd, module, features, workers, started, monitor=False):
    if len(set(features)) != len(features):
        raise ValueError("duplicate feature")
    if not set(features) <= set(FEATURES + LAUNCH_ONLY):
        raise ValueError("unknown feature")
    if features:
        confirmed()
        if workers not in WIDTHS:
            raise ValueError("invalid worker count")
    path = Path(cmd[cmd.index("-loadfile")+1]) if "-loadfile" in cmd else None
    inner = tuple(x for x in features if x not in LAUNCH_ONLY)
    flags = settings(inner, workers) if inner else {}
    direct = not inner or (path is not None and inner == ("map-open",))
    if monitor:
        folder = HOME/"observations"
        folder.mkdir(parents=True,exist_ok=True)
        stem = folder/(str(time.time_ns())+"-"+str(os.getpid()))
        os.environ.update(SC2_ACCEL_LAUNCH_LOG=str(stem)+".jsonl", SC2_V13_MARKS=str(stem)+".csv")
    os.environ["SC2_V13_REPORT"] = str(int(monitor))
    log = catalog_launch.record
    log("launcher18",features=features,workers=workers,started=started,direct=direct,module=module)
    if direct:
        # Keep even the optional archive module import off the process creation path.
        process = subprocess.Popen(cmd,cwd=Path(cmd[0]).parent)
        log("editor-created",pid=process.pid,hook=False)
        if features:
            from startup018 import Startup
            tasks = Startup(log)
            try:
                tasks.start(path,module,features,workers)
                if monitor:
                    old.monitor(process.pid,started,log,identify=old.window_label)
            finally:
                tasks.close(timeout=0 if monitor else 2)
        elif monitor:
            old.monitor(process.pid,started,log,identify=old.window_label)
        return
    from startup018 import Startup
    tasks = Startup(log)
    try:
        os.environ.update(flags)
        catalog_launch.LIBRARY = DLL
        with OpeningIdentity(cmd[0]) as identity:
            tasks.start(path,module,features,workers)
            with catalog_launch.start_editor(cmd,pending=identity,controls17=True) as pid:
                old.monitor(pid,started,log,identify=old.window_label)
    finally:
        tasks.close()


def main():
    started = time.perf_counter()
    parser = argparse.ArgumentParser()
    parser.add_argument("map", type=Path, nargs="?")
    parser.add_argument("--module", choices=FLAGS, default="Text")
    parser.add_argument("--mode", choices=("Original","Auto","Experimental","Performance","Maximum"), default="Auto")
    parser.add_argument("--workers", type=int, choices=WIDTHS)
    parser.add_argument("--enable", nargs="+", choices=(*FEATURES,*LAUNCH_ONLY))
    parser.add_argument("--monitor", action="store_true")
    opts = parser.parse_args()
    features, workers = select(opts.mode, opts.enable or (), opts.workers)
    cmd = command(opts.map, opts.module) if opts.map else [
        (catalog_launch.GAME / "Support64/SC2Editor_x64.exe").resolve(strict=True), "-product", "SC2"]
    print("0.18 Preview", opts.mode, workers, *features, flush=True)
    launch(cmd, opts.module, features, workers, started, opts.monitor)


if __name__ == "__main__":
    main()
