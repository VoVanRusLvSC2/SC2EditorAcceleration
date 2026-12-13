"""Control-only module startup, synchronisation and switching on private windows."""

import argparse
import json
import os
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import percentile, run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

ARMS = ("stock", "empty", "v10", "filtered", "created", "local")
RESOURCE = (
    "sends",
    "created",
    "checks",
    "edits",
    "cycles",
    "private",
    "peak",
    "handles",
    "gdi",
    "user",
)


def parse(raw, arm, batches, repeat):
    top, *rows = raw.splitlines()
    pid, tid, hz = map(int, top.split(","))
    enforce(
        pid > 0 and tid > 0 and hz > 0 and len(rows) == batches + 122, "Missing fixture results"
    )
    pages = []
    previous = 0
    for i, line in enumerate(rows[:batches]):
        code, *values = line.split(",")
        index, a, b, d, e, f = map(int, values)
        enforce(code == "p" and index == i and previous < a < b < d < e < f, "Invalid page")
        pages.append([a, b, d, e, f])
        previous = f
    switches = []
    for i, line in enumerate(rows[batches + 1 : -1]):
        code, *values = line.split(",")
        index, a, b = map(int, values)
        enforce(code == "r" and index == i and previous < a < b, "Invalid switch")
        switches.append([a, b])
        previous = b
    first, match, *a = rows[batches].split(",")
    last, *b = rows[-1].split(",")
    enforce(first == "m" and int(match) == tid and last == "end", "Thread mismatch")

    def counters(items, num):
        x = dict(zip(RESOURCE, map(int, items), strict=True))
        enforce(x["edits"] == num * 16 and x["cycles"] > 0 and x["private"] > 0, "Invalid page")
        enforce((x["created"] >= num * 81) == (arm in ("local", "created")), "Wrong creation count")
        enforce(
            (x["sends"] >= num * 80) == (arm in ("empty", "v10", "filtered")),
            "Wrong delivery count",
        )
        if arm == "v10":
            enforce(x["sends"] == x["checks"], "Lost messages")
        if arm == "filtered":
            enforce(0 < x["checks"] < x["sends"], "Not filtered")
        if arm == "local":
            enforce(x["created"] == x["checks"], "Missed creation")
        return x

    return dict(
        arm=arm,
        pages=pages,
        repeat=repeat,
        hz=hz,
        switches=switches,
        opened=counters(a, batches),
        closed=counters(b, batches + 2),
    )


def invoke(desk, arm, batches, repeat):
    exe = ROOT / ".work" / ("panels11.exe" if arm == "local" else "panels10.exe")
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env["SC2_ACCEL_CATALOG"] = "1"
    output = run_child([str(exe), desk, str(ARMS.index(arm)), str(batches), str(repeat)], env, desk)
    return parse(output, arm, batches, repeat)


def calculate(row):
    hz = row["hz"]

    def ms(delta):
        return delta * 1000 / hz

    totals = {
        k: ms(sum(item[b] - item[a] for item in row["pages"]))
        for k, a, b in [
            ("create", 0, 1),
            ("fill", 1, 2),
            ("use", 2, 3),
            ("close", 3, 4),
            ("setup", 0, 3),
            ("total", 0, 4),
        ]
    }
    times = [ms(b - a) for a, b in row["switches"]]
    return dict(
        **totals,
        switch=median(times),
        switch95=percentile(times),
        longest=max(times),
        cyclesSetup=row["opened"]["cycles"],
        cyclesSwitch=row["closed"]["cycles"],
        calls=row["closed"]["created"] + row["closed"]["sends"],
        checks=row["closed"]["checks"],
        private=row["closed"]["private"],
        peak=row["closed"]["peak"],
        gdi=row["closed"]["gdi"],
        user=row["closed"]["user"],
        handles=row["closed"]["handles"],
    )


def order(i, arms):
    index = i // 2 % len(arms)
    base = arms[index:] + arms[:index]
    return list(reversed(base)) if i % 2 else base


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms = meta["arms"]
    enforce(len(rows) == meta["groups"] * len(arms), "Incomplete panel trials")
    values = {k: [] for k in arms}
    for i, row in enumerate(rows):
        group, j = divmod(i, len(arms))
        k = order(group, arms)[j]
        enforce(
            row["arm"] == k
            and row["group"] == group
            and len(row["switches"]) == 120
            and len(row["pages"]) == meta["batches"]
            and row["repeat"] == meta["repeat"],
            "Sequence mismatch",
        )
        values[k].append(calculate(row))

    def stats(x):
        return dict(n=len(x), median=median(x), p95=percentile(x), max=max(x))

    keys = values[arms[0]][0]
    by = {
        arm: {key: stats([x[key] for x in entries]) for key in keys}
        for arm, entries in values.items()
    }
    paired = {}
    for a in arms:
        for b in arms:
            if a == b:
                continue
            checks = {}
            for key in keys:
                diff = [
                    right[key] - left[key] for left, right in zip(values[a], values[b], strict=True)
                ]
                checks[key] = dict(
                    change=median(diff),
                    wins=sum(d < 0 for d in diff),
                    losses=sum(d > 0 for d in diff),
                )
            paired[a + "-" + b] = checks
    return dict(busy=sum(bool(r["busy"]) for r in rows), values=values, stats=by, pairs=paired)


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Invalid summary")
        print("Verified", folder.name)
        return
    enforce(
        1 <= args.groups <= 48
        and 1 <= args.batches <= 128
        and 1 <= args.repeat <= 50000
        and len(set(args.arms)) == len(args.arms) >= 2,
        "Invalid bounds",
    )
    sources = (
        "bench_v11_panels.cpp",
        "bench_v11_panels_control.cpp",
        "bench_v11_panels.py",
        "catalog_dispatch.h",
        "catalog_controls.h",
        ".work/panels11.exe",
        ".work/panels10.exe",
    )
    folder.mkdir(exist_ok=False, parents=True)
    exclusive(
        folder / "meta.json",
        dict(
            start=stamp(),
            batches=args.batches,
            groups=args.groups,
            repeat=args.repeat,
            arms=list(args.arms),
            sha={Path(k).name: digest(ROOT / k) for k in sources},
        ),
    )
    with (
        isolated() as (_, name),
        (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out,
    ):
        for i in range(args.groups):
            for arm in order(i, args.arms):
                busy = other_work()
                row = invoke(name, arm, args.batches, args.repeat)
                row.update(group=i, end=stamp(), busy=sorted(set(busy + other_work())))
                print(json.dumps(row, separators=(",", ":")), file=out, flush=True)
                print(stamp(), i, arm, round(calculate(row)["setup"], 2), flush=True)
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--batches", type=int, default=16)
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--repeat", type=int, default=1000)
    p.add_argument("--arms", nargs="+", choices=ARMS, default=ARMS)
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
