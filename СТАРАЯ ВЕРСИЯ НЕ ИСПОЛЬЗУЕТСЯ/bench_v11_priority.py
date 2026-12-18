"""Verify Normal and temporary Above Normal on the owned CPU-only Win32 fixture."""

import argparse
import json
import threading
import uuid
from pathlib import Path
from statistics import median
from unittest.mock import patch

import win32process as process

import opening_burst as burst
from bench_primary_v10 import other_work
from bench_v11_events import (
    LAB,
    ROOT,
    Clock,
    EventStream,
    WindowView,
    check_action,
    identity,
    isolated,
    launch,
    validate,
)
from bench_v11_trace import percentile
from bench_visible import digest
from v11_metrics import Counters, delta
from v11_series import enforce, exclusive, read, stamp

POLICIES = ("normal", "pre", "request", "delayed")
ABOVE = process.ABOVE_NORMAL_PRIORITY_CLASS
NORMAL = process.NORMAL_PRIORITY_CLASS


def sample(app, view, counters, policy, n, scenario, delay):
    app.check()
    view.stream.pump()
    before = process.GetPriorityClass(app.process)
    enforce(before == NORMAL, "Baseline priority is not Normal")
    changed = threading.Event()
    events = []
    timer = None

    def mark(event, **kwargs):
        now = Clock()
        if event == "first-open-priority-end":
            return
        if event == "first-open-priority":
            priority = process.GetPriorityClass(app.process)
            enforce(priority == kwargs["priority"] == ABOVE, "Priority mismatch")
            changed.set()
        events.append((event, now, kwargs.get("priority")))

    with patch.object(burst, "record", mark):
        ctl = burst.FirstOpen(app.pid, app.created, timeout=10)
        try:
            a = counters.sample(0)
            start = Clock()
            if policy in ("pre", "request"):
                ctl.begin("UI")
                if policy == "pre":
                    enforce(changed.wait(2), "No temporary priority")
            origin = app.post("open", scenario, n)
            if policy == "delayed":
                timer = threading.Timer(delay / 1000, ctl.begin, args=("UI",))
                timer.start()
            row, _ = check_action(view, view.stream.windows.owner, origin, n, 0.003)
            ready = Clock()
            if timer:
                timer.cancel()
                timer.join()
            ctl.end("UI")
            b = counters.sample(0)
        finally:
            if timer:
                timer.cancel()
                timer.join()
            ctl.close()
    after = process.GetPriorityClass(app.process)
    enforce(after == before, "Priority was not restored")
    app.post("dismiss")
    app.wait()
    view.stream.pump()
    row.update(
        n=n,
        policy=policy,
        scenario=scenario,
        before=before,
        after=after,
        events=[(e, t - origin, v) for e, t, v in events],
        _origin=origin,
        setup_ns=origin - start,
        observed_ns=ready - origin,
        cost=delta(a, b),
        peak=b["peak_rss"],
        private=b["private"],
    )
    return row


def sequence(i):
    k = i // 2 % 4
    arms = POLICIES[k:] + POLICIES[:k]
    return tuple(reversed(arms)) if i % 2 else arms


