"""Paired Win32 tests on fully owned controls, with internal and external timestamps."""

import argparse
import hashlib
import json
from datetime import datetime, timezone
from pathlib import Path
from statistics import median
from uuid import uuid4

from bench_primary_v10 import other_work
from bench_v11_events import (
    LAB,
    ROOT,
    EventStream,
    WindowView,
    check_action,
    identity,
    isolated,
    launch,
    need,
    validate,
)
from v11_metrics import Counters, delta


def timestamp():
    return datetime.now(timezone.utc).isoformat()


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def measure(args):
    folder = args.folder
    folder.mkdir(parents=True, exist_ok=False)
    metadata = dict(
        start=timestamp(),
        pairs=args.pairs,
        sizes=args.sizes,
        scenarios=args.arms,
        mode=args.mode,
        pause_ms=args.pause_ms,
        hashes={
            s: sha(ROOT / s)
            for s in (
                "bench_v11_events.py",
                "bench_v11_fixture.cpp",
                "bench_v11_batch.py",
                "v11_metrics.py",
                "v11_watch.py",
                "v11_readiness.py",
                ".work/fixture11.exe",
            )
        },
    )
    (folder / "meta.json").write_text(json.dumps(metadata, indent=2), "utf8")
    with (folder / "data.jsonl").open("x", encoding="utf8", newline="\n") as out:
        for i in range(-1, args.pairs):
            path = LAB / uuid4().hex
            samples = []
            with isolated() as (desk, name), launch(name, path) as app:
                tid, _ = identity(app.hwnd)
                with (
                    EventStream(app.pid, app.created, mode=args.mode) as stream,
                    Counters(app.process, app.pid, app.created, tid) as counters,
                ):
                    view = WindowView(stream, desk)
                    off = (i + 1) % len(args.sizes)
                    order = args.sizes[off:] + args.sizes[:off]
                    for pos, n in enumerate(order):
                        for slot in (0, 1):
                            arm = slot ^ ((i + args.sizes.index(n)) & 1)
                            scenario = args.arms[arm]
                            concurrent = other_work()
                            app.check()
                            stream.pump()
                            before = counters.sample(0)
                            origin = app.post("open", scenario, n)
                            row, key = check_action(
                                view, stream.windows.owner, origin, n, args.pause_ms / 1000
                            )
                            after = counters.sample(0)
                            app.post("dismiss")
                            app.wait()
                            stream.pump()
                            closed = counters.sample(0)
                            concurrent = sorted(set(concurrent) | set(other_work()))
                            row.update(
                                pair=i,
                                slot=slot,
                                arm=arm,
                                n=n,
                                scenario=scenario,
                                _origin=origin,
                                concurrent=concurrent,
                                cost=delta(before, after),
                                close=delta(after, closed),
                                peak=after["peak_rss"],
                                private=after["private"],
                                handles=closed["handles"],
                                user=closed["user"],
                                gdi=closed["gdi"],
                            )
                            samples.append(row)
                    stream.confirm()
                    stats = view.summary()
            validate(samples, app.markers())
            print(
                json.dumps(dict(pair=i, rows=samples, observer=stats), separators=(",", ":")),
                file=out,
                flush=True,
            )
            print(timestamp(), "pair", i, "/", args.pairs, flush=True)
    report = analyze(folder)
    (folder / "summary.json").write_text(json.dumps(report, indent=2) + "\n", "utf8", newline="\n")
    print("Validated", len(report), "paired metrics")


def extract(row):
    x = row["offset_ns"]
    truth = row["inside_ns"]
    cost = row["cost"]
    return dict(
        first_action_ms=x["verified"] / 1e6,
        response_ms=x["reply"] / 1e6,
        content_ms=x["content"] / 1e6,
        fill_ms=(truth["fill-end"] - truth["fill-start"]) / 1e6,
        dispatch_to_last_ms=(truth["last-node"] - truth["command"]) / 1e6,
        restore_ms=(truth["fill-end"] - truth["last-node"]) / 1e6,
        selection_ms=(truth["dependent-ready"] - truth["select-external"]) / 1e6,
        total_ms=(truth["destroy"] - truth["command"]) / 1e6,
        cpu_ms=(cost["kernel_ns"] + cost["user_ns"]) / 1e6,
        ui_cpu_ms=(cost["ui_kernel_ns"] + cost["ui_user_ns"]) / 1e6,
        ui_cycles=cost["ui_cycles"],
        private_bytes=row["private"],
        peak_bytes=row["peak"],
        gdi_closed=row["gdi"],
        user_closed=row["user"],
        handles_closed=row["handles"],
    )


def analyze(folder):
    meta = json.loads((folder / "meta.json").read_text("utf8"))
    data = [json.loads(line) for line in (folder / "data.jsonl").read_text("utf8").splitlines()]
    need([s["pair"] for s in data] == list(range(-1, meta["pairs"])), "Missing or duplicate pair")
    report = []
    for n in meta["sizes"]:
        a, b = [], []
        busy = []
        for pair in data:
            rows = [s for s in pair["rows"] if s["n"] == n]
            need(len(rows) == 2 and len(pair["rows"]) == 2 * len(meta["sizes"]), "Missing arms")
            i = pair["pair"]
            for slot, x in enumerate(rows):
                arm = slot ^ ((i + meta["sizes"].index(n)) & 1)
                need(
                    x["slot"] == slot
                    and x["arm"] == arm
                    and x["scenario"] == meta["scenarios"][arm]
                    and x["pair"] == i
                    and x["n"] == n,
                    "Wrong order or scenario",
                )
                need(x["verified"] and x["confirmed"] and not x["error"], "Unverified action")
                need(
                    x["inside_ns"]["count-external"] >= x["offset_ns"]["reply"]
                    and x["inside_ns"]["fill-end"] <= x["offset_ns"]["content"]
                    and x["inside_ns"]["dependent-ready"] <= x["offset_ns"]["verified"],
                    "Inconsistent fixture timestamps",
                )
                if i >= 0:
                    [a, b][arm].append(extract(x))
            if i >= 0 and any(x["concurrent"] for x in rows):
                busy.append(i)
        for key in a[0]:
            x, y = [[row[key] for row in rows] for rows in (a, b)]
            diffs = [v - u for u, v in zip(x, y)]
            p95 = lambda seq: sorted(seq)[(95 * len(seq) + 99) // 100 - 1]
            report.append(
                dict(
                    n=n,
                    pairs=len(x),
                    busy=busy,
                    metric=key,
                    a=median(x),
                    b=median(y),
                    difference=median(diffs),
                    wins_b=sum(v < 0 for v in diffs),
                    a_p95=p95(x),
                    b_p95=p95(y),
                    a_max=max(x),
                    b_max=max(y),
                )
            )
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--sizes", nargs="+", type=int, default=[1000, 5000, 20000, 50000])
    parser.add_argument("--pairs", type=int, default=8)
    parser.add_argument("--mode", choices=("full", "poll", "creation", "presence"), default="poll")
    parser.add_argument("--arms", nargs=2, type=int, choices=range(7), default=[2, 6])
    parser.add_argument("--pause-ms", type=float, default=5)
    options = parser.parse_args()
    if options.check:
        need(
            analyze(options.folder)
            == json.loads((options.folder / "summary.json").read_text("utf8")),
            "Different summary",
        )
        print("Verified", options.folder.name)
    else:
        if not (
            1 <= options.pairs <= 100
            and len(options.sizes) == len(set(options.sizes))
            and all(0 < n <= 50000 for n in options.sizes)
            and 0 <= options.pause_ms <= 100
        ):
            parser.error("Parameters out of range")
        measure(options)
