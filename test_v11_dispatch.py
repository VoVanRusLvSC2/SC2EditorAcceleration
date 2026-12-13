"""Verify isolated local dispatch and resource lifetimes on Windows; no editor or game."""

import argparse
import os
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import percentile, run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

FIELDS = (
    "round",
    "tests",
    "created",
    "handles",
    "gdi",
    "user",
    "private",
    "peak",
    "ticks",
    "hz",
    "cycles",
)


def summarize(rows):
    enforce(1 <= len(rows) <= 150, "No valid test cycles")
    for i, r in enumerate(rows):
        enforce(
            r["round"] == i
            and r["tests"] == (i + 1) * 27
            and r["created"] >= (i + 1) * 170
            and min(r["private"], r["ticks"], r["hz"], r["cycles"]) > 0,
            "Invalid cycle",
        )
    n = min(20, max(1, len(rows) // 4))
    ms = [1000 * r["ticks"] / r["hz"] for r in rows]
    result = dict(
        rounds=len(rows),
        scenarios=rows[-1]["tests"],
        median_ms=median(ms),
        p95_ms=percentile(ms),
        max_ms=max(ms),
        created=rows[-1]["created"],
    )
    for key in ("handles", "gdi", "user", "private", "peak"):
        data = [r[key] for r in rows]
        result[key] = dict(
            min=min(data),
            max=max(data),
            start=median(data[:n]),
            end=median(data[-n:]),
            growth=median(data[-n:]) - median(data[:n]),
        )
    return result


def execute(rounds):
    start = stamp()
    busy = other_work()
    exe = ROOT / ".work/dispatch11.exe"
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env["SC2_ACCEL_CATALOG"] = "1"
    with isolated() as (desk, name):
        text = run_child([str(exe), name, str(rounds)], env, name, timeout_ms=260000)
    first, *values = [line for line in text.splitlines() if line.strip()]
    enforce(int(first.split(",")[-1]) == rounds == len(values), "Lost test cycles")
    rows = [dict(zip(FIELDS, map(int, s.split(",")), strict=True)) for s in values]
    files = (
        "test_v11_dispatch.cpp",
        "catalog_dispatch.h",
        "catalog_controls.h",
        "catalog_observation.h",
    )
    return dict(
        start=start,
        finish=stamp(),
        busy=sorted(set(busy + other_work())),
        sha=digest(exe),
        sources={k: digest(ROOT / k) for k in files},
        rows=rows,
        summary=summarize(rows),
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--rounds", type=int, default=1)
    p.add_argument("--save", type=Path)
    p.add_argument("--check", type=Path)
    args = p.parse_args()
    if args.check:
        result = read(args.check)
        enforce(summarize(result["rows"]) == result["summary"], "Different summary")
    else:
        result = execute(args.rounds)
        if args.save:
            exclusive(args.save, result)
    print(result["summary"])
