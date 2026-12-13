"""Vary root density and depth in a single process matched by arm and order."""

import argparse
import json
import os
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_panels import order
from bench_v11_trace import percentile, run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

SHAPE = {"auto": ("1", 40), "tight": ("2", 32), "wide": ("3", 52), "later": ("4", 40)}
SHAPE.update({"auto-read": ("1", 40), "auto-items": ("1", 40), "auto-count": ("1", 40)})
TEXT_MODES = {"text-first": "1", "text-frequent": "2", "text-density": "3"}
SHAPE.update({name: ("1", 40) for name in TEXT_MODES})
BUFFER = {
    "buffer-create": "1",
    "buffer-show": "2",
    "buffer-use": "3",
    "buffer-plain": "1",
    "buffer-plain-show": "2",
    "buffer-plain-use": "3",
}
SHAPE.update({k: ("1", 40) for k in BUFFER if "plain" not in k})
SHAPE["flat12"] = ("5", 1)
TEXT_MODES["flat12"] = "1"
SHAPE["dense13"] = ("6", 16)
TEXT_MODES["dense13"] = "1"
SHAPE["early13"] = ("7", 24)
TEXT_MODES["early13"] = "1"
ARMS = (
    "stock",
    "v10",
    "plain",
    "held",
    *SHAPE,
    "hint",
    "hint-held",
    "plain-read",
    *(k for k in BUFFER if k not in SHAPE),
)
FIELDS = """stride depth batch fast startBatch begin created filled present paint expanded choice ready
          validated end setupCycles cycles private peak handles gdi user""".split()
STAMPS = FIELDS[5:15]
METRICS = dict(
    create="begin created",
    fill="created filled",
    present="filled present",
    paint="present paint",
    show="filled paint",
    expand="paint expanded",
    select="expanded choice",
    confirm="choice ready",
    beforeUse="begin paint",
    afterUse="paint ready",
    choice="begin choice",
    ready="begin ready",
    cleanup="validated end",
    total="begin end",
)
COMMON = "1x1 5x1 10x2 25x1 40x1 50x1 50x4 100x1 100x10 250x1 1000x1".split()


def parse(name):
    stride, depth = map(int, name.split("x"))
    enforce(1 <= depth <= 32 and (depth < stride or depth == stride == 1), "Depth")
    return stride, depth


SCRIPTS = ("default", "emoji", "root", "leaf", "han", "accent", "arabic", "late", "last", "star")
PERIODS = dict(period4=4, period8=8, period16=16, period17=17, period100=100, once=50001)
SCRIPTS += tuple(PERIODS)


def launch(name, arm, n, flags, shapes, readback=None, script="default", middle=None):
    local = arm not in {"stock", "v10"}
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env.update(
        SC2_ACCEL_CATALOG="1",
        SC2_V11_TREE_FORWARD="1",
        SC2_V11_TREE_ACTIVE="1",
        SC2_V11_WAIT_ROWS="1",
        SC2_V11_TREE_BATCH=str(int(arm == "held" or arm in SHAPE)),
        SC2_V11_TREE_SHAPE=SHAPE.get(arm, ("0", 0))[0],
    )
    if readback is not None:
        env["SC2_V11_LAB_READBACK"] = str(readback)
    if script != "default":
        env["SC2_V11_LAB_SCRIPT"] = str(SCRIPTS.index(script))
    if middle:
        for key, value in zip(("OFFSET", "WIDTH", "MIDDLE"), middle, strict=True):
            env["SC2_V11_LAB_" + key] = str(value)
    if arm in BUFFER:
        env["SC2_V11_LAB_BUFFER"] = BUFFER[arm]
    if arm in TEXT_MODES:
        env["SC2_V11_TREE_TEXT"] = TEXT_MODES[arm]
        env["SC2_V11_TREE_READ"] = "1"
        env["SC2_V11_TREE_COUNT"] = "1"
    if arm in {"plain-read", "auto-read", "auto-items", "auto-count"} or arm in BUFFER:
        env["SC2_V11_TREE_READ"] = str(int(arm != "auto-count"))
        env["SC2_V11_TREE_COUNT"] = str(int(arm != "auto-items"))
    if arm in {"hint", "hint-held"}:
        env["SC2_V11_LAB_HINT"] = "1"
        env["SC2_V11_TREE_BATCH"] = str(int(arm == "hint-held"))
    cmd = [
        str(ROOT / ".work" / ("shapes11.exe" if local else "shapes10.exe")),
        name,
        str(n),
        str(int(arm != "stock")),
        str(flags),
        *[str(number) for case in shapes for number in parse(case)],
    ]
    header, *body = run_child(cmd, env, name, timeout_ms=150000).splitlines()
    fields = FIELDS + ["adjusted"] + (["confirmed"] if readback is not None else [])
    if script != "default":
        fields.append("script")
    if middle:
        fields.extend(["offset", "width", "middle"])
    rows = [dict(zip(fields, map(int, s.split()), strict=True)) for s in body]
    return dict(arm=arm, hz=int(header.split(",")[-1]), rows=rows)


