"""Paired reversals to separate the synchronous tool display from host completion."""

import argparse
import json
import tempfile
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import LAB, ROOT, isolated
from bench_v11_overlap import group
from bench_v11_overlay import ARM, base, invoke, summarize
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

FIELDS = (
    "command",
    "ready",
    "cycles",
    "worstBeat",
    "allMax",
    "deiconifyMax",
    "helperReady",
    "helperCpu",
    "hostCpu",
    "lag",
    "private",
    "peak",
)


def sequence(i, a, b):
    return [b, a, b] if i % 2 else [a, b, a]


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    a, b = meta["arms"]
    enforce(a != b and len(rows) == 3 * meta["groups"], "Incomplete reversals")
    values = {a: [], b: []}
    trials = []
    for i in range(meta["groups"]):
        seq = sequence(i, a, b)
        trio = []
        for j, arm in enumerate(seq):
            r = rows[i * 3 + j]
            enforce(r["arm"] == arm and r["group"] == i, "Order mismatch")
            v = summarize(r, meta["host"], meta["n"], meta["stride"], meta["schedule"])
            values[arm].append(v)
            trio.append(v)
        one = {}
        for key in FIELDS:
            left, middle, right = [v[key] for v in trio]
            change = (middle - (left + right) / 2) * (-1 if i % 2 else 1)
            one[key] = dict(
                change=change,
                both=(middle > max(left, right) if i % 2 else middle < min(left, right)),
                neither=(middle < min(left, right) if i % 2 else middle > max(left, right)),
            )
        trials.append(one)
    metrics = {}
    for k in FIELDS:
        seq = [t[k] for t in trials]
        metrics[k] = dict(
            arms={arm: group([r[k] for r in vals]) for arm, vals in values.items()},
            change=median(r["change"] for r in seq),
            both=sum(r["both"] for r in seq),
            neither=sum(r["neither"] for r in seq),
            wins=sum(r["change"] < 0 for r in seq),
        )
    return dict(metrics=metrics, trials=trials, busy=sum(bool(r["busy"]) for r in rows))


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Invalid stored summary")
        print("Verified", folder.name)
        return
    enforce(
        2 <= args.groups <= 48
        and args.groups % 2 == 0
        and 3 <= args.stride <= args.n <= 50000
        and len(set(args.arms)) == 2,
        "Invalid options",
    )
    files = [
        "bench_v11_overlay_reversal.py",
        "bench_v11_overlay.py",
        "bench_v11_overlap.py",
        "bench_v11_gate.h",
        "bench_v11_shapes.cpp",
        "bench_v11_path_host.cpp",
        "catalog_dispatch.h",
        "catalog_batch.h",
        "model_picker.py",
        "modules.py",
        "picker_windows.py",
        "ui_delivery.py",
        "anchor_gate.py",
        ".work/" + base.HOSTS[args.host] + ".exe",
    ]
    sha = {Path(p).name: digest(ROOT / p) for p in files}
    folder.mkdir(exist_ok=False, parents=True)
    exclusive(
        folder / "meta.json",
        dict(
            at=stamp(),
            schedule=args.schedule,
            host=args.host,
            n=args.n,
            stride=args.stride,
            arms=args.arms,
            groups=args.groups,
            sha=sha,
        ),
    )
    LAB.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=LAB) as tmp, isolated() as (_, d):
        doc = Path(tmp) / "Offline.SC2Map"
        doc.touch()
        with (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out:
            for i in range(args.groups):
                for arm in sequence(i, *args.arms):
                    busy = other_work()
                    row = invoke(d, arm, args.host, args.n, args.stride, doc, args.schedule)
                    row.update(group=i, busy=sorted(set(busy) | set(other_work())))
                    out.write(json.dumps(row, separators=(",", ":")) + "\n")
                    out.flush()
                    summarize(row, args.host, args.n, args.stride, args.schedule)
                print(stamp(), i, flush=True)
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--host", choices=base.HOSTS, default="auto")
    p.add_argument("--n", type=int, default=50000)
    p.add_argument("--stride", type=int, default=10)
    p.add_argument("--schedule", choices=("boost", "normal"), default="boost")
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--arms", nargs=2, choices=ARM, default=["show", "quick"])
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
