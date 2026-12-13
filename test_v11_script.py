"""Verify hidden controls with optional limits on the initial batch of labels."""

import argparse
import os
from pathlib import Path

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

RESULTS = ([0, 2, 42], [12, 20, 12], [10, 18, 16], [6, 12, 38])


def check(data):
    ordered = [(f, k) for f in (False, True) for k in range(data.get("policies", 3))]
    enforce(
        [(x["forward"], x["policy"]) for x in data["tests"]] == ordered, "Incomplete conditions"
    )
    for x in data["tests"]:
        enforce(x["counts"] == RESULTS[x["policy"]], "Unexpected batch activation")
    return sum(sum(x["counts"]) for x in data["tests"])


def test():
    start = stamp()
    busy = set(other_work())
    rows = []
    with isolated() as (_, d):
        for forward in (False, True):
            for flag in range(len(RESULTS)):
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
                    SC2_V11_TREE_SHAPE="1",
                    SC2_V11_NATIVE_PATH="1",
                    SC2_V11_TREE_TEXT=str(flag),
                    SC2_V11_TREE_READ="1",
                    SC2_V11_TREE_COUNT="1",
                )
                cmd = [str(ROOT / ".work/script11.exe"), d, str(flag)]
                header, *body, last = run_child(cmd, env, d, timeout_ms=60000).splitlines()
                kind, *counter = last.split()
                enforce(int(header.split(",")[-1]) == flag and kind == "cases", "Unknown fixture")
                enforce(
                    body == [f"{i} {j}" for i in [18, 28] for j in range(28 if flag == 3 else 22)],
                    "Missing case",
                )
                rows.append(dict(forward=forward, policy=flag, counts=list(map(int, counter))))
                print(rows[-1], flush=True)
                busy.update(other_work())
    sources = (
        "test_v11_script.cpp",
        "test_v11_script.py",
        "test_v11_batch.cpp",
        "test_v11_dispatch.cpp",
        "catalog_dispatch.h",
        "catalog_forward.h",
        "catalog_batch.h",
        "catalog_controls.h",
        "catalog_paths.h",
        "catalog_lookup.h",
        ".work/script11.exe",
    )
    return dict(
        start=start,
        finish=stamp(),
        tests=rows,
        policies=len(RESULTS),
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
