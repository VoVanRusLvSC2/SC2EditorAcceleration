"""Timing from Text or direct activation to a confirmed selection in a fresh UI tree."""

import argparse
import json
import os
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_panels import order
from bench_v11_trace import percentile, run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

SCENARIOS = """text direct late concurrent edit return early lateCount messages
visible owned triggers triggersEdit inactive secondary lateEarly sequential triggersText short triggersEarly earlyAgain triggersAgain""".split()
ARMS = (
    "stock",
    "v9",
    "v10",
    "local",
    "held",
    "no-label",
    "no-nav",
    "no-tree",
    "wait",
    "held-wait",
    "fast",
    "fast-batch",
)
KEYS = """scenario text active hold before after probes start deliver create insert fill show
returned confirmed choice end cycles prepare present focus expand select fillCycles showCycles private peak handles gdi user""".split()
STEPS = "prepare start deliver create insert fill present focus show returned confirmed expand select choice end".split()
METRICS = dict(
    pre="prepare start",
    delivery="start deliver",
    creation="deliver create",
    first="create insert",
    filling="insert fill",
    present="fill present",
    focus="present focus",
    paint="focus show",
    observer="show returned",
    response="start confirmed",
    expand="confirmed expand",
    select="expand select",
    use="confirmed choice",
    useful="start choice",
    cleanup="choice end",
    total="start end",
)
FLAGS = {
    "no-label": {"LABELS": "0"},
    "no-nav": {"NAVIGATION": "0"},
    "no-tree": {"UI": "0", "TRIGGERS": "0"},
    "held": {"TREE_BATCH": "1"},
    "wait": {"WAIT_ROWS": "1"},
    "fast": {"WAIT_ROWS": "1", "TREE_FORWARD": "1", "REQUIRE_FORWARD": "1"},
    "fast-batch": {
        "WAIT_ROWS": "1",
        "TREE_FORWARD": "1",
        "REQUIRE_FORWARD": "1",
        "TREE_BATCH": "1",
    },
    "held-wait": {"WAIT_ROWS": "1", "TREE_BATCH": "1"},
}


def launch(desk, arm, n, indices, anchor=True):
    ver = {"stock": 10, "v9": 9, "v10": 10}.get(arm, 11)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env["SC2_ACCEL_CATALOG"] = "1"
    for flag, val in FLAGS.get(arm, {}).items():
        env["SC2_V11_" + flag] = val
    args = [
        str(ROOT / f".work/transitions{ver}.exe"),
        desk,
        str(n),
        str(int(arm != "stock") + 2 * int(anchor)),
        *map(str, indices),
    ]
    lines = run_child(args, env, desk, timeout_ms=150000).splitlines()
    _, _, hz = map(int, lines[0].split(","))
    rows = [dict(zip(KEYS, map(int, s.split()), strict=True)) for s in lines[2:]]
    flag, cost = map(int, lines[1].split())
    enforce(flag == int(anchor), "Base window mismatch")
    return dict(arm=arm, hz=hz, rows=rows, anchor=bool(flag), init=cost)


def check(row, indices, n):
    previous = 0
    arm = row["arm"]
    enforce(row["hz"] > 0 and arm in ARMS, "Missing run")
    for item, index in zip(row["rows"], indices, strict=True):
        name = SCENARIOS[index]
        enforce(index == item["scenario"] and previous < item["prepare"], "Order")
        previous = item["end"]
        ticks = [item[k] for k in STEPS]
        enforce(
            ticks == sorted(ticks)
            and item["fillCycles"] > 0
            and item["showCycles"] > 0
            and item["cycles"] >= item["fillCycles"] + item["showCycles"]
            and item["private"] > 0,
            "Invalid clock",
        )
        enforce(
            item["text"] == int(name not in {"direct", "triggers"})
            and item["active"] == {"inactive": 2, "messages": 3}.get(name, 1),
            "Wrong foreground owner",
        )
        early = name in {"early", "triggersEarly"}
        both = name in {"earlyAgain", "triggersAgain"}
        wait = arm in {"wait", "held-wait", "fast", "fast-batch"}
        enforce(
            item["probes"] == (2 if both else int(early or name in {"lateCount", "lateEarly"})),
            "Extra query",
        )
        if arm not in {"v9", "v10"}:
            attach = arm in {
                "local",
                "held",
                "wait",
                "held-wait",
                "no-label",
                "fast",
                "fast-batch",
            } and (both or name == "lateCount" or (early and not wait))
            enforce(item["before"] == item["after"] == int(attach), f"{name} {arm} navigation")
        if (
            arm not in {"held", "held-wait", "fast-batch"}
            or n < 64
            or ((early or both) and not wait)
            or name in {"edit", "triggersEdit", "lateEarly", "short", "late", "owned", "visible"}
        ):
            enforce(not item["hold"], f"{name} {arm} redraw")
        else:
            enforce(item["hold"] == 1, f"{name} skipped hold")


