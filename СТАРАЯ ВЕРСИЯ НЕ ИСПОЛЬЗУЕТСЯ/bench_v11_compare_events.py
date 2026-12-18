"""Observer cost A/B. The private fixture records internal timestamps with/without events."""

import argparse
import contextlib
import hashlib
import io
import json
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from types import SimpleNamespace

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, run


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def one(mode, n, scenarios, pause, folder):
    f = folder / "sample.json"
    cfg = SimpleNamespace(
        n=n, scenarios=scenarios, pause_ms=pause, mode=mode, cycles=1, capacity=20000, save=f
    )
    # A disposable working file, separate from the published results directory.
    output = io.StringIO()
    try:
        with contextlib.redirect_stdout(output):
            run(cfg)
    except BaseException:
        print(output.getvalue(), flush=True)
        raise
    data = json.loads(f.read_text("utf8"))
    f.unlink()
    return data


def run_pairs(args):
    folder = args.folder
    folder.mkdir(parents=True, exist_ok=False)
    scratch = ROOT / ".work" / "observer" / folder.resolve().name
    scratch.mkdir(parents=True, exist_ok=False)
    metadata = dict(
        start=datetime.now(timezone.utc).isoformat(),
        baseline=args.baseline,
        other=args.other,
        n=args.n,
        scenarios=args.scenarios,
        pause_ms=args.pause_ms,
        pairs=args.pairs,
        hashes={
            s: sha(ROOT / s)
            for s in (
                "bench_v11_events.py",
                "bench_v11_fixture.cpp",
                "bench_v11_compare_events.py",
                "v11_watch.py",
                "v11_readiness.py",
                ".work/fixture11.exe",
            )
        },
    )
    (folder / "meta.json").write_text(json.dumps(metadata, indent=2), "utf8")
    with (folder / "measurements.jsonl").open("x", encoding="utf8", newline="\n") as out:
        for i in range(-1, args.pairs):
            order = list(args.scenarios)
            off = (i + 1) % len(order)
            order = order[off:] + order[:off]
            for slot in (0, 1):
                arm = slot ^ (i & 1)
                mode = (args.baseline, args.other)[arm]
                conditions = other_work()
                data = one(mode, args.n, order, args.pause_ms, scratch)
                conditions = sorted(set(conditions) | set(other_work()))
                entry = dict(
                    pair=i,
                    slot=slot,
                    arm=arm,
                    mode=mode,
                    order=order,
                    conditions=conditions,
                    **data,
                )
                print(json.dumps(entry, separators=(",", ":")), file=out, flush=True)
            print("Warmup" if i < 0 else f"Pair {i + 1}/{args.pairs}", flush=True)
    stats = analyze(folder)
    (folder / "summary.json").write_text(json.dumps(stats, indent=2), "utf8")
    print("Verified", len(stats["comparisons"]), "results")


def analyze(folder):
    meta = json.loads((folder / "meta.json").read_text("utf8"))
    rows = [
        json.loads(line) for line in (folder / "measurements.jsonl").read_text("utf8").splitlines()
    ]
    picked = {}
    busy = set()
    lost = 0
    for row in rows:
        i, arm, slot = row["pair"], row["arm"], row["slot"]
        if not (-1 <= i < meta["pairs"] and arm in (0, 1) and slot == arm ^ (i & 1)):
            raise ValueError("Invalid pair or arm")
        if row["mode"] != [meta["baseline"], meta["other"]][arm]:
            raise ValueError("Unexpected arm configuration")
        if row["conditions"] and i >= 0:
            busy.add(i)
        lost += row["observer"]["lost"]
        order = [x["scenario"] for x in row["samples"]]
        if order != row["order"] or sorted(order) != sorted(meta["scenarios"]):
            raise ValueError("Unexpected scenarios")
        for sample in row["samples"]:
            scenario = sample["scenario"]
            key = (i, arm, scenario)
            if key in picked or sample["n"] != meta["n"] or not sample["verified"]:
                raise ValueError("Invalid or duplicate observation")
            marks = sample["inside_ns"]
            observed = sample["offset_ns"]
            if not (
                marks["fill-end"] <= observed["content"]
                and marks["dependent-ready"] <= observed["verified"]
                and marks["count-external"] >= observed["reply"]
            ):
                raise ValueError("Incorrect content or premature query")
            picked[key] = dict(
                order=order,
                fill=marks["fill-end"] - marks["fill-start"],
                reply=observed["reply"],
                inside=marks["return"],
                content=observed["content"],
                action=observed["verified"],
                max_probe=row["observer"]["longest_ns"]["wm_null"],
            )
    comparisons = []
    for scenario in meta["scenarios"]:
        for metric in ("fill", "inside", "reply", "content", "action"):
            a, b = [], []
            for i in range(-1, meta["pairs"]):
                x, y = [picked[i, arm, scenario] for arm in (0, 1)]
                if x["order"] != y["order"]:
                    raise ValueError("Unpaired scenario order")
                if i >= 0:
                    a.append(x[metric] / 1e6)
                    b.append(y[metric] / 1e6)
            diffs = [v - u for u, v in zip(a, b)]
            p95 = lambda items: sorted(items)[(95 * len(items) + 99) // 100 - 1]
            comparisons.append(
                dict(
                    scenario=scenario,
                    metric=metric,
                    pairs=len(a),
                    a_ms=median(a),
                    b_ms=median(b),
                    diff_ms=median(diffs),
                    wins_b=sum(v < 0 for v in diffs),
                    a_p95=p95(a),
                    b_p95=p95(b),
                    a_max=max(a),
                    b_max=max(b),
                )
            )
    return dict(concurrent_pairs=sorted(busy), dropped=lost, comparisons=comparisons)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--n", type=int, default=1000)
    parser.add_argument(
        "--baseline", choices=["full", "creation", "presence", "poll"], default="poll"
    )
    parser.add_argument("--other", choices=["full", "creation", "presence", "poll"], default="full")
    parser.add_argument("--scenarios", nargs="+", type=int, choices=range(6), default=[0, 1, 2, 4])
    parser.add_argument("--pairs", type=int, default=7)
    parser.add_argument("--pause-ms", type=float, default=3)
    args = parser.parse_args()
    if args.check:
        if analyze(args.folder) != json.loads((args.folder / "summary.json").read_text("utf8")):
            raise SystemExit("Incorrect comparison")
        print("Verified", args.folder.name)
    else:
        if not (1 <= args.n <= 50000 and 1 <= args.pairs <= 100 and 0 <= args.pause_ms <= 100):
            parser.error("Parameters out of range")
        run_pairs(args)
