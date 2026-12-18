"""Repeated GUI-thread reads on an isolated Win32 tree, same-thread controls only."""

import argparse
import json
import os
from contextlib import nullcontext
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_panels import order
from bench_v11_trace import percentile, run_child
from bench_visible import digest
from v11_profile import Page
from v11_series import enforce, exclusive, read, stamp

ACTIONS = ("null", "length", "count", "next", "item", "scan")
ARMS = {
    "stock": (10, 0),
    "empty": (10, 1),
    "v10": (10, 2),
    "create": (11, 1),
    "local": (11, 2),
    "held": (11, 2),
    "untouched": (11, 2),
    "fast": (11, 2),
    "fast-batch": (11, 2),
    "fast-log": (11, 2),
    "read": (11, 2),
    "read-log": (11, 2),
    "read-active": (11, 2),
    "count": (11, 2),
    "count-log": (11, 2),
    "count-active": (11, 2),
    "fast-active": (11, 2),
    "direct-active": (11, 2),
    "held-active": (11, 2),
    "legacy-active": (10, 2),
    "passive": (12, 3),
    "direct": (12, 4),
    "property": (12, 5),
}
RESOURCE = ("connected", "private", "peak", "handles", "gdi", "user")


def invoke(desk, arm, n, width, repeat, actions):
    ver, mode = ARMS[arm]
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env.update(
        SC2_ACCEL_CATALOG="1",
        SC2_V11_TREE_BATCH=str(
            int(
                arm
                in ("held", "fast-batch", "fast-log", "fast-active", "held-active", "direct-active")
            )
        ),
        SC2_V11_WAIT_ROWS="1",
        SC2_V11_UI=str(int(arm != "untouched")),
    )
    if arm.startswith("count"):
        env["SC2_V11_TREE_COUNT"] = "1"
    if arm in {"read", "read-log", "read-active", "count", "count-log", "count-active"}:
        env.update(
            SC2_V11_TREE_BATCH="1",
            SC2_V11_TREE_READ="1",
            SC2_V11_TREE_FORWARD="1",
            SC2_V11_REQUIRE_FORWARD="1",
        )
    if arm.endswith("-active"):
        env["SC2_V11_TEST_NAV"] = "1"
    if arm in {"direct-active", "read-active", "count-active"}:
        env["SC2_V11_TREE_ACTIVE"] = "1"
    if arm in {"fast", "fast-batch", "fast-log", "fast-active", "direct-active"}:
        env.update(SC2_V11_TREE_FORWARD="1", SC2_V11_REQUIRE_FORWARD="1")
    cmd = [
        str(ROOT / f".work/volume{ver}.exe"),
        desk,
        *map(str, (mode, n, width, repeat)),
        *(str(ACTIONS.index(k)) for k in actions),
    ]
    profile = None
    with Page() if arm in {"fast-log", "read-log", "count-log"} else nullcontext() as page:
        if page:
            env["SC2_V11_PROFILE"] = page.name
        header, *body, tail = run_child(cmd, env, desk, timeout_ms=120000).splitlines()
        pid, tid, hz, begin, end, seen, connected = map(int, header.split(","))
        if page:
            profile = page.snapshot(pid, tid, begin * 10**9 // hz)
    rows = []
    for line in body:
        index, start, stop, cycles, calls, total, *times = map(int, line.split())
        rows.append(
            dict(
                index=index,
                start=start,
                stop=stop,
                cycles=cycles,
                calls=calls,
                total=total,
                times=times,
            )
        )
    footer, *rest = tail.split()
    enforce(footer == "end", "Incomplete run")
    return dict(
        arm=arm,
        hz=hz,
        begin=begin,
        end=end,
        created=seen,
        profile=profile,
        attached=connected,
        rows=rows,
        resources=dict(zip(RESOURCE, map(int, rest), strict=True)),
    )


def validate(r, arm, n, width, repeat, actions):
    ver, mode = ARMS[arm]
    enforce(r["arm"] == arm and r["hz"] > 0 and 0 < r["begin"] < r["end"], "Missing sample")
    enforce(
        r["attached"] == r["resources"]["connected"] == int(arm.endswith("-active")),
        "Navigation state",
    )
    if mode == 0 or mode >= 3:
        enforce(r["created"] == 0, "Unexpected observer")
    elif ver == 10:
        enforce(r["created"] > n, "No delivery")
    else:
        enforce(3 <= r["created"] < n, "No creation registration")
    if arm in {"fast-log", "read-log", "count-log"}:
        profile = r["profile"]
        enforce(not profile["dropped"] and not profile["calls"], "Invalid logging mode")

        def last_event(tag):
            return [x for x in profile["events"] if x["tag"] == tag][-1]

        reads = last_event("tree-reads")
        size = last_event("tree-size")
        writes = last_event("tree-writes")
        volume = last_event("tree-volume")
        # GetSelection also uses TVM_GETNEXTITEM. The harness verifies the selection
        # before and after the sequence, plus once per action. Size includes the
        # first observation, setup validation and one check per action.
        probes = 2 + len(actions)
        expected = width * repeat
        enforce(
            reads["count"] == probes + expected * (("next" in actions) + ("scan" in actions))
            and reads["detail"] == expected * (("item" in actions) + ("scan" in actions))
            and size["count"] == probes + expected * ("count" in actions)
            and writes["count"] == n,
            "Incorrect traffic",
        )
        enforce(
            volume["detail"] == sum(z["count"] + z["detail"] for z in (reads, size))
            and volume["count"] >= volume["detail"] + n,
            "Incorrect total",
        )
    s = (2 * n - width + 1) * width // 2
    checksums = (0, width, width * n, width - 1, s, s)
    last = r["end"]
    for row, name in zip(r["rows"], actions, strict=True):
        j = ACTIONS.index(name)
        expected = repeat * width * (1 + (name == "scan"))
        enforce(row["index"] == j and row["total"] == checksums[j] * repeat, "Readback failed")
        enforce(row["calls"] == (expected if mode and ver == 10 else 0), "Unexpected traffic")
        enforce(
            row["cycles"] > 0
            and last < row["start"] < row["stop"]
            and len(row["times"]) == repeat
            and min(row["times"]) >= 0
            and 0 < sum(row["times"]) <= row["stop"] - row["start"],
            "Invalid intervals",
        )
        last = row["stop"]


def calculate(r, width, repeat):
    records = {}
    hz = r["hz"]
    for row in r["rows"]:
        name = ACTIONS[row["index"]]
        num = repeat * width * (1 + (name == "scan"))
        ms = (row["stop"] - row["start"]) * 1000 / hz
        events = [x * 1000 / hz for x in row["times"]]
        records[name] = dict(
            ms=ms,
            ns=ms * 1e6 / num,
            cycles=row["cycles"] / num,
            medianEvent=median(events),
            p95Event=percentile(events),
            longestEvent=max(events),
        )
    records["window"] = dict(setup=(r["end"] - r["begin"]) * 1000 / hz, **r["resources"])
    return records


def stats(seq):
    return dict(n=len(seq), median=median(seq), p95=percentile(seq), maximum=max(seq))


def labels(i, arms, cross):
    if cross:
        enforce(len(arms) == 2, "Cross needs two arms")
        return [arms[j ^ (i & 1)] for j in (0, 1, 0)]
    return order(i, arms)


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms, actions = meta["arms"], meta["actions"]
    cross = meta.get("cross", False)
    length = 3 if cross else len(arms)
    enforce(len(rows) == meta["groups"] * length, "Incomplete volume test")
    measured = []
    values = {k: [] for k in arms}
    for i, r in enumerate(rows):
        group, j = divmod(i, length)
        k = labels(group, arms, cross)[j]
        enforce(r["group"] == group, "Bad rotation")
        validate(r, k, meta["n"], meta["width"], meta["repeat"], order(group, actions))
        values[k].append(calculate(r, meta["width"], meta["repeat"]))
        measured.append(values[k][-1])
    if cross:
        from bench_v11_cross import compare

        parts = [measured[i : i + 3] for i in range(0, len(measured), 3)]
        data = {
            name: {
                field: compare([[sample[name][field] for sample in triplet] for triplet in parts])
                for field in fields
            }
            for name, fields in measured[0].items()
        }
        return dict(busy=sum(bool(r["busy"]) for r in rows), stats=data)
    by = {}
    pairs = {}
    for i, a in enumerate(arms):
        by[a] = {
            name: {key: stats([x[name][key] for x in values[a]]) for key in fields}
            for name, fields in values[a][0].items()
        }
        for b in arms[i + 1 :]:
            changes = {}
            for name in actions:
                delta = [
                    r[name]["ns"] - l[name]["ns"] for l, r in zip(values[a], values[b], strict=True)
                ]
                changes[name] = dict(
                    **stats(delta),
                    faster=sum(d < 0 for d in delta),
                    slower=sum(d > 0 for d in delta),
                )
            pairs[a + "-" + b] = changes
    return dict(busy=sum(bool(r["busy"]) for r in rows), stats=by, pairs=pairs)


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Invalid summary")
        print("Verified", folder.name)
        return
    arms, actions = args.arms, args.actions
    enforce(
        1 <= args.groups <= 48
        and 10 <= args.n <= 50000
        and 4 <= args.width <= args.n
        and 100 <= args.repeat <= 1000
        and len(set(arms)) == len(arms) >= 2
        and len(set(actions)) == len(actions),
        "Invalid conditions",
    )
    folder.mkdir(exist_ok=False, parents=True)
    sources = (
        "bench_v11_volume.cpp",
        "bench_v11_volume_local.cpp",
        "bench_v11_path_host.cpp",
        "bench_v11_volume.py",
        "catalog_dispatch.h",
        "catalog_forward.h",
        "catalog_active.h",
        "catalog_batch.h",
        "catalog_controls.h",
        ".work/volume10.exe",
        ".work/volume11.exe",
        ".work/volume12.exe",
        "bench_v11_volume_forward.cpp",
        "bench_v11_relay.h",
    )
    exclusive(
        folder / "meta.json",
        dict(
            start=stamp(),
            groups=args.groups,
            n=args.n,
            arms=list(arms),
            actions=list(actions),
            width=args.width,
            repeat=args.repeat,
            cross=args.cross,
            sha={Path(k).name: digest(ROOT / k) for k in sources},
        ),
    )
    with (
        isolated() as (_, desk),
        (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out,
    ):
        for i in range(args.groups):
            rotation = order(i, actions)
            for k in labels(i, arms, args.cross):
                busy = other_work()
                row = invoke(desk, k, args.n, args.width, args.repeat, rotation)
                row.update(group=i, finished=stamp(), busy=sorted(set(busy + other_work())))
                validate(row, k, args.n, args.width, args.repeat, rotation)
                print(json.dumps(row, separators=(",", ":")), file=out, flush=True)
            print(stamp(), i, flush=True)
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--n", type=int, default=1000)
    p.add_argument("--width", type=int, default=128)
    p.add_argument("--repeat", type=int, default=100)
    p.add_argument("--arms", nargs="+", choices=ARMS, default=list(ARMS))
    p.add_argument("--actions", nargs="+", choices=ACTIONS, default=list(ACTIONS))
    p.add_argument("--cross", action="store_true")
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
