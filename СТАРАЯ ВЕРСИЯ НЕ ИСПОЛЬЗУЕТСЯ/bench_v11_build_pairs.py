"""Whole open/selection time with varying message volume, alternating ABA and BAB."""

import argparse
import json
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_cross import compare
from bench_v11_events import ROOT, isolated
from bench_v11_panels import order
from bench_v11_shapes import ARMS, calculate, check, launch, parse
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp


def sequence(i, arms):
    return [arms[j ^ (i & 1)] for j in (0, 1, 0)]


def effect(values):
    result = compare(values)
    spread = [abs(a - b) for a, _, b in values]
    result.update(
        repeatGap=median(spread),
        beyondGap=sum(abs(m - (a + b) / 2) > abs(a - b) for a, m, b in values),
    )
    return result


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms, shapes = meta["arms"], meta["shapes"]
    enforce(len(rows) == meta["groups"] * 3 and len(set(arms)) == 2, "Incomplete reversals")
    values = {s: [] for s in shapes}
    for i in range(meta["groups"]):
        rotation = order(i, shapes)
        triple = rows[3 * i : 3 * i + 3]
        for arm, r in zip(sequence(i, arms), triple, strict=True):
            enforce(r["arm"] == arm and r["group"] == i, "Wrong order")
            check(r, arm, meta["n"], meta["flags"], rotation, meta["readback"])
        for j, s in enumerate(rotation):
            values[s].append([calculate(run["rows"][j], run["hz"]) for run in triple])
    stats = {
        s: {key: effect([[x[key] for x in group] for group in data]) for key in data[0][0]}
        for s, data in values.items()
    }
    return dict(stats=stats, busy=sum(bool(r["busy"]) for r in rows))


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Invalid stored summary")
        print("Verified", folder.name)
        return
    enforce(
        2 <= args.groups <= 48
        and args.groups % 2 == 0
        and 1 <= args.n <= 50000
        and len(set(args.arms)) == 2
        and 0 <= args.flags < 256
        and 0 <= args.readback <= 256
        and 1 <= len(args.shapes) == len(set(args.shapes)) <= 24
        and all(parse(s)[0] <= args.n for s in args.shapes),
        "Invalid options",
    )
    files = [
        "bench_v11_build_pairs.py",
        "bench_v11_shapes.py",
        "bench_v11_cross.py",
        "bench_v11_shapes.cpp",
        "bench_v11_shapes_local.cpp",
        "bench_v11_path_host.cpp",
        "catalog_dispatch.h",
        "catalog_forward.h",
        "catalog_controls.h",
        "catalog_batch.h",
        ".work/shapes11.exe",
        ".work/shapes10.exe",
    ]
    sha = {Path(p).name: digest(ROOT / p) for p in files}
    folder.mkdir(exist_ok=False, parents=True)
    exclusive(
        folder / "meta.json",
        dict(
            at=stamp(),
            readback=args.readback,
            flags=args.flags,
            n=args.n,
            shapes=args.shapes,
            arms=args.arms,
            groups=args.groups,
            sha=sha,
        ),
    )
    with isolated() as (_, d):
        with (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out:
            for i in range(args.groups):
                rotation = order(i, args.shapes)
                for arm in sequence(i, args.arms):
                    busy = other_work()
                    row = launch(d, arm, args.n, args.flags, rotation, args.readback)
                    row.update(group=i, end=stamp(), busy=sorted(set(busy) | set(other_work())))
                    check(row, arm, args.n, args.flags, rotation, args.readback)
                    out.write(json.dumps(row, separators=(",", ":")) + "\n")
                    out.flush()
                print(stamp(), i, flush=True)
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--n", type=int, default=5000)
    p.add_argument("--flags", type=int, default=0)
    p.add_argument("--shapes", nargs="+", default=["10x2", "100x4"])
    p.add_argument("--readback", type=int, default=1)
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--arms", nargs=2, choices=ARMS, default=["auto", "auto-read"])
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
