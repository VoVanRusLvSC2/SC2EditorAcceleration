"""Short optional scheduling check, only for the two private synthetic control hosts."""

import argparse
import ctypes as c
import json
import os
from contextlib import contextmanager
from ctypes import wintypes as w
from pathlib import Path
from statistics import median

from bench_primary_v10 import other_work
from bench_v11_events import ROOT, isolated
from bench_v11_trace import FIELDS, percentile, run_child
from bench_visible import digest
from v11_series import enforce, exclusive, read, stamp

HOSTS = {
    "standard": ("slices10", 0),
    "empty": ("slices10", 1),
    "v10": ("slices10", 3),
    "local": ("slices11", 3),
}
LAB = ROOT / ".work"


class Switch(c.Structure):
    _fields_ = [
        ("qpc", c.c_longlong),
        ("incoming", w.DWORD),
        ("state", w.DWORD),
        ("reason", w.DWORD),
        ("version", w.DWORD),
    ]


class Slices:
    def __init__(self):
        self.items = []
        self.dll = c.WinDLL(str(LAB / "slices.dll"))
        self.dll.BeginLabSlices.argtypes = [w.HANDLE, w.HANDLE, c.POINTER(Switch), w.DWORD]
        self.dll.BeginLabSlices.restype = w.DWORD
        self.dll.EndLabSlices.argtypes = [c.POINTER(w.DWORD)]
        self.dll.EndLabSlices.restype = w.DWORD

    @contextmanager
    def monitor(self, process, thread):
        rows = (Switch * 262144)()
        result = (w.DWORD * 6)()
        rc = self.dll.BeginLabSlices(int(process), int(thread), rows, len(rows))
        if rc:
            raise OSError(rc, "Lab monitoring unavailable")
        try:
            yield
        finally:
            rc = self.dll.EndLabSlices(result)
            if rc:
                rc = self.dll.EndLabSlices(result)
            if rc:
                raise OSError(rc, "Failed to stop lab monitoring")
        enforce(not any(result[1:]), "Incomplete trace " + str(list(result)))
        self.items = sorted(
            [[e.qpc, e.incoming, e.state, e.reason, e.version] for e in rows[: result[0]]],
            key=lambda row: row[0],
        )


def descheduled(events, left, right):
    gaps = []
    start = None
    for e in events:
        qpc, incoming, _, _, _ = e
        if qpc <= left or qpc >= right:
            continue
        if incoming:
            enforce(start is not None, "Missing switch out")
            gaps.append((start[0], qpc, start[2], start[3]))
            start = None
        else:
            enforce(start is None, "Missing switch in")
            start = e
    enforce(start is None, "Incomplete last interval")
    return gaps


def phase(gaps, left, right, hz):
    ms = 1000 / hz
    totals = {"ready": 0, "waiting": 0, "other": 0}
    pauses = []
    for a, b, state, _ in gaps:
        size = min(right, b) - max(left, a)
        if size <= 0:
            continue
        key = {1: "ready", 5: "waiting"}.get(state, "other")
        totals[key] += size
        pauses.append(size)
    duration = right - left
    off = sum(pauses)
    enforce(0 <= off <= duration and duration > 0, "Overlapping gaps")
    return dict(
        duration=duration * ms,
        off=off * ms,
        running=(duration - off) * ms,
        maxGap=max(pauses, default=0) * ms,
        switches=len(pauses),
        **{k: v * ms for k, v in totals.items()},
    )


def examine(row):
    hz = row["hz"]
    cycles = row["samples"]
    a, b, d = row["cal"]
    events = row["events"]
    left, right = a, cycles[-1]["end"]
    result = []
    gaps = descheduled(events, left, right) if events is not None else []
    if events is not None:
        pause = phase(gaps, a, b, hz)
        busy = phase(gaps, b, d, hz)
        enforce(pause["off"] >= 20, "Calibration pause was not observed")
    else:
        pause = busy = None
    for i, r in enumerate(cycles):
        enforce(
            i == r["index"]
            and d < r["start"] < r["before"] < r["after"] < r["visible"] < r["choice"] < r["end"],
            "Bad markers",
        )
        d = r["end"]
        m = {
            k: phase(gaps, r[x], r[y], hz)
            for k, x, y in [
                ("open", "start", "choice"),
                ("create", "start", "before"),
                ("fill", "before", "after"),
                ("show", "after", "visible"),
                ("choose", "visible", "choice"),
                ("end", "choice", "end"),
                ("total", "start", "end"),
            ]
        }
        if events is None:
            m = {k: dict(duration=v["duration"]) for k, v in m.items()}
        result.append(dict(cpu=r["cpu100ns"] / 10000, cycles=r["cycles"], **m))
    return dict(pause=pause, busy=busy, cycles=result)


