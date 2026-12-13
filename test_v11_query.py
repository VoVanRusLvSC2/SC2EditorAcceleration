"""Verify bounded groups and navigation with edits, collisions and re-entry."""

import argparse
import os
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

FIELDS = "cycle cases handles gdi user".split()


def invoke(desk, mode, n):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env.update(
        SC2_ACCEL_CATALOG="1",
        SC2_V11_TREE_FORWARD="1",
        SC2_V11_TREE_BATCH="1",
        SC2_V11_TREE_ACTIVE="1",
        SC2_V11_TREE_COUNT="1",
        SC2_V11_QUERY_ORDER=str(int(bool(mode & 2))),
        SC2_V11_TREE_READ="1",
        SC2_V11_QUERY_WIDE=str(mode & 1),
        SC2_V11_QUERY_INLINE=str(int(bool(mode & 4))),
        SC2_V11_QUERY_RESERVE=str(int(bool(mode & 8))),
        SC2_V11_QUERY_LARGE=str(int(bool(mode & 16))),
        SC2_V11_WAIT_ROWS="1",
        SC2_V11_NATIVE_PATH="1",
    )
    cmd = [str(ROOT / ".work/querytest11.exe"), desk, str(mode), str(n)]
    header, *body = run_child(cmd, env, desk, timeout_ms=180000).splitlines()
    enforce(int(header.split(",")[-1]) == mode, "Missing test identity")
    return [dict(zip(FIELDS, map(int, s.split()), strict=True)) for s in body]


def summary(data):
    n = data["rounds"]
    enforce(
        1 <= n <= 120 and len(data["tests"]) == (32 if data.get("matrix") else 4),
        "Incomplete matrix",
    )
    total = 0
    growth = []
    for group in data["tests"]:
        enforce(len(group) == n, "Repetitions")
        for i, row in enumerate(group):
            enforce(
                row["cases"] == 4 * (i + 1) and row["cycle"] == i and row["handles"] > 0,
                "Read counts",
            )
        m = max(1, n // 5)
        growth.append(
            {
                k: median(r[k] for r in group[-m:]) - median(r[k] for r in group[:m])
                for k in FIELDS[2:]
            }
        )
        total += group[-1]["cases"]
    return dict(cases=total, growth=growth)


def run(n, matrix=False):
    start = stamp()
    busy = set(other_work())
    tests = []
    with isolated() as (_, d):
        for mode in range(32 if matrix else 4):
            tests.append(invoke(d, mode, n))
            busy.update(other_work())
            print("Validated mode", mode, flush=True)
    files = [
        "test_v11_query.cpp",
        "test_v11_dispatch.cpp",
        "catalog_forward.h",
        "catalog_active.h",
        "catalog_paths.h",
        "catalog_lookup.h",
        "catalog_controls.h",
        "catalog_dispatch.h",
        "catalog_batch.h",
        ".work/querytest11.exe",
    ]
    result = dict(
        start=start,
        end=stamp(),
        rounds=n,
        matrix=matrix,
        boundaries=[32768, 65536, 32768, 65536] * (2 if matrix else 1),
        tests=tests,
        busy=sorted(busy),
        sha={Path(k).name: digest(ROOT / k) for k in files},
    )
    result["summary"] = summary(result)
    return result


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("path", type=Path)
    p.add_argument("--rounds", type=int, default=80)
    p.add_argument("--matrix", action="store_true")
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    if args.check:
        result = read(args.path)
        enforce(result["summary"] == summary(result), "Invalid results")
    else:
        result = run(args.rounds, args.matrix)
        exclusive(args.path, result)
    print(result["summary"])
