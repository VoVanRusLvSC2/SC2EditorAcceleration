"""Insertion, first expansion and navigation policies on owned UI and Triggers controls."""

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

ARMS = {
    "stock": ("branches", 0),
    "late": ("branches", 1),
    "batch": ("branches", 1),
    "sort": ("branches", 1),
    "early": ("branches", 2),
    "defer": ("hidden", 2),
    "reserve": ("hidden", 3),
    "capture": ("cached", 2),
    "blocks": ("blocks", 2),
    "blocks-reserve": ("blocks", 3),
}
POINTS = "start created begin filled sortStart arranged shown revealed used attach queryStart resolved second close end".split()
DETAIL = "before memAfterFill activeMemory usedMemory after cpu1 cpu2 held captured rest afterOpen notices expanded removed".split()


def invoke(desk, arm, case):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env.update(
        SC2_ACCEL_CATALOG="1",
        SC2_V11_TREE_FORWARD="1",
        SC2_V11_TREE_ACTIVE="1",
        SC2_V11_NATIVE_PATH="1",
        SC2_V11_TREE_READ="1",
        SC2_V11_TREE_COUNT="1",
        SC2_V11_WAIT_ROWS="0",
        SC2_ACCEL_DEFER_MODULES="1",
        SC2_V11_TREE_BATCH="1" if arm in {"batch", "sort"} else "0",
        SC2_V11_TREE_SHAPE="1",
        SC2_V11_TREE_SORT="1" if arm == "sort" else "0",
    )
    binary, mode = ARMS[arm]
    cmd = [str(ROOT / f".work/{binary}11.exe"), desk, str(case[0]), str(mode), *map(str, case[1:])]
    header, base, detail, *count, times = run_child(cmd, env, desk, timeout_ms=120000).splitlines()
    hz = int(header.split(",")[-1])
    return dict(
        arm=arm,
        hz=hz,
        **dict(zip(POINTS, map(int, base.split()), strict=True)),
        **dict(zip(DETAIL, map(int, detail.split()), strict=True)),
        sortedGroups=[int(x) for line in count for x in line.split()],
        times=list(map(int, times.split())),
    )


def measure(r, arm, case):
    ident, sections, width, action = case
    n = sections * width
    enforce(r["arm"] == arm and r["hz"] > 0 and ident in {18, 28}, "Wrong process data")
    enforce(r["removed"] == n and r["notices"] >= 2 and r["expanded"] >= 2, "Changed results")
    enforce(
        len(r["times"]) == 100
        and min(r["times"]) >= 0
        and bool(max(r["times"])) == (arm != "stock"),
        "Query count",
    )
    hidden = ARMS[arm][0] in ("hidden", "blocks")
    held = n - sections if hidden and action != 3 else 0
    enforce(
        r["held"] == held and r["captured"] == (n if arm == "capture" else 0),
        "Policy not activated",
    )
    enforce(
        r["rest"] == (0 if action == 1 else held)
        and r["afterOpen"]
        == ((sections - 1) * (width - 1) if hidden and action not in (1, 3) else 0),
        "Unexpected reveal",
    )
    ticks = [r[k] for k in POINTS]
    enforce(ticks[0] > 0 and ticks == sorted(ticks), "Invalid chronology")
    out = {k: r[k] for k in DETAIL}
    if action == 3:
        # Count complete branches sorted after the first eligible insert.
        threshold = max(64, width * 2 + 1)
        available = max(0, sections - (threshold - 1) // width) if width <= 40 else 0
        kept = available if arm == "sort" else 0
        before = 1 if arm == "batch" and available else kept
        enforce(
            r["sortedGroups"] == [sections, before, kept],
            "Unexpected sort scope " + str(r["sortedGroups"]),
        )
        out.update(heldSorts=before, continuedSorts=kept)
    out["growth"] = r["activeMemory"] - r["before"]
    out["retained"] = r["after"] - r["before"]
    for label, a, b in [
        ("open", 0, 1),
        ("early", 1, 2),
        ("fill", 2, 3),
        ("arrange", 4, 5),
        ("show", 5, 6),
        ("expand", 6, 7),
        ("first", 7, 8),
        ("untilUse", 0, 8),
        ("attach", 9, 10),
        ("lookup", 10, 11),
        ("second", 11, 12),
        ("untilSecond", 0, 12),
        ("close", 13, 14),
    ]:
        if arm == "stock" and label in {"attach", "lookup", "untilSecond"}:
            continue
        out[label + "Us"] = round((ticks[b] - ticks[a]) * 1e6 / r["hz"], 3)
    if arm != "stock":
        samples = [round(x * 1e6 / r["hz"], 3) for x in r["times"]]
        out.update(
            {
                "repeated" + k.title() + "Us": value
                for k, value in stats(samples).items()
                if k != "n"
            }
        )
    return out


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms, groups = meta["arms"], meta["groups"]
    enforce(len(rows) == groups * len(arms), "Incomplete branch test")
    values = {k: [] for k in arms}
    for i, r in enumerate(rows):
        group, j = divmod(i, len(arms))
        k = order(group, arms)[j]
        enforce(
            r["group"] == group
            and all(r[k] == rows[0][k] for k in ("notices", "expanded", "removed")),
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
                if key not in vb[0]:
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
    ident, sections, width, action = case
    enforce(
        1 <= args.groups <= 48
        and 2 <= len(arms) == len(set(arms))
        and ident in (18, 28)
        and 2 <= sections <= 4000
        and 3 <= width <= 4096
        and 0 <= action <= 3
        and sections * width <= 50000,
        "Invalid case",
    )
    folder.mkdir(exist_ok=False, parents=True)
    sources = (
        "bench_v11_branches.cpp",
        "test_v11_dispatch.cpp",
        "catalog_dispatch.h",
        "catalog_forward.h",
        "catalog_active.h",
        "catalog_batch.h",
        "catalog_controls.h",
        "bench_v11_branches.py",
        "compile-branches-v11.cmd",
        "catalog_paths.h",
        "catalog_lookup.h",
        *(f".work/{k}11.exe" for k in sorted({ARMS[arm][0] for arm in arms})),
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
    p.add_argument("--case", nargs=4, type=int, default=[18, 200, 25, 0])
    p.add_argument("--arms", nargs="+", choices=ARMS, default=list(ARMS))
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