def invoke(desk, label, n, flags, rounds, enabled):
    host, mode = HOSTS[label]
    schedule = Slices() if enabled else None
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env["SC2_ACCEL_CATALOG"] = "1"
    exe = LAB / (host + ".exe")
    args = [str(exe), desk, str(mode), str(n), str(flags), str(rounds)]
    output = run_child(
        args, env, desk, timeout_ms=12000, monitor=schedule.monitor if schedule else None
    )
    header, cal, *body = output.splitlines()
    hz = int(header.split(",")[2])
    enforce(len(body) == rounds * 2 and cal.startswith("cal,"), "Unexpected samples")
    samples = []
    for i in range(rounds):
        v = dict(zip(FIELDS, map(int, body[i * 2].split(",")), strict=True))
        cpu, index, ticks = body[i * 2 + 1].split(",")
        enforce(cpu == "cpu" and i == int(index), "Missing accounting interval")
        samples.append(dict(**v, cpu100ns=int(ticks)))
    return dict(
        hz=hz,
        label=label,
        n=n,
        flags=flags,
        cal=list(map(int, cal.split(",")[1:])),
        events=schedule.items if enabled else None,
        samples=samples,
    )


def order(group):
    # Four-way balanced Latin square. Alternate which partner gets tracing first.
    matrix = ((0, 1, 3, 2), (1, 2, 0, 3), (2, 3, 1, 0), (3, 0, 2, 1))
    for j, k in enumerate(matrix[group % 4]):
        first = bool((j + group + group // 4) % 2)
        for enabled in (first, not first):
            yield list(HOSTS)[k], enabled


def summary(folder):
    import gzip

    meta = read(folder / "meta.json")
    with gzip.open(folder / "raw.jsonl.gz", "rt", encoding="utf8") as file:
        seq = [json.loads(line) for line in file]
    enforce(len(seq) == meta["groups"] * 8, "Missing runs")
    rows = []
    for group in range(meta["groups"]):
        for j, (label, enabled) in enumerate(order(group)):
            trial = seq[group * 8 + j]
            enforce(
                trial["label"] == label
                and (trial["events"] is not None) == enabled
                and trial["n"] == meta["n"]
                and trial["flags"] == meta["flags"]
                and len(trial["samples"]) == meta["rounds"],
                "Trial mismatch",
            )
            data = examine(trial)
            rows.append(
                dict(group=group, label=label, traced=enabled, busyHost=trial["busy"], **data)
            )

    def stats(x):
        return dict(n=len(x), median=median(x), p95=percentile(x), max=max(x))

    by = {}
    for label in HOSTS:
        subset = [r for r in rows if r["label"] == label]
        obs = [r for r in subset if r["traced"]]
        base = [r for r in subset if not r["traced"]]
        sides = {}
        for index in ("first", "repeat"):

            def value(r, k=None, field=None):
                a = r["cycles"][:1] if index == "first" else r["cycles"][1:]
                return median([s[k][field] if field else s[k] for s in a])

            trace = [value(r, "open", "duration") for r in obs]
            plain = [value(r, "open", "duration") for r in base]
            sides[index] = dict(
                clock=stats([value(r, "cpu") for r in obs]),
                clockZero=sum(value(r, "cpu") == 0 for r in obs),
                cycles=stats([value(r, "cycles") for r in obs]),
                plain=stats(plain),
                observerDifference=stats([t - p for t, p in zip(trace, plain, strict=True)]),
                phases={
                    k: {
                        field: stats([value(r, k, field) for r in obs])
                        for field in obs[0]["cycles"][0][k]
                    }
                    for k in ("open", "create", "fill", "show", "choose", "end", "total")
                },
            )
        by[label] = sides
    return dict(
        busy=sum(bool(r["busyHost"]) for r in rows),
        stats=by,
        calibration={
            k: {
                field: stats([r[k][field] for r in rows if r["traced"]])
                for field in ("off", "running", "duration")
            }
            for k in ("pause", "busy")
        },
        raw=rows,
    )


def run(args):
    import gzip

    dest = args.folder
    if args.check:
        enforce(summary(dest) == read(dest / "summary.json"), "Invalid summary")
        print("Verified", dest.name)
        return
    enforce(
        1 <= args.groups <= 24
        and 500 <= args.n <= 10000
        and 0 <= args.flags <= 31
        and 2 <= args.rounds <= 5,
        "Bounds",
    )
    sources = (
        "bench_v11_slices.cpp",
        "bench_v11_slices10.cpp",
        "bench_v11_slices11.cpp",
        "bench_v11_trace.cpp",
        "bench_v11_slices.py",
        "bench_v11_trace.py",
        ".work/slices.dll",
        ".work/slices10.exe",
        ".work/slices11.exe",
    )
    dest.mkdir(exist_ok=False, parents=True)
    exclusive(
        dest / "meta.json",
        dict(
            start=stamp(),
            n=args.n,
            flags=args.flags,
            rounds=args.rounds,
            groups=args.groups,
            hashes={Path(k).name: digest(ROOT / k) for k in sources},
        ),
    )
    with (
        isolated() as (_, desk),
        gzip.open(dest / "raw.jsonl.gz", "xt", encoding="utf8", compresslevel=3) as out,
    ):
        for i in range(args.groups):
            for label, enabled in order(i):
                busy = other_work()
                row = invoke(desk, label, args.n, args.flags, args.rounds, enabled)
                examine(row)
                row["busy"] = sorted(set(busy + other_work()))
                row["end"] = stamp()
                print(json.dumps(row, separators=(",", ":")), file=out, flush=True)
            print(stamp(), i + 1, flush=True)
    exclusive(dest / "summary.json", summary(dest))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--n", type=int, default=5000)
    p.add_argument("--flags", type=int, default=0)
    p.add_argument("--rounds", type=int, default=3)
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