def calculate(r, hz):
    result = {k: (r[b] - r[a]) * 1000 / hz for k, s in METRICS.items() for a, b in [s.split()]}
    result.update(
        {
            k: r[k]
            for k in "cycles fillCycles showCycles private peak handles gdi user hold before after".split()
        }
    )
    return result


def compare(values, arms):
    def stats(x):
        return dict(n=len(x), median=median(x), p95=percentile(x), max=max(x))

    by = {
        arm: {k: stats([x[k] for x in entries]) for k in entries[0]}
        for arm, entries in values.items()
    }
    paired = {}
    for i, a in enumerate(arms):
        for b in arms[i + 1 :]:
            changes = {}
            for key in (
                "useful",
                "filling",
                "focus",
                "response",
                "use",
                "total",
                "cycles",
                "fillCycles",
                "private",
                "peak",
            ):
                diff = [r[key] - l[key] for l, r in zip(values[a], values[b], strict=True)]
                changes[key] = dict(
                    change=median(diff),
                    wins=sum(d < 0 for d in diff),
                    losses=sum(d > 0 for d in diff),
                )
            paired[a + "-" + b] = changes
    return dict(stats=by, pairs=paired)


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms, scenarios = meta["arms"], meta["scenarios"]
    enforce(len(rows) == meta["groups"] * len(arms), "Incomplete transitions")
    runs = {name: {k: [] for k in arms} for name in scenarios}
    slow = []
    for i, r in enumerate(rows):
        group, j = divmod(i, len(arms))
        arm = order(group, arms)[j]
        enforce(
            r["arm"] == arm and r["group"] == group and r["anchor"] == meta["anchor"],
            "Unexpected order",
        )
        check(r, [SCENARIOS.index(k) for k in order(group, scenarios)], meta["n"])
        for e in r["rows"]:
            name = SCENARIOS[e["scenario"]]
            t = calculate(e, r["hz"])
            runs[name][arm].append(t)
            for k in "pre delivery creation first filling present focus paint observer expand select cleanup".split():
                if t[k] >= 250:
                    slow.append([group, arm, name, k, t[k]])
    return dict(
        busy=sum(bool(r["busy"]) for r in rows),
        slow=slow,
        results={name: compare(runs[name], arms) for name in scenarios},
    )


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Invalid transitions summary")
        print("Verified", folder.name)
        return
    arms, scenarios = args.arms, args.scenarios
    enforce(
        1 <= args.groups <= 48
        and 25 <= args.n <= 50000
        and len(set(arms)) == len(arms) >= 2
        and len(set(scenarios)) == len(scenarios),
        "Invalid conditions",
    )
    folder.mkdir(exist_ok=False, parents=True)
    sources = (
        "bench_v11_transitions.cpp",
        "bench_v11_transitions_local.cpp",
        "bench_v11_transitions_nine.cpp",
        "bench_v11_path_host.cpp",
        "bench_v11_transitions.py",
        "bench_v11_panels.py",
        "catalog_dispatch.h",
        "catalog_batch.h",
        "catalog_controls.h",
        ".work/transitions9.exe",
        ".work/transitions10.exe",
        ".work/transitions11.exe",
    )
    exclusive(
        folder / "meta.json",
        dict(
            start=stamp(),
            groups=args.groups,
            n=args.n,
            arms=list(arms),
            scenarios=scenarios,
            anchor=not args.no_anchor,
            sha={Path(k).name: digest(ROOT / k) for k in sources},
        ),
    )
    with (
        isolated() as (_, desk),
        (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out,
    ):
        for i in range(args.groups):
            indices = [SCENARIOS.index(name) for name in order(i, scenarios)]
            for arm in order(i, arms):
                busy = other_work()
                row = launch(desk, arm, args.n, indices, not args.no_anchor)
                row.update(group=i, end=stamp(), busy=sorted(set(busy + other_work())))
                print(json.dumps(row, separators=(",", ":")), file=out, flush=True)
                check(row, indices, args.n)
                print(stamp(), i, arm, row["busy"], flush=True)
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--no-anchor", action="store_true")
    p.add_argument("--n", type=int, default=1000)
    p.add_argument("--arms", nargs="+", choices=ARMS, default=ARMS[:5])
    p.add_argument("--scenarios", nargs="+", choices=SCENARIOS, default=SCENARIOS)
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
