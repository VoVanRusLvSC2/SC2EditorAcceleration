"""Verify the timing and cancellation of redraw across mixtures of root and child nodes."""

import argparse
import os
from pathlib import Path

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

LIMITS = {"1": 40, "2": 32, "3": 52}


def check(data):
    rows = data["tests"]
    limits = {**LIMITS, "4": 40} if data.get("schema") == 2 else LIMITS
    enforce(
        [
            (r["forward"], r.get("policy", k), r["gap"])
            for r, k in zip(rows, list(limits) * 2, strict=True)
        ]
        == [(f, k, g) for f in [False, True] for k, g in limits.items()],
        "Policy coverage",
    )
    enforce(
        all(
            r["checks"] == 44 and r["began"] == (24 if r.get("policy") == "4" else 28) for r in rows
        ),
        "Missing case",
    )
    return sum(r["checks"] for r in rows)


def test():
    start = stamp()
    busy = set(other_work())
    rows = []
    with isolated() as (_, d):
        for forward in (False, True):
            for flag, gap in {**LIMITS, "4": 40}.items():
                env = {
                    k: v
                    for k, v in os.environ.items()
                    if not k.startswith(("SC2_", "DXVK_", "VK_"))
                }
                env.update(
                    SC2_V11_TREE_FORWARD=str(int(forward)),
                    SC2_V11_TREE_ACTIVE="1",
                    SC2_ACCEL_CATALOG="1",
                    SC2_V11_TREE_BATCH="1",
                    SC2_V11_TREE_SHAPE=flag,
                )
                cmd = [str(ROOT / ".work/shapetest11.exe"), d, str(gap)]
                header, last = run_child(cmd, env, d, timeout_ms=60000).splitlines()
                kind, checks, began = last.split()
                enforce(int(header.split(",")[-1]) == gap and kind == "cases", "Unknown fixture")
                rows.append(
                    dict(
                        forward=forward, policy=flag, gap=gap, checks=int(checks), began=int(began)
                    )
                )
                busy.update(other_work())
    sources = (
        "test_v11_shape.cpp",
        "test_v11_batch.cpp",
        "test_v11_dispatch.cpp",
        "catalog_dispatch.h",
        "catalog_batch.h",
        "catalog_forward.h",
        ".work/shapetest11.exe",
    )
    return dict(
        schema=2,
        start=start,
        finish=stamp(),
        tests=rows,
        busy=sorted(busy),
        sha={Path(k).name: digest(ROOT / k) for k in sources},
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("path", type=Path)
    p.add_argument("--check", action="store_true")
    args = p.parse_args()
    if args.check:
        data = read(args.path)
        enforce(data["total"] == check(data), "Invalid totals")
    else:
        data = test()
        data["total"] = check(data)
        exclusive(args.path, data)
    print("Validated", data["total"], "cases")
