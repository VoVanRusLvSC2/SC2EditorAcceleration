"""Verify direct and fallback control dispatch, forwarding lifetime and reparenting."""

import argparse
import os
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import run_child
from bench_visible import digest
from test_v11_batch import result as verify_batch
from test_v11_dispatch import FIELDS, summarize
from v11_series import enforce, exclusive, read, stamp


def test(desk, exe, forward, batch, args):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env.update(
        SC2_ACCEL_CATALOG="1",
        SC2_V11_TREE_FORWARD=str(int(forward)),
        SC2_V11_TREE_BATCH=str(int(batch)),
    )
    output = run_child(
        [str(ROOT / ".work" / (exe + ".exe")), desk, *map(str, args)], env, desk, timeout_ms=240000
    )
    return output.splitlines()[1:]


def execute(rounds):
    start = stamp()
    busy = set(other_work())
    rows = []
    with isolated() as (_, d):
        for forward in [False, True]:
            batch_tests = []
            for batch in [False, True]:
                lines = test(d, "batchproof", forward, batch, [int(batch)])
                enforce(lines[-1] == "cases,63", "Partial redraw run")
                batch_tests.append(dict(enabled=batch, total=63, cases=lines[:-1], dual=True))
            samples = []
            for line in test(d, "chain11", forward, True, [int(forward), rounds]):
                names = ["round", "cases", "forwarded", "handles", "gdi", "user"]
                samples.append(dict(zip(names, map(int, line.split()), strict=True)))
            base = [
                dict(zip(FIELDS, map(int, line.split(",")), strict=True))
                for line in test(d, "dispatch11", forward, False, [rounds])
            ]
            busy.update(other_work())
            rows.append(dict(forward=forward, batches=batch_tests, chain=samples, dispatch=base))
    sources = (
        "test_v11_chain.cpp",
        "test_v11_batch.cpp",
        "test_v11_dispatch.cpp",
        "catalog_forward.h",
        "catalog_dispatch.h",
        "catalog_controls.h",
        "catalog_batch.h",
        "catalog_milestones.h",
        ".work/batchproof.exe",
        ".work/chain11.exe",
        ".work/dispatch11.exe",
    )
    return dict(
        start=start,
        finish=stamp(),
        busy=sorted(busy),
        rounds=rounds,
        rows=rows,
        sha={Path(k).name: digest(ROOT / k) for k in sources},
    )


def verify(data):
    rounds = data["rounds"]
    enforce([r["forward"] for r in data["rows"]] == [False, True], "Missing mode")
    checks = 0
    results = []
    for item in data["rows"]:
        chain = item["chain"]
        enforce(len(chain) == len(item["dispatch"]) == rounds, "Truncated scenario")
        for i, r in enumerate(chain):
            enforce(
                i == r["round"]
                and r["cases"] == 64 * (i + 1)
                and r["forwarded"] == 32 * (i + 1) * int(item["forward"]),
                "Route selection",
            )
        n = max(1, rounds // 4)
        counts = {}
        for k in ("handles", "gdi", "user"):
            x = [r[k] for r in chain]
            counts[k] = dict(first=median(x[:n]), last=median(x[-n:]), peak=max(x))
        batches = verify_batch(item["batches"])
        dispatch = summarize(item["dispatch"])
        checks += batches["cases"] + dispatch["scenarios"] + chain[-1]["cases"]
        results.append(
            dict(
                forward=item["forward"],
                redraw=batches["cases"],
                dispatch=dispatch,
                chain=chain[-1]["cases"],
                direct=chain[-1]["forwarded"],
                resources=counts,
            )
        )
    return dict(cases=checks, results=results)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("path", type=Path)
    p.add_argument("--rounds", type=int, default=10)
    p.add_argument("--check", action="store_true")
    a = p.parse_args()
    if a.check:
        result = read(a.path)
        enforce(verify(result) == result["summary"], "Integrity mismatch")
    else:
        enforce(1 <= a.rounds <= 30, "Invalid repetitions")
        result = execute(a.rounds)
        result["summary"] = verify(result)
        exclusive(a.path, result)
    print(result["summary"]["cases"], "cases")
    for x in result["summary"]["results"]:
        print(x["forward"], x["resources"])
