"""Observe selection, scroll and dependent updates on an owned Win32 tree."""

import argparse
import json
import os
from pathlib import Path

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_panels import order
from bench_v11_trace import run_child
from bench_v11_volume import stats
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

ARMS = {"stock": 0, "current": 1, "ensure": 2, "zero": 3, "one": 4, "plain": 5, "buffered": 6}


def invoke(desk, arm, case):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env.update(
        SC2_ACCEL_CATALOG="1",
        SC2_V11_TREE_FORWARD="1",
        SC2_V11_TREE_ACTIVE="1",
        SC2_V11_NATIVE_PATH="1",
        SC2_V11_TREE_READ="1",
        SC2_V11_TREE_COUNT="1",
        SC2_ACCEL_BUFFERED="0" if arm == "plain" else "1",
    )
    cmd = [
        str(ROOT / ".work/choice11.exe"),
        desk,
        str(case[0]),
        str(ARMS[arm]),
        *map(str, case[1:]),
    ]
    header, base, *data = run_child(cmd, env, desk, timeout_ms=120000).splitlines()
    hz = int(header.split(",")[-1])
    return dict(
        arm=arm,
        hz=hz,
        setup=list(map(int, base.split())),
        rows=[list(map(int, x.split())) for x in data],
    )


def measure(r, arm, case):
    ident, route, n, events = case
    enforce(r["arm"] == arm and r["hz"] > 0 and ident in {18, 28}, "Wrong process data")
    initial, actual, buffered = r["setup"]
    enforce(buffered == int(arm not in {"stock", "plain"}), "Unexpected buffering")
    enforce(actual == {"zero": 0, "one": 1}.get(arm, initial), "Unexpected timer")
    rows = r["rows"]
    enforce(len(rows) == events, "Wrong event count")
    source = {
        "prepare": [],
        "select": [],
        "dependent": [],
        "check": [],
        "flush": [],
        "draw": [],
        "total": [],
    }
    moved = 0
    before = 1
    for i, rec in enumerate(rows):
        (
            prep,
            select,
            write,
            verify,
            update,
            paint,
            cpu,
            item,
            changed,
            opened,
            draws,
            first,
            last,
            y,
        ) = rec
        expected = (
            1
            + [(i + 1) % 8, (i + 1) % n, (i * 37 + 7) % n, ((i * 3) % (n // 25)) * 25 + 1 + i % 24][
                route
            ]
        )
        enforce(
            item == expected
            and changed == int(before != item)
            and min(rec[:13]) >= 0
            and 1 <= first <= n
            and 1 <= last <= n,
            "Invalid selection",
        )
        before = item
        moved += first != last
        total = prep + select + verify + update
        enforce(total > 0 and total >= max(write, paint) and cpu > 0, "Invalid component timing")
        for key, value in zip(
            source, (prep, select, write, verify, update, paint, total), strict=True
        ):
            source[key].append(round(value * 1e6 / r["hz"], 3))
    out = dict(
        moved=moved,
        expanded=sum(x[9] for x in rows),
        draws=sum(x[10] for x in rows),
        cycles=sum(x[6] for x in rows),
    )
    for key, seq in source.items():
        out.update({key + k.title() + "Us": value for k, value in stats(seq).items() if k != "n"})
    out["totalUs"] = round(sum(source["total"]), 3)
    return out


def state(r):
    return [x[7:10] + x[11:] for x in r["rows"]]


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms, groups = meta["arms"], meta["groups"]
    enforce(len(rows) == groups * len(arms), "Incomplete choice test")
    values = {k: [] for k in arms}
    outcomes = {k: [] for k in arms}
    for i, r in enumerate(rows):
        group, j = divmod(i, len(arms))
        k = order(group, arms)[j]
        enforce(
            r["group"] == group,
            "Rotation or notification mismatch",
        )
        values[k].append(measure(r, k, meta["case"]))
        outcomes[k].append(state(r))
    data = {
        a: {key: stats([x[key] for x in records]) for key in records[0]}
        for a, records in values.items()
    }
    pairs = {}
    for i, a in enumerate(arms):
        for b in arms[i + 1 :]:
            va, vb = values[a], values[b]
            pairs[a + "-" + b] = {}
            for key in va[0]:
                ds = [round(y[key] - x[key], 4) for x, y in zip(va, vb, strict=True)]
                pairs[a + "-" + b][key] = dict(
                    **stats(ds), lower=sum(d < 0 for d in ds), higher=sum(d > 0 for d in ds)
                )
    changes = {
        k: sum(
            item != ref
            for part, base in zip(results, outcomes[arms[0]], strict=True)
            for item, ref in zip(part, base, strict=True)
        )
        for k, results in outcomes.items()
    }
    return dict(
        busy=sum(bool(r["busy"]) for r in rows), stats=data, pairs=pairs, changedState=changes
    )


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Invalid summary")
        print("Verified", folder.name)
        return
    arms, case = args.arms, args.case
    ident, route, n, events = case
    enforce(
        1 <= args.groups <= 48
        and 2 <= len(arms) == len(set(arms))
        and ident in (18, 28)
        and 100 <= n <= 5000
        and 0 <= route <= 3
        and 100 <= events <= 1000
        and n % 25 == 0,
        "Invalid case",
    )
    folder.mkdir(exist_ok=False, parents=True)
    sources = (
        "bench_v11_choice.cpp",
        "test_v11_dispatch.cpp",
        "catalog_dispatch.h",
        "catalog_forward.h",
        "catalog_active.h",
        "catalog_controls.h",
        "bench_v11_choice.py",
        ".work/choice11.exe",
    )
    exclusive(
        folder / "meta.json",
        dict(
            start=stamp(),
            groups=args.groups,
            case=case,
            arms=list(arms),
            sha={Path(k).name: digest(ROOT / k) for k in sources},
        ),
    )
    with (
        isolated() as (_, desk),
        (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out,
    ):
        for i in range(args.groups):
            for k in order(i, arms):
                busy = other_work()
                row = invoke(desk, k, case)
                row.update(group=i, finished=stamp(), busy=sorted(set(busy + other_work())))
                measure(row, k, case)
                print(json.dumps(row, separators=(",", ":")), file=out, flush=True)
            print(folder.name, stamp(), i, flush=True)
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--case", nargs=4, type=int, default=[18, 2, 1000, 100])
    p.add_argument("--arms", nargs="+", choices=ARMS, default=list(ARMS))
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
