"""Prove insert totals, nested work, bounded samples, empty and subsequent queries."""

import argparse
import os
from pathlib import Path

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import run_child
from bench_visible import digest
from v11_profile import Page
from v11_series import enforce, exclusive, read, stamp


def test(desk, wait, details):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    with Page() as p:
        env.update(
            SC2_ACCEL_CATALOG="1",
            SC2_V11_TREE_BATCH="1",
            SC2_V11_WAIT_ROWS=str(int(wait)),
            SC2_V11_PROFILE=p.name,
            SC2_V11_PROFILE_DETAIL=str(int(details)),
        )
        pid, tid, start = map(
            int,
            run_child(
                [str(ROOT / ".work/milestones11.exe"), desk, str(int(wait))],
                env,
                desk,
                timeout_ms=30000,
            )
            .strip()
            .split(","),
        )
        x = p.snapshot(pid, tid, start * 10**9 // p.header(pid, tid)[2])
    return dict(wait=wait, details=details, profile=x)


def summary(rows):
    enforce(
        [(r["wait"], r["details"]) for r in rows]
        == [(False, False), (True, False), (True, True), (False, True)],
        "Missing arm",
    )
    totals = []
    for r in rows:
        x = r["profile"]
        n = 10 if r["wait"] else 6
        batches = 6 if r["wait"] else 4
        c = x["counts"]
        enforce(
            c["local-tree"] == c["path-hit"] == 12
            and c["attached-ui"] == c["attached-triggers"] == 6
            and c.get("count-empty", 0) == (6 if r["wait"] else 0),
            "Failed queries",
        )
        enforce(
            c["batch-start"] == c["batch-end"] == batches
            and c["fill-total"] == c["fill-last"] == n
            and c["fill-step"] == 2 * n
            and not x["dropped"]
            and bool(x["calls"]) == r["details"],
            "Malformed samples",
        )

        def subset(tag):
            return [e for e in x["events"] if e["tag"] == tag]

        a, b = subset("fill-total"), subset("fill-last")
        enforce(sum(t["detail"] for t in a) == 2, "Nested calls lost")
        steps = subset("fill-step")
        for i, (t, last) in enumerate(zip(a, b, strict=True)):
            first, mid = steps[i * 2 : i * 2 + 2]
            enforce(
                first["count"] == 1 and mid["count"] == 64 and last["count"] == t["count"] == 128,
                "Wrong counts",
            )
            enforce(
                0 < first["elapsed_ns"] <= mid["elapsed_ns"] <= t["elapsed_ns"]
                and 0 < last["elapsed_ns"] <= t["elapsed_ns"]
                and first["at_ns"] < mid["at_ns"] <= t["at_ns"] <= last["at_ns"],
                "Clocks",
            )
            enforce(
                first["instance"] == mid["instance"] == t["instance"] == last["instance"],
                "Mixed instances",
            )
        totals.extend(a)
    return dict(
        cases=48,
        queries=48,
        nested=8,
        measured=len(totals),
        completed=sum(t["count"] for t in totals),
    )


def run(args):
    if args.check:
        result = read(args.path)
        enforce(summary(result["rows"]) == result["result"], "Unexpected report")
    else:
        first = stamp()
        busy = other_work()
        with isolated() as (_, d):
            rows = [
                test(d, a, b)
                for a, b in [(False, False), (True, False), (True, True), (False, True)]
            ]
        paths = (
            "test_v11_milestones.cpp",
            "test_v11_dispatch.cpp",
            "catalog_milestones.h",
            "catalog_dispatch.h",
            "catalog_batch.h",
            ".work/milestones11.exe",
        )
        result = dict(
            start=first,
            end=stamp(),
            busy=sorted(set(busy + other_work())),
            rows=rows,
            result=summary(rows),
            sha={Path(f).name: digest(ROOT / f) for f in paths},
        )
        exclusive(args.path, result)
    print(result["result"])


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("path", type=Path)
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
