"""Independent ABA/BAB trials of whole module transitions on the private fixture."""

import argparse
import json
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_panels import order
from bench_v11_trace import percentile
from bench_v11_transitions import ARMS, FLAGS, SCENARIOS, calculate, check, launch
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp


def shape(group, arms, scenarios):
    cases = [SCENARIOS.index(k) for k in order(group, scenarios)]
    labels = [arms[i ^ (group & 1)] for i in [0, 1, 0]]
    return labels, cases


def compare(rows):
    a = []
    b = []
    left = []
    right = []
    strict = []
    for group, (x, y, z) in enumerate(rows):
        if group & 1:
            a.append(y)
            b.append((x + z) / 2)
            left.append(y)
            right.extend((x, z))
            strict.append(int(min(x, z) > y) - int(max(x, z) < y))
        else:
            a.append((x + z) / 2)
            b.append(y)
            left.extend((x, z))
            right.append(y)
            strict.append(int(max(x, z) < y) - int(min(x, z) > y))
    diff = [y - x for x, y in zip(a, b, strict=True)]

    def stats(x):
        return dict(n=len(x), median=median(x), p95=percentile(x), maximum=max(x))

    return dict(
        n=len(rows),
        first=stats(left),
        second=stats(right),
        change=median(diff),
        improvement=sum(x < 0 for x in diff),
        regression=sum(x > 0 for x in diff),
        bothFaster=strict.count(-1),
        bothSlower=strict.count(1),
    )


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    names = meta["scenarios"]
    enforce(
        len(rows) == meta["groups"] and meta["flags"] == [FLAGS.get(k, {}) for k in meta["arms"]],
        "Incomplete cycle",
    )
    measures = {name: [] for name in names}
    for group, r in enumerate(rows):
        labels, cases = shape(group, meta["arms"], names)
        enforce(r["group"] == group and [x["arm"] for x in r["runs"]] == labels, "Cycle order")
        for run in r["runs"]:
            check(run, cases, meta["n"])
            enforce(run["anchor"], "Missing main window")
        for j, c in enumerate(cases):
            measures[SCENARIOS[c]].append(
                [calculate(run["rows"][j], run["hz"]) for run in r["runs"]]
            )
    stats = {
        name: {key: compare([[x[key] for x in group] for group in data]) for key in data[0][0]}
        for name, data in measures.items()
    }
    return dict(busy=sum(bool(r["busy"]) for r in rows), stats=stats)


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Summary mismatch")
        print("Verified", folder.name)
        return
    arms, names = args.arms, args.scenarios
    enforce(
        1 <= args.groups <= 48
        and 25 <= args.n <= 50000
        and arms[0] != arms[1]
        and len(set(names)) == len(names),
        "Arguments",
    )
    folder.mkdir(exist_ok=False, parents=True)
    sources = (
        "bench_v11_transitions.cpp",
        "bench_v11_path_host.cpp",
        "bench_v11_cross.py",
        "bench_v11_transitions.py",
        "catalog_dispatch.h",
        "catalog_forward.h",
        "catalog_milestones.h",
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
            arms=arms,
            scenarios=names,
            flags=[FLAGS.get(k, {}) for k in arms],
            sha={Path(k).name: digest(ROOT / k) for k in sources},
        ),
    )
    with (
        isolated() as (_, desk),
        (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out,
    ):
        for i in range(args.groups):
            labels, cases = shape(i, arms, names)
            busy = set(other_work())
            runs = []
            for arm in labels:
                row = launch(desk, arm, args.n, cases)
                check(row, cases, args.n)
                runs.append(row)
                busy.update(other_work())
            print(
                json.dumps(
                    dict(group=i, runs=runs, busy=sorted(busy), end=stamp()), separators=(",", ":")
                ),
                file=out,
                flush=True,
            )
            print(stamp(), i, sorted(busy), flush=True)
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--n", type=int, default=5000)
    p.add_argument("--arms", nargs=2, choices=ARMS, default=["held", "held-wait"])
    p.add_argument(
        "--scenarios",
        nargs="+",
        choices=SCENARIOS,
        default=["text", "early", "earlyAgain", "triggersAgain"],
    )
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
