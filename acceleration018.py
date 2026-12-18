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
EXTRA = ("captions", "reserve", "data-snapshot", "tree-pages","tree-params")
FEATURES = (*old.FEATURES, *EXTRA)
BASE = ("layout-tree", "trigger-tree", "data-visible", "priority")
PROMOTED = ()


def confirmed():
    if os.environ.get("SC2_V18_STABLE_HOST") != "1":
        raise RuntimeError("Испытания 0.18 приостановлены до выяснения причин перезапусков и подтверждения стабильности")


def settings(features, workers, metrics=False):
    if workers not in WIDTHS or not set(features) <= set(FEATURES) or len(set(features)) != len(features):
        raise ValueError("invalid experiment")
    if "data-snapshot" in features and not {"data-visible","data-parallel"}<=set(features):
        raise ValueError("data-snapshot needs data-visible and data-parallel")
    if set(features).intersection(("captions","reserve","tree-pages","tree-params")) and not set(features).intersection(("layout-tree", "trigger-tree")):
        raise ValueError("tree optimizations require a module tree")
    if workers == 12:
        confirmed()
    flags = old.settings([x for x in features if x not in EXTRA])
    flags.update(SC2_V18_TREE_PARAMS=str(int("tree-params" in features)),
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


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("map", type=Path, nargs="?")
    parser.add_argument("--module", choices=FLAGS, default="Text")
    parser.add_argument("--mode", choices=("Original","Auto","Experimental","Performance","Maximum"), default="Auto")
    parser.add_argument("--workers", type=int, choices=WIDTHS)
    parser.add_argument("--enable", nargs="+", choices=FEATURES)
    opts = parser.parse_args()
    features, workers = select(opts.mode, opts.enable or (), opts.workers)
    cmd = command(opts.map, opts.module) if opts.map else [
        (catalog_launch.GAME / "Support64/SC2Editor_x64.exe").resolve(strict=True), "-product", "SC2"]
    if not features:
        print("0.18 Preview. Штатный запуск без DLL.")
        subprocess.Popen(cmd, cwd=Path(cmd[0]).parent)
        return
    confirmed()
    flags = settings(features, workers)
    catalog_launch.LIBRARY = DLL.resolve(strict=True)
    os.environ.update(flags, SC2_V13_REPORT="0")
    print("0.18 Preview", opts.mode, workers, *features, flush=True)
    with OpeningIdentity(cmd[0]) as identity:
        with catalog_launch.start_editor(cmd, pending=identity, controls17=True) as pid:
            old.monitor(pid, time.perf_counter(), catalog_launch.record, identify=old.window_label)


if __name__ == "__main__":
    main()
