"""Verify isolated redraw lifetime cases, with no editor or game control."""

import argparse
import os
import unittest
from pathlib import Path

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

CASES = (
    "show",
    "loading",
    "wrong-title",
    "hidden-child",
    "editable",
    "visible-host",
    "host-held",
    "host-released",
    "return-to-loop",
    "cancel",
    "rename",
    "take-ownership",
    "early-release",
    "hide-child",
    "expand",
    "external-count",
    "destroy-child",
    "reentrant-show",
    "consumed",
    "select",
    "theme",
    "sort",
    "replace",
    "show-via-position",
    "destroy-owner",
    "nested-enable",
    "destroy-during-insert",
    "reparent-visible",
    "reparent-hidden",
    "font",
    "ensure-visible",
)
EXE = ROOT / ".work/batchproof.exe"


def one(enabled):
    flag = str(int(enabled))
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env["SC2_V11_TREE_BATCH"] = flag
    with isolated() as (_, name):
        raw = run_child([str(EXE), name, flag], env, name, timeout_ms=30000)
    first, *cases, last = raw.splitlines()
    enforce(first.endswith(",batch") and last == "cases,63", "Unfinished redraw test")
    expect = [f"{k} {i}" for k in (18, 28) for i in range(len(CASES))]
    enforce(cases == expect, "Unexpected cases")
    return dict(enabled=bool(enabled), cases=cases, dual=True, total=len(cases) + 1)


def result(rows):
    for i, x in enumerate(rows):
        enforce(
            x["enabled"] == bool(i % 2)
            and x["total"] == 63
            and x["dual"]
            and x["cases"] == [f"{k} {n}" for k in (18, 28) for n in range(len(CASES))],
            "Wrong suite",
        )
    enforce(len(rows) == 2, "Incomplete suite")
    return dict(per_tree=list(CASES), cases=sum(x["total"] for x in rows), dual_cases=2)


@unittest.skipUnless(EXE.exists(), "Compile test_v11_batch.cpp into batchproof first")
class Batch(unittest.TestCase):
    def test_scopes(self):
        self.assertEqual(result([one(False), one(True)])["cases"], 126)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--save", type=Path)
    p.add_argument("--check", type=Path)
    args = p.parse_args()
    if args.check:
        data = read(args.check)
        enforce(result(data["runs"]) == data["summary"], "Suite mismatch")
    else:
        sources = (
            "catalog_dispatch.h",
            "catalog_batch.h",
            "catalog_controls.h",
            "test_v11_dispatch.cpp",
            "test_v11_batch.cpp",
            "test_v11_batch.py",
            ".work/batchproof.exe",
        )
        start = stamp()
        busy = other_work()
        runs = [one(False), one(True)]
        data = dict(
            start=start,
            end=stamp(),
            busy=sorted(set(busy + other_work())),
            runs=runs,
            sha={Path(k).name: digest(ROOT / k) for k in sources},
            summary=result(runs),
        )
        if args.save:
            exclusive(args.save, data)
    print("Verified", data["summary"]["cases"])
