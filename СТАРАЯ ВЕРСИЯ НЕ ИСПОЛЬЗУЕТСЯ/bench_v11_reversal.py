"""Alternate ABA and BAB on independent Win32 host processes. No game or editor."""

import argparse
import json
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import invoke, metrics, percentile
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

MODES = {
    "standard": ("trace10", "stock"),
    "empty": ("trace10", "empty"),
    "v10": ("trace10", "normal"),
    "measured": ("trace11", "normal"),
    "buffer": ("trace11", "buffer"),
    "detail": ("trace11", "detail"),
    "created": ("create11", "normal"),
    "local": ("local11", "normal"),
    "local-log": ("local11", "buffer"),
    "held": ("local11", "normal"),
    "held-log": ("local11", "buffer"),
    "no-label": ("local11", "normal"),
    "no-tree": ("local11", "normal"),
    "created-empty": ("create11", "empty"),
    "created-local": ("create11", "base"),
}


SWITCHES = {
    "held": {"SC2_V11_TREE_BATCH": "1"},
    "held-log": {"SC2_V11_TREE_BATCH": "1"},
    "no-label": {"SC2_V11_LABELS": "0"},
    "no-tree": {"SC2_V11_UI": "0", "SC2_V11_TRIGGERS": "0"},
}


def analyze(path):
    meta = read(path / "meta.json")
    tests = [json.loads(line) for line in (path / "records.jsonl").read_text("utf8").splitlines()]
    result = []
    enforce(len(tests) == meta["groups"] * len(meta["flags"]), "Incomplete reversals")
    for flag in meta["flags"]:
        items = [x for x in tests if x["flag"] == flag]
        enforce([x["group"] for x in items] == list(range(meta["groups"])), "Missing trial")
        for i, row in enumerate(items):
            pattern = [meta["arms"][j ^ (i & 1)] for j in (0, 1, 0)]
            enforce(row["order"] == pattern and len(row["samples"]) == 3, "Invalid crossover")
            for name, r in zip(pattern, row["samples"]):
                if "switches" in meta:
                    enforce(meta["switches"][name] == SWITCHES.get(name, {}), "Wrong experiment")
                if name == "held-log":
                    expected = meta["rounds"] if not (flag & 30) and meta["n"] >= 64 else 0
                    counts = r["profile"]["counts"]
                    enforce(
                        counts.get("batch-start", 0) == counts.get("batch-end", 0) == expected,
                        "Incorrect redraw lifetime",
                    )
                enforce(
                    r["mode"] == MODES[name][1]
                    and r["n"] == meta["n"]
                    and r["flags"] == flag
                    and len(r["rows"]) == meta["rounds"],
                    "Invalid arm",
                )
        for key in metrics(items[0]["samples"][0]):
            for first in (True, False):
                if not first and meta["rounds"] == 1:
                    continue
                groups = []
                raw = {k: [] for k in meta["arms"]}
                for i, row in enumerate(items):
                    seq = []
                    for label, r in zip(row["order"], row["samples"]):
                        x = metrics(r)[key]
                        values = x[:1] if first else x[1:]
                        seq.append(median(values))
                        raw[label].extend(values)
                    groups.append(seq)
                a, b = [], []
                signs = []
                for i, (left, middle, right) in enumerate(groups):
                    edge = (left + right) / 2
                    if i & 1:
                        a.append(middle)
                        b.append(edge)
                        signs.append(
                            int(left > middle and right > middle)
                            - int(left < middle and right < middle)
                        )
                    else:
                        a.append(edge)
                        b.append(middle)
                        signs.append(
                            int(middle > left and middle > right)
                            - int(middle < left and middle < right)
                        )
                paired = [y - x for x, y in zip(a, b)]
                result.append(
                    dict(
                        flag=flag,
                        key=key,
                        first=first,
                        groups=len(items),
                        concurrent=sum(bool(row["busy"]) for row in items),
                        a=median(a),
                        b=median(b),
                        change=median(paired),
                        slower=sum(x > 0 for x in paired),
                        faster=sum(x < 0 for x in paired),
                        consistent_slower=signs.count(1),
                        consistent_faster=signs.count(-1),
                        p95={k: percentile(v) for k, v in raw.items()},
                        max={k: max(v) for k, v in raw.items()},
                        trials=groups,
                    )
                )
    return result


def run(args):
    folder = args.folder
    if args.check:
        enforce(analyze(folder) == read(folder / "summary.json"), "Statistics mismatch")
        print("Verified", folder.name)
        return
    folder.mkdir(parents=True, exist_ok=False)
    enforce(
        1 <= args.groups <= 100
        and 1 <= args.rounds <= 100
        and 1 <= args.n <= 50000
        and len(set(args.flags)) == len(args.flags)
        and all(0 <= f <= 31 for f in args.flags)
        and args.arms[0] != args.arms[1],
        "Invalid parameters",
    )
    sources = (
        "bench_v11_trace_control.cpp",
        "bench_v11_trace.cpp",
        "bench_v11_trace.py",
        "bench_v11_reversal.py",
    )
    hashes = {k: digest(ROOT / k) for k in sources}
    for arm in args.arms:
        name = MODES[arm][0] + ".exe"
        hashes[name] = digest(ROOT / ".work" / name)
    meta = dict(
        start=stamp(),
        n=args.n,
        flags=args.flags,
        groups=args.groups,
        rounds=args.rounds,
        arms=args.arms,
        hashes=hashes,
        switches={arm: SWITCHES.get(arm, {}) for arm in args.arms},
    )
    exclusive(folder / "meta.json", meta)
    with (
        isolated() as (desk, name),
        (folder / "records.jsonl").open("x", encoding="utf8", newline="\n") as out,
    ):
        for i in range(args.groups):
            rotation = i % len(args.flags)
            for flag in args.flags[rotation:] + args.flags[:rotation]:
                pattern = [args.arms[j ^ (i & 1)] for j in (0, 1, 0)]
                samples = []
                busy = set(other_work())
                for label in pattern:
                    stem, mode = MODES[label]
                    samples.append(
                        invoke(
                            name,
                            mode,
                            args.n,
                            flag,
                            args.rounds,
                            stem,
                            switches=SWITCHES.get(label),
                        )
                    )
                    busy.update(other_work())
                print(
                    json.dumps(
                        dict(group=i, flag=flag, order=pattern, samples=samples, busy=sorted(busy)),
                        separators=(",", ":"),
                    ),
                    file=out,
                    flush=True,
                )
            print(stamp(), i + 1, flush=True)
    exclusive(folder / "summary.json", analyze(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--check", action="store_true")
    p.add_argument("--arms", nargs=2, choices=list(MODES), default=["standard", "v10"])
    p.add_argument("--n", type=int, default=1000)
    p.add_argument("--flags", type=int, nargs="+", default=[0, 1, 2, 4, 8, 18])
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--rounds", type=int, default=4)
    run(p.parse_args())
