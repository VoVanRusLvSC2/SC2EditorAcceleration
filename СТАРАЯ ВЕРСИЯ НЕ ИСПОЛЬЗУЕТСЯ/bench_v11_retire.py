"""Separate first selection, control teardown, and notification order on owned test trees."""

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

ARMS = {"stock": (0, 0), "current": (1, 0), "destroy": (1, 1), "before": (1, 2)}
POINTS = "start begin filled resumed shown ready close prepared beginDestroy endDestroy beginNC endNC done".split()
DETAIL = "cycles selected deleted signature redraw private peak handles gdi user".split()


def invoke(desk, arm, case):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env.update(
        SC2_ACCEL_CATALOG="1",
        SC2_V11_TREE_FORWARD="1",
        SC2_V11_TREE_ACTIVE="1",
        SC2_V11_NATIVE_PATH="1",
        SC2_V11_TREE_READ="1",
        SC2_V11_TREE_COUNT="1",
    )
    cmd = [str(ROOT / ".work/retire11.exe"), desk, *map(str, case + list(ARMS[arm]))]
    header, base = run_child(cmd, env, desk, timeout_ms=120000).splitlines()
    hz = int(header.split(",")[-1])
    return dict(arm=arm, hz=hz, **dict(zip(POINTS + DETAIL, map(int, base.split()), strict=True)))


def measure(r, arm, case):
    ident, n, width = case
    enforce(r["arm"] == arm and r["hz"] > 0 and ident in {18, 28}, "Wrong process data")
    enforce(r["deleted"] == n and r["selected"] == (2 if width > 1 else 1), "Changed results")
    enforce(r["redraw"] == int(ARMS[arm][1] != 0), "Unexpected redraw request")
    ticks = [r[k] for k in POINTS]
    enforce(ticks[0] > 0 and ticks == sorted(ticks), "Invalid chronology")
    out = {k: r[k] for k in ("cycles", "private", "peak", "handles", "gdi", "user")}
    for label, a, b in [
        ("insert", 1, 2),
        ("reflow", 2, 3),
        ("reveal", 3, 4),
        ("first", 4, 5),
        ("throughFirst", 0, 5),
        ("before", 6, 7),
        ("destroy", 8, 9),
        ("nc", 10, 11),
        ("close", 6, 12),
        ("total", 0, 12),
    ]:
        out[label + "Us"] = round((ticks[b] - ticks[a]) * 1e6 / r["hz"], 3)
    return out


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms, groups = meta["arms"], meta["groups"]
    enforce(len(rows) == groups * len(arms), "Incomplete teardown test")
    values = {k: [] for k in arms}
    for i, r in enumerate(rows):
        group, j = divmod(i, len(arms))
        k = order(group, arms)[j]
        enforce(
            r["group"] == group and r["signature"] == rows[0]["signature"],
            "Rotation or notification mismatch",
        )
        values[k].append(measure(r, k, meta["case"]))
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
    return dict(busy=sum(bool(r["busy"]) for r in rows), stats=data, pairs=pairs)


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Invalid summary")
        print("Verified", folder.name)
        return
    arms, case = args.arms, args.case
    ident, n, width = case
    enforce(
        1 <= args.groups <= 48
        and 2 <= len(arms) == len(set(arms))
        and ident in (18, 28)
        and 1 <= n <= 50000
        and width > 0
        and n % width == 0,
        "Invalid case",
    )
    folder.mkdir(exist_ok=False, parents=True)
    sources = (
        "bench_v11_retire.cpp",
        "bench_v11_path_host.cpp",
        "catalog_dispatch.h",
        "catalog_forward.h",
        "catalog_active.h",
        "catalog_controls.h",
        "bench_v11_retire.py",
        ".work/retire11.exe",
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
    p.add_argument("--case", nargs=3, type=int, default=[18, 5000, 1])
    p.add_argument("--arms", nargs="+", choices=ARMS, default=list(ARMS))
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
