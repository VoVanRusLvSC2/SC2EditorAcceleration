"""Recompute saved offline series without starting processes or opening windows."""

import argparse
from pathlib import Path

import bench_v11_batch as paint
import bench_v11_branches as branches
import bench_v11_build_pairs as interleaved
import bench_v11_census as census
import bench_v11_choice as choice
import bench_v11_compare_events as events
import bench_v11_cross as cross
import bench_v11_overlap as overlap
import bench_v11_overlay as overlay
import bench_v11_overlay_reversal as gate
import bench_v11_panels as panels
import bench_v11_paths as paths
import bench_v11_priority as priority
import bench_v11_query as query
import bench_v11_retire as retire
import bench_v11_reversal as reversal
import bench_v11_shapes as shapes
import bench_v11_slices as slices
import bench_v11_trace as trace
import bench_v11_transitions as transitions
import bench_v11_volume as volume
import test_v11_active as active
import test_v11_chain as chain
import test_v11_milestones as milestones
import test_v11_query as paths_check
import test_v11_reads as reads
import test_v11_script as script
import test_v11_shape as shape
import v11_fill_report as fill
from bench_visible import digest
from v11_series import enforce, exclusive, read

ROOT = Path(__file__).resolve().parent / "evidence-v11"
EXCLUDED = {
    "events-cost-1k",
    "slices-visible-5000",
    "overlay-first-20000",
    "shapes-guard-late-5000-0",
}
TYPES = {
    "paint": paint.analyze,
    "branches": branches.report,
    "choice": choice.report,
    "census": lambda p: census.analyze(read(p / "raw.json")),
    "events": events.analyze,
    "slices": slices.summary,
    "shapes": shapes.report,
    "overlap": overlap.report,
    "overlay": overlay.report,
    "gate": gate.report,
    "interleaved": interleaved.report,
    "trace": trace.analyze,
    "panels": panels.report,
    "priority": priority.report,
    "paths": paths.report,
    "query": query.report,
    "retire": retire.report,
    "switch": cross.report,
    "transitions": transitions.report,
    "volume": volume.report,
}


def check(p):
    if (p / "records.jsonl").is_file():
        fn = reversal.analyze
    else:
        fn = TYPES[p.name.split("-")[0]]
    enforce(fn(p) == read(p / "summary.json"), "Statistics differ for " + p.name)


def verify():
    folders = []
    files = {}
    for p in sorted(ROOT.iterdir()):
        if not p.is_dir() or p.name in {"checkpoints", "primary"}:
            continue
        if p.name in EXCLUDED:
            enforce(not (p / "summary.json").exists(), "Update exclusions")
            continue
        check(p)
        folders.append(p.name)
        for f in sorted(p.iterdir()):
            if f.is_file():
                files[f.relative_to(ROOT).as_posix()] = digest(f)
    for name, key, method in [
        ("navigation-check", "summary", active.summary),
        ("read-active-check", "summary", active.summary),
        ("reads-check", "summary", reads.summary),
        ("query-check", "summary", paths_check.summary),
        ("query-bounds", "summary", paths_check.summary),
        ("query-matrix", "summary", paths_check.summary),
        ("forward-check", "summary", chain.verify),
        ("script-check", "total", script.check),
        ("script-density", "total", script.check),
        ("shape-check", "total", shape.check),
        ("shape-later-check", "total", shape.check),
        ("fill-check", "result", lambda d: milestones.summary(d["rows"])),
    ]:
        p = ROOT / (name + ".json")
        d = read(p)
        enforce(d[key] == method(d), "Failed " + name)
        files[p.name] = digest(p)
    p = ROOT / "fill-cost.json"
    enforce(fill.standalone(ROOT / "fill-overhead-5000") == read(p), "Insertion totals")
    files[p.name] = digest(p)
    return dict(verified=folders, excluded=sorted(EXCLUDED), sha256=files)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--save", type=Path)
    p.add_argument("--match", type=Path)
    args = p.parse_args()
    result = verify()
    if args.save:
        exclusive(args.save, result)
    if args.match:
        saved = read(args.match)
        for folder in saved["verified"]:
            enforce(folder in result["verified"], "Missing " + folder)
        for name, expected in saved["sha256"].items():
            enforce(result["sha256"].get(name) == expected, "File differs " + name)
    print("Recomputed", len(result["verified"]), "folders,", len(result["sha256"]), "files")
