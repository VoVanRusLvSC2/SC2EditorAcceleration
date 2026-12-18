"""Native navigation in a private, isolated Win32 tree. Never launches Galaxy Editor."""

import argparse
import json
import os
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_panels import order
from bench_v11_trace import run_child
from bench_v11_volume import stats
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

ARMS = {
    "base": (),
    "wide": ("WIDE",),
    "buckets": ("WIDE", "BUCKETS"),
    "order": ("WIDE", "ORDER"),
    "reserve": ("WIDE", "RESERVE"),
    "inline": ("WIDE", "INLINE"),
    "direct": ("WIDE", "RESERVE", "INLINE"),
    "large": ("WIDE", "RESERVE", "LARGE"),
    "large-only": ("WIDE", "LARGE"),
}
DETAIL = "fill attach baseline used end slots remembered".split()


def invoke(desk, arm, case, first, cold):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env.update(
        SC2_ACCEL_CATALOG="1",
        SC2_V11_TREE_FORWARD="1",
        SC2_V11_TREE_ACTIVE="1",
        SC2_V11_NATIVE_PATH="1",
        SC2_V11_TREE_READ="1",
        SC2_V11_TREE_COUNT="1",
    )
    if first:
        env["SC2_V11_QUERY_FIRST"] = "1"
    if cold:
        env["SC2_V11_QUERY_COLD"] = "1"
    for flag in ARMS[arm]:
        env["SC2_V11_QUERY_" + flag] = "1"
    cmd = [str(ROOT / ".work/query11.exe"), desk, *map(str, case)]
    header, base, *data = run_child(cmd, env, desk, timeout_ms=120000).splitlines()
    hz = int(header.split(",")[-1])
    rows = [list(map(int, s.split())) for s in data]
    return dict(
        arm=arm, hz=hz, details=dict(zip(DETAIL, map(int, base.split()), strict=True)), rows=rows
    )


def measure(r, arm, case, first):
    ident, branches, depth, width, events, route = case
    rows = r["rows"]
    hz = r["hz"]
    dt = r["details"]
    enforce(
        r["arm"] == arm and hz > 0 and len(rows) == events and ident in {18, 28},
        "Wrong process data",
    )
    enforce(0 <= dt["slots"] <= 262144 and all(dt[k] >= 0 for k in DETAIL), "Invalid memory")
    walked = (branches + depth - 1 if depth else 0) + width
    expected = int(walked <= (32768 if arm == "base" else 65536))
    enforce(
        dt["remembered"] <= events and bool(dt["remembered"]) == bool(expected),
        "Missing recent paths",
    )
    for i, (query, choose, verify, cycles, item, ok) in enumerate(rows):
        b = 0 if route == 0 else (i if route == 1 else i % 4) % branches
        j = (i % 4 if route == 2 else i * 37 + 7) % width
        enforce(
            item == 1 + b * (width + depth) + depth + j
            and ok == expected
            and min(query, choose, verify, cycles) >= 0,
            "Unexpected query or response",
        )

    def us(t):
        return round(t * 1e6 / hz, 3)

    out = dict(
        found=sum(x[5] for x in rows),
        setupUs=us(dt["attach"]),
        fillUs=us(dt["fill"]),
        firstUs=us(rows[0][0]),
        indexSlots=dt["slots"],
        privateAdded=dt["used"] - dt["baseline"],
        privateAfter=dt["end"],
        privateDuring=dt["used"],
        opCycles=median([x[3] for x in rows[1:]]),
    )
    if expected:
        out["choiceOneUs"] = us(rows[0][1])
        out["verifyOneUs"] = us(rows[0][2])
        out["throughFirstUs"] = us(sum(rows[0][:3]) + dt["attach"])
    series = {"lookup": [us(x[0]) for x in rows[1:]]}
    if expected and not first:
        series.update(
            choice=[us(x[1]) for x in rows[1:]],
            verify=[us(x[2]) for x in rows[1:]],
            total=[us(sum(x[:3])) for x in rows[1:]],
        )
    for name, seq in series.items():
        out.update({name + k.title() + "Us": value for k, value in stats(seq).items() if k != "n"})
        out[name + "SumUs"] = round(sum(seq), 3)
    return out


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms, groups = meta["arms"], meta["groups"]
    enforce(len(rows) == groups * len(arms), "Incomplete query test")
    values = {k: [] for k in arms}
    for i, r in enumerate(rows):
        group, j = divmod(i, len(arms))
        k = order(group, arms)[j]
        enforce(r["group"] == group, "Bad rotation")
        values[k].append(measure(r, k, meta["case"], meta["firstOnly"]))
        if meta.get("cold"):
            enforce(
                r["details"]["remembered"] == int(bool(values[k][-1]["found"])),
                "Cold index not reset",
            )
    data = {
        a: {key: stats([x[key] for x in records]) for key in records[0]}
        for a, records in values.items()
    }
    pairs = {}
    for i, a in enumerate(arms):
        for b in arms[i + 1 :]:
            va, vb = values[a], values[b]
            if not va[0]["found"] or not vb[0]["found"]:
                continue
            pairs[a + "-" + b] = {}
            for key in va[0]:
                if key == "found":
                    continue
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
    ident, branches, depth, width, events, route = case
    enforce(
        1 <= args.groups <= 48
        and 2 <= len(arms) == len(set(arms))
        and ident in (18, 28)
        and 1 <= branches
        and 0 <= depth <= 47
        and (branches == 1 or depth > 0)
        and width >= 1
        and branches * (depth + width) <= 50000
        and 101 <= events <= 1000
        and 0 <= route <= 2,
        "Invalid case",
    )
    folder.mkdir(exist_ok=False, parents=True)
    sources = (
        "bench_v11_query.cpp",
        "test_v11_dispatch.cpp",
        "catalog_dispatch.h",
        "catalog_forward.h",
        "catalog_active.h",
        "catalog_controls.h",
        "catalog_paths.h",
        "catalog_lookup.h",
        "bench_v11_query.py",
        ".work/query11.exe",
    )
    exclusive(
        folder / "meta.json",
        dict(
            start=stamp(),
            groups=args.groups,
            case=case,
            arms=list(arms),
            firstOnly=args.first_only,
            cold=args.cold,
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
                row = invoke(desk, k, case, args.first_only, args.cold)
                row.update(group=i, finished=stamp(), busy=sorted(set(busy + other_work())))
                measure(row, k, case, args.first_only)
                print(json.dumps(row, separators=(",", ":")), file=out, flush=True)
            print(folder.name, stamp(), i, flush=True)
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--case", nargs=6, type=int, default=[18, 1, 0, 5000, 101, 0])
    p.add_argument("--arms", nargs="+", choices=ARMS, default=[a for a in ARMS if a != "buckets"])
    p.add_argument("--first-only", action="store_true")
    p.add_argument("--cold", action="store_true")
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