def sections(n, stride, middle):
    offset, width, other = middle
    yield from range(0, offset, stride)
    yield from range(offset, offset + width, other)
    yield from range(offset + width, n, stride)


def check(run, arm, n, flags, shapes, readback=None, middle=None):
    previous = 0
    enforce(run["arm"] == arm and run["hz"] > 0, "Run identity")
    for s, r in zip(shapes, run["rows"], strict=True):
        stride, depth = parse(s)
        if readback is not None:
            enforce(r["confirmed"] == 3 * n * readback, "Missing interleaved reads")
        enforce((r["stride"], r["depth"]) == (stride, depth), "Topology changed")
        times = [r[k] for k in STAMPS]
        enforce(
            times == sorted(times)
            and previous < times[0]
            and 0 < r["setupCycles"] < r["cycles"]
            and r["private"] > 0
            and r["peak"] > 0,
            "Timing or resource error",
        )
        previous = times[-1]
        threshold = 64
        eligible = arm in {"held", "hint-held"}
        if arm in {"hint", "hint-held"}:
            groups, extra = divmod(n, stride)
            adjustments = (
                groups
                + int(extra > 0)
                - 1
                + groups * max(0, stride - depth - 1)
                + max(0, extra - depth - 1)
            )
            enforce(r["adjusted"] == adjustments, "Wrong sibling hint count")
        else:
            enforce(not r.get("adjusted", 0), "Unexpected adjustment")
        if arm in SHAPE:
            eligible = stride <= SHAPE[arm][1]
            threshold = max(64, stride * (11 if arm == "later" else 2) + 1)
        if arm == "flat12":
            threshold = 130
        if arm == "early13":
            threshold = ((63+stride-1)//stride + 2)*stride + 1
        if arm == "dense13":
            threshold = ((127+stride-1)//stride + 2)*stride + 1
        expect = eligible and n >= threshold and not flags & 240
        began = threshold if expect else 0
        if middle:
            enforce([r[k] for k in ("offset", "width", "middle")] == middle, "Mixed structure")
            enforce(r["offset"] >= 100 and stride <= 40, "Mixed prefix")
        if expect and arm in TEXT_MODES and stride > 1:
            sample = SCRIPTS[r.get("script", 0)]
            start = {"default": n, "root": n, "late": 1000, "last": n - 1}.get(sample, 0)
            previous = -100
            period = PERIODS.get(sample)
            allowance = 0
            for i in range(n):
                if i % stride == 0:
                    allowance = min(3, allowance + 1)
                elif i >= start and (period is None or i % period == 1):
                    gap = i - previous
                    previous = i
                    allowance -= 1
                    if (
                        arm == "text-first"
                        or (arm == "text-frequent" and gap <= 16)
                        or (arm == "text-density" and allowance < 0)
                    ):
                        expect = False
                        if i + 1 <= threshold:
                            began = 0
                        break
        enforce(
            r["batch"] == int(expect) and r["startBatch"] == began,
            f"{arm} {s} batch state",
        )
        enforce(r["fast"] == int(arm not in {"stock", "v10"}), "Unexpected fallback")


def calculate(r, hz):
    times = {k: (r[b] - r[a]) * 1000 / hz for k, s in METRICS.items() for a, b in [s.split()]}
    times.update({k: r[k] for k in FIELDS[15:] + ["batch", "startBatch"]})
    return times


def stats(seq):
    return dict(n=len(seq), median=median(seq), p95=percentile(seq), maximum=max(seq))


def compare(values, arms):
    summary = {
        k: {field: stats([x[field] for x in group]) for field in group[0]}
        for k, group in values.items()
    }
    paired = {}
    for i, a in enumerate(arms):
        for b in arms[i + 1 :]:
            changes = {}
            for key in (
                "fill",
                "show",
                "beforeUse",
                "expand",
                "afterUse",
                "choice",
                "ready",
                "total",
                "cycles",
                "private",
                "peak",
            ):
                diff = [r[key] - l[key] for l, r in zip(values[a], values[b], strict=True)]
                changes[key] = dict(
                    change=median(diff),
                    wins=sum(d < 0 for d in diff),
                    losses=sum(d > 0 for d in diff),
                )
            paired[a + "-" + b] = changes
    return dict(stats=summary, pairs=paired)


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms, shapes, n = meta["arms"], meta["shapes"], meta["n"]
    enforce(len(rows) == meta["groups"] * len(arms), "Incomplete trials")
    values = {s: {k: [] for k in arms} for s in shapes}
    for i, row in enumerate(rows):
        group, j = divmod(i, len(arms))
        k = order(group, arms)[j]
        rotation = order(group, shapes)
        enforce(row["group"] == group, "Bad group")
        check(row, k, n, meta["flags"], rotation, meta.get("readback"), meta.get("middle"))
        for key, r in zip(rotation, row["rows"], strict=True):
            enforce(
                r.get("script", 0) == SCRIPTS.index(meta.get("script", "default")),
                "Wrong text variant",
            )
            values[key][k].append(calculate(r, row["hz"]))
    return dict(
        busy=sum(bool(r["busy"]) for r in rows),
        results={s: compare(v, arms) for s, v in values.items()},
    )


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Statistics do not match")
        print("Verified", folder.name)
        return
    arms, shapes = args.arms, args.shapes
    enforce(
        1 <= args.groups <= 48
        and 1 <= args.n <= 50000
        and 0 <= args.flags < 256
        and (args.readback is None or 0 <= args.readback <= 256)
        and (args.script == "default" or args.readback is not None)
        and len(set(arms)) == len(arms) >= 2
        and 1 <= len(shapes) == len(set(shapes)) <= 24
        and all(parse(s)[0] <= args.n for s in shapes),
        "Invalid options",
    )
    if args.middle:
        start, width, interval = args.middle
        enforce(
            args.script == "default"
            and args.readback is not None
            and not args.flags & 240
            and 100 <= start < args.n
            and 1 <= width <= args.n - start
            and 1 < interval <= args.n
            and all(parse(s)[1] < min(parse(s)[0], interval) for s in shapes)
            and set(arms) <= {"plain-read", "text-density", "stock", "v10", "auto-read"},
            "Invalid middle",
        )
        enforce(all(parse(s)[0] <= 40 for s in shapes), "First section must qualify")
    folder.mkdir(exist_ok=False, parents=True)
    sources = (
        "bench_v11_shapes.cpp",
        "bench_v11_shapes_local.cpp",
        "bench_v11_path_host.cpp",
        "bench_v11_shapes.py",
        "catalog_dispatch.h",
        "catalog_forward.h",
        "catalog_batch.h",
        "catalog_controls.h",
        ".work/shapes10.exe",
        ".work/shapes11.exe",
    )
    exclusive(
        folder / "meta.json",
        dict(
            start=stamp(),
            groups=args.groups,
            n=args.n,
            arms=list(arms),
            flags=args.flags,
            readback=args.readback,
            script=args.script,
            middle=args.middle,
            shapes=list(shapes),
            sha={Path(k).name: digest(ROOT / k) for k in sources},
        ),
    )
    with (
        isolated() as (_, name),
        (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out,
    ):
        for i in range(args.groups):
            rotation = order(i, shapes)
            for k in order(i, arms):
                busy = other_work()
                row = launch(
                    name, k, args.n, args.flags, rotation, args.readback, args.script, args.middle
                )
                row.update(group=i, end=stamp(), busy=sorted(set(busy + other_work())))
                check(row, k, args.n, args.flags, rotation, args.readback, args.middle)
                print(json.dumps(row, separators=(",", ":")), file=out, flush=True)
            print(stamp(), i, flush=True)
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--n", type=int, default=1000)
    p.add_argument("--flags", type=int, default=0)
    p.add_argument("--readback", type=int)
    p.add_argument("--middle", nargs=3, type=int, metavar=("OFFSET", "WIDTH", "STRIDE"))
    p.add_argument("--script", choices=SCRIPTS, default="default")
    p.add_argument("--arms", nargs="+", choices=ARMS, default=list(ARMS[:4]))
    p.add_argument("--shapes", nargs="+", default=COMMON)
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