def report(folder):
    meta = read(folder / "meta.json")
    records = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    enforce(len(records) == meta["groups"], "Incomplete samples")
    cases = {k: [] for k in POLICIES}
    for i, record in enumerate(records):
        enforce(
            i == record["group"] and tuple(x["policy"] for x in record["rows"]) == sequence(i),
            "Wrong order",
        )
        for r in record["rows"]:
            arm = r["policy"]
            enforce(
                r["before"] == r["after"] == NORMAL
                and r["confirmed"]
                and r["verified"]
                and r["n"] == meta["n"]
                and r["scenario"] == meta["scenario"],
                "Unverified switch",
            )
            marks = {e: (t, v) for e, t, v in r["events"]}
            inside = r["inside_ns"]
            observed = r["offset_ns"]
            on = marks.get("first-open-priority")
            off = marks.get("priority-restored")
            if on:
                enforce(
                    off and on[1] == ABOVE and off[1] == NORMAL and on[0] < off[0],
                    "Bad priority interval",
                )
                enforce(
                    marks["priority-request"][0] <= on[0] and off[0] >= observed["verified"],
                    "Incomplete priority interval",
                )
            if arm in ("pre", "request"):
                enforce(on and (arm != "pre" or on[0] <= 0), "Missing start")
            if arm == "normal":
                enforce(not marks, "Unexpected priority")
            cases[arm].append(
                dict(
                    request_ms=r["setup_ns"] / 1e6,
                    response_ms=observed["reply"] / 1e6,
                    choice_ms=observed["verified"] / 1e6,
                    full_ms=(r["setup_ns"] + observed["verified"]) / 1e6,
                    fill_ms=(inside["fill-end"] - inside["fill-start"]) / 1e6,
                    insert_ms=inside["insert-first"] / 1e6,
                    delay_ms=on[0] / 1e6 if on else None,
                    restore_ms=(off[0] - observed["verified"]) / 1e6 if off else None,
                    before_fill=bool(on and on[0] <= inside["fill-start"]),
                    before_choice=bool(on and on[0] <= observed["verified"]),
                    cpu_ms=(r["cost"]["user_ns"] + r["cost"]["kernel_ns"]) / 1e6,
                    cycles=r["cost"]["ui_cycles"],
                    private=r["private"],
                )
            )
    results = {}
    for arm, values in cases.items():
        stats = {}
        for key in values[0]:
            data = [x[key] for x in values if x[key] is not None]
            if key in ("before_fill", "before_choice"):
                stats[key] = sum(data)
            elif data:
                stats[key] = dict(
                    n=len(data), median=median(data), p95=percentile(data), max=max(data)
                )
        diff = [x["full_ms"] - y["full_ms"] for x, y in zip(values, cases["normal"], strict=True)]
        stats.update(change=median(diff), wins=sum(v < 0 for v in diff))
        results[arm] = stats
    return dict(busy=sum(bool(r["busy"]) for r in records), stats=results, rows=cases)


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Statistics mismatch")
        print("Verified", folder.name)
        return
    enforce(
        1 <= args.groups <= 48 and 1 <= args.n <= 50000 and 0 <= args.delay <= 500, "Invalid bounds"
    )
    folder.mkdir(exist_ok=False, parents=True)
    sources = (
        "bench_v11_priority.py",
        "bench_v11_fixture.cpp",
        "bench_v11_events.py",
        "opening_burst.py",
        "open_cpu.py",
        ".work/fixture11.exe",
    )
    exclusive(
        folder / "meta.json",
        dict(
            start=stamp(),
            groups=args.groups,
            n=args.n,
            scenario=args.scenario,
            delay=args.delay,
            sha={Path(k).name: digest(ROOT / k) for k in sources},
        ),
    )
    with (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out:
        for i in range(args.groups):
            busy = other_work()
            rows = []
            with isolated() as (desk, name), launch(name, LAB / uuid.uuid4().hex) as app:
                tid, _ = identity(app.hwnd)
                with (
                    EventStream(app.pid, app.created, mode="poll") as stream,
                    Counters(app.process, app.pid, app.created, tid) as counters,
                ):
                    view = WindowView(stream, desk)
                    for arm in sequence(i):
                        rows.append(
                            sample(app, view, counters, arm, args.n, args.scenario, args.delay)
                        )
                    stream.confirm()
            validate(rows, app.markers())
            print(
                json.dumps(
                    dict(group=i, rows=rows, end=stamp(), busy=sorted(set(busy + other_work()))),
                    separators=(",", ":"),
                ),
                file=out,
                flush=True,
            )
            print(stamp(), i + 1, flush=True)
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--scenario", type=int, choices=(0, 1, 2, 6), default=2)
    p.add_argument("--delay", type=int, default=75)
    p.add_argument("--n", type=int, default=5000)
    p.add_argument("--check", action="store_true")
    run(p.parse_args())
