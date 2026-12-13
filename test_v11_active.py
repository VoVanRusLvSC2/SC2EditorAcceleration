"""Long-lived navigation and cache invalidation after first use on private controls."""

import argparse
import os
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

FIELDS = "cycle complete direct external handles gdi user private".split()


def summary(data):
    n = data["rounds"]
    out = {}
    for flag in ("0", "1"):
        rows = data["tests"][flag]
        enforce(len(rows) == n and 1 <= n <= 120, "Missing cycles")
        for i, row in enumerate(rows):
            enforce(
                row["cycle"] == i
                and row["complete"] == 52 * (i + 1)
                and row["direct"] == 24 * (i + 1) * int(flag)
                and row["external"] == 22 * (i + 1)
                and min(row["handles"], row["private"]) > 0,
                "Invalid counts",
            )
        m = max(1, n // 5)
        costs = {}
        for key in ("handles", "gdi", "user", "private"):
            values = [r[key] for r in rows]
            a, b = median(values[:m]), median(values[-m:])
            costs[key] = dict(start=a, end=b, change=b - a, maximum=max(values))
        out[flag] = dict(cases=n * 52, resources=costs)
    return out


def execute(rounds, fast_read=False):
    start = stamp()
    busy = set(other_work())
    tests = {}
    with isolated() as (_, d):
        for flag in ("0", "1"):
            env = {
                k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))
            }
            env.update(
                SC2_V11_TREE_FORWARD="1",
                SC2_V11_TREE_ACTIVE=flag,
                SC2_V11_TREE_READ=str(int(fast_read)),
                SC2_V11_NATIVE_PATH="1",
                SC2_ACCEL_CATALOG="1",
                SC2_V11_TREE_BATCH="1",
            )
            cmd = [str(ROOT / ".work/active11.exe"), d, flag, str(rounds)]
            output = run_child(cmd, env, d, timeout_ms=240000).splitlines()
            enforce(int(output[0].split(",")[-1]) == rounds, "Command mismatch")
            tests[flag] = [dict(zip(FIELDS, map(int, s.split()), strict=True)) for s in output[1:]]
            busy.update(other_work())
            print("Completed", flag, rounds, flush=True)
    sources = (
        "test_v11_active.cpp",
        "test_v11_path.cpp",
        "test_v11_dispatch.cpp",
        "catalog_controls.h",
        "catalog_active.h",
        "catalog_lookup.h",
        "catalog_forward.h",
        "catalog_dispatch.h",
        ".work/active11.exe",
    )
    return dict(
        start=start,
        finish=stamp(),
        rounds=rounds,
        fastRead=fast_read,
        busy=sorted(busy),
        tests=tests,
        sha={Path(k).name: digest(ROOT / k) for k in sources},
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("path", type=Path)
    p.add_argument("--rounds", type=int, default=100)
    p.add_argument("--check", action="store_true")
    p.add_argument("--fast-read", action="store_true")
    args = p.parse_args()
    if args.check:
        data = read(args.path)
        enforce(summary(data) == data["summary"], "Summary mismatch")
    else:
        enforce(1 <= args.rounds <= 120, "Repetition count")
        data = execute(args.rounds, args.fast_read)
        data["summary"] = summary(data)
        exclusive(args.path, data)
    print(data["summary"])
