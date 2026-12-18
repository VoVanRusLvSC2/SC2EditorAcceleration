"""Time the cross-thread helper button operations separately from editor readiness."""

import argparse
import ctypes as c
import json
import os
import site
import sys
import tempfile
from pathlib import Path
from statistics import median

if __name__ == "__main__" and sys.flags.isolated:
    project = Path(__file__).resolve().parent
    sys.path.insert(0, str(project))
    site.addsitedir(str(project / ".venv/Lib/site-packages"))

import win32api
import win32event as evt
import win32process as process

import bench_v11_overlap as base
import modules as win
from bench_primary_v10 import other_work
from bench_v11_events import LAB, ROOT, isolated
from bench_v11_overlap import clock, group
from bench_v11_panels import order
from bench_v11_shapes import calculate
from bench_v11_shapes import check as check_control
from bench_v11_trace import run_child
from bench_visible import digest
from v11_metrics import Counters, delta, process_times, times
from v11_series import enforce, exclusive, read, stamp

ARM = (
    "skip",
    "locate",
    "show",
    "live",
    "check2",
    "check10",
    "check50",
    "quick",
    "settle",
    "bounded",
)
PHASES = ("locate", "bounds", "owner", "geometry", "deiconify", "position", "probe", "all")
ABOVE = process.ABOVE_NORMAL_PRIORITY_CLASS
BELOW = process.BELOW_NORMAL_PRIORITY_CLASS
NORMAL = process.NORMAL_PRIORITY_CLASS


def exercise(proc, tid, signals, arm, document):
    import tkinter as tk

    import model_picker as model
    import picker_windows as ui

    opened, ready, release = signals
    root = tk.Tk()
    root.withdraw()
    errors = []

    def on_error(kind, value, trace):
        errors.append(kind.__name__ + " " + str(value)[-64:])
        root.quit()

    root.report_callback_exception = on_error
    picker = model.Picker(root, proc.pid, document, document.name, private=True)
    root.after_cancel(picker.timer)
    picker.plan = "off"
    picker.process = int(proc._handle)
    myself = int(win32api.GetCurrentProcess())
    old_host = process.GetPriorityClass(proc._handle)
    old_own = process.GetPriorityClass(myself)
    elevated = os.environ.get("SC2_V11_LAB_SCHEDULE") == "boost"
    with (
        Counters(proc._handle, proc.pid, times(process_times, int(proc._handle))[0], tid) as host,
        Counters(
            myself, os.getpid(), times(process_times, myself)[0], win.kernel.GetCurrentThreadId()
        ) as helper,
    ):
        origin = clock()
        log = []
        points = {}
        beats = []

        def at():
            return clock() - origin

        def stamp_call(key, fn):
            def probe(*args, **kwargs):
                if key == "all" and "stop" in points:
                    return None
                begin = at()
                out = fn(*args, **kwargs)
                log.append([key, begin, at()])
                return out

            return probe

        def beat():
            if "stop" in points:
                return
            beats.append(at())
            root.after(10, beat)

        def probe(hwnd, timeout):
            enforce(ui.pid_of(hwnd) == proc.pid, "Foreign HWND")
            result = c.c_size_t()
            return bool(win.send_timeout(hwnd, 0, 0, 0, 2, timeout, c.byref(result)))

        def attached():
            if not picker.anchor:
                return False
            owner = picker.anchor[0]
            return (
                ui.visible(picker.tool)
                and ui.owner(picker.tool, 4) == owner
                and ui.pid_of(owner) == proc.pid
                and picker.valid_doc(owner)
            )

        from anchor_gate import FirstAnchor

        first = FirstAnchor()

        def locate():
            pair = original()
            if pair and arm == "bounded" and not picker.anchor:
                if not stamp_call("probe", first.ready)(picker, pair[0], ui.caption(pair[0])):
                    return None
            if pair and arm in ("check2", "check10", "check50", "quick", "settle"):
                timeout = {"check50": 50, "check10": 10}.get(arm, 2)
                if not stamp_call("probe", probe)(pair[0], timeout):
                    return None
                if arm == "settle" and "quiet" not in points:
                    points["quiet"] = at()
                    return None
            return pair

        original = stamp_call("locate", picker.locate)

        def action():
            if arm == "skip":
                return
            if arm == "locate":
                enforce(original() is not None, "Document unavailable")
            else:
                picker.refresh_anchor()
                if picker.anchor and "shown" not in points:
                    points["shown"] = at()
            delay = 40 if arm in ("quick", "settle") and not picker.anchor else 150
            root.after(first.retry_ms() if arm == "bounded" else delay, attempt)

        attempt = stamp_call("all", action)

        def start():
            points["start"] = at()
            snapshots["start"] = [host.sample(origin), helper.sample(origin)]
            points["open"] = at()
            evt.SetEvent(opened)
            attempt()
            root.after(4, check)

        def check():
            enforce(proc.poll() is None and at() < 25_000_000_000, "Timeout")
            if "seen" not in points and evt.WaitForSingleObject(ready, 0) == 0:
                points["seen"] = at()
                snapshots["seen"] = [host.sample(origin), helper.sample(origin)]
            if "seen" in points and (arm in ("skip", "locate") or attached()):
                points["stop"] = at()
                snapshots["stop"] = [host.sample(origin), helper.sample(origin)]
                root.quit()
            else:
                root.after(4, check)

        snapshots = {}
        try:
            if elevated:
                process.SetPriorityClass(myself, BELOW)
                process.SetPriorityClass(proc._handle, ABOVE)
            if arm == "live":
                picker.refresh_anchor()
                root.update()
                enforce(attached(), "Initial attachment failed")
            picker.locate = locate
            ui.bounds = stamp_call("bounds", ui.bounds)
            ui.set_long = stamp_call("owner", ui.set_long)
            ui.position = stamp_call("position", ui.position)
            root.geometry = stamp_call("geometry", root.geometry)
            root.deiconify = stamp_call("deiconify", root.deiconify)
            root.after(0, beat)
            root.after(0, start)
            root.mainloop()
            enforce(not errors and "stop" in points, "Tk failure " + str(errors))
            before = snapshots["start"]
            after = snapshots["seen"]
            result = dict(
                start=origin,
                points=points,
                beats=beats,
                log=log,
                host=delta(before[0], after[0]),
                helper=delta(before[1], after[1]),
                priority=[v["priority"] for v in before],
                status=[v["priority"] for v in snapshots["stop"]],
                attached=attached(),
            )
        finally:
            if elevated:
                process.SetPriorityClass(proc._handle, old_host)
                process.SetPriorityClass(myself, old_own)
            restored = (
                process.GetPriorityClass(myself) == old_own
                and process.GetPriorityClass(proc._handle) == old_host
            )
            picker.close()
            evt.SetEvent(release)
        result["restored"] = restored
        return result


def invoke(name, arm, host, n, stride, document, schedule):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env.update(
        SC2_ACCEL_CACHE=str(document.parent / "cache"),
        SC2_INSTALL=str(document.parent / "missing-game"),
        SC2_V11_LAB_SCHEDULE=schedule,
    )
    cmd = [
        sys._base_executable,
        "-I",
        "-B",
        "-X",
        "utf8",
        str(Path(__file__).resolve()),
        "--child",
        name,
        "--arm",
        arm,
        "--host",
        host,
        "--n",
        str(n),
        "--stride",
        str(stride),
        "--document",
        str(document),
    ]
    output = run_child(cmd, env, name, timeout_ms=45000)
    result = json.loads(output.strip().splitlines()[-1])
    enforce(result["arm"] == arm, "Mismatched arm")
    return result


def parser():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", nargs="?", type=Path)
    p.add_argument("--child")
    p.add_argument("--document", type=Path)
    p.add_argument("--arm", choices=ARM)
    p.add_argument("--host", choices=base.HOSTS, default="auto")
    p.add_argument("--n", type=int, default=20000)
    p.add_argument("--stride", type=int, default=10)
    p.add_argument("--schedule", choices=("boost", "normal"), default="boost")
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--arms", nargs="+", choices=ARM, default=list(ARM))
    p.add_argument("--check", action="store_true")
    return p


def summarize(row, host, n, stride, schedule):
    raw, hz, arm = row["control"], row["hz"], row["arm"]
    check_control(dict(arm=host, hz=hz, rows=[raw]), host, n, 0, [str(stride) + "x2"])
    data = calculate(raw, hz)
    points = row["points"]
    opening, seen, stop = (points[k] for k in ("open", "seen", "stop"))
    begin, ready = (raw[k] * 10**9 // hz - row["start"] for k in ("begin", "ready"))
    enforce(0 <= opening <= begin < ready <= seen <= stop, "Inconsistent clocks")
    attached = arm not in ("skip", "locate")
    enforce(row["attached"] == attached and attached == ("shown" in points), "Missing attachment")
    expected = [ABOVE, BELOW] if schedule == "boost" else [NORMAL, NORMAL]
    enforce(
        row["priority"] == row["status"] == expected and row["restored"],
        "Priority interval mismatch",
    )
    beats = [*row["beats"], stop]
    enforce(len(beats) > 1 and beats == sorted(beats), "Lost event loop")
    data.update(
        command=(ready - opening) / 1e6,
        lag=(seen - ready) / 1e6,
        helperReady=(stop - opening) / 1e6,
        worstBeat=max(b - a for a, b in zip(beats, beats[1:])) / 1e6,
    )
    if attached:
        data["shown"] = (points["shown"] - opening) / 1e6
        data["after"] = (points["shown"] - ready) / 1e6
    for target in ("host", "helper"):
        vals = row[target]
        data[target + "Cpu"] = (vals["kernel_ns"] + vals["user_ns"]) / 1e6
    phases = {k: [] for k in PHASES}
    for key, a, b in row["log"]:
        enforce(opening <= a <= b <= stop, "Bad event interval")
        phases[key].append((b - a) / 1e6)
    for k, v in phases.items():
        data[k + "Calls"] = len(v)
        data[k + "Max"] = max(v, default=0)
        data[k + "Total"] = sum(v)
    enforce(bool(phases["all"]), "No activity")
    enforce(bool(phases["locate"]) == (arm != "skip"), "Location count")
    enforce(bool(phases["probe"]) == (arm not in ("skip", "locate", "show", "live")), "Wrong probe")
    # The second poll can see the newly visible UI and legitimately change
    # owner from Text. A pre-existing anchor is guaranteed only on the first
    # poll taken before the other module is shown.
    for key in ("owner", "geometry", "deiconify", "position"):
        enforce(len(phases[key]) == len(phases["owner"]), "Mapping count " + key)
    enforce(not phases["owner"] or attached, "Unexpected owner change")
    enforce(not attached or arm == "live" or phases["owner"], "Initial mapping missing")
    data["remap"] = len(phases["owner"]) - int(attached and arm != "live")
    return data


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms, host, n, stride = meta["arms"], meta["host"], meta["n"], meta["stride"]
    enforce(len(rows) == meta["groups"] * len(arms), "Incomplete overlay study")
    samples = {k: [] for k in arms}
    for j, row in enumerate(rows):
        i, index = divmod(j, len(arms))
        arm = order(i, arms)[index]
        enforce(row["arm"] == arm and row["group"] == i, "Wrong order")
        samples[arm].append(summarize(row, host, n, stride, meta["schedule"]))
    stats = {
        arm: {k: group([v[k] for v in series]) for k in series[0]}
        for arm, series in samples.items()
    }
    paired = {}
    for i, a in enumerate(arms):
        for b in arms[i + 1 :]:
            changes = {}
            for fld in (
                "command",
                "ready",
                "beforeUse",
                "show",
                "afterUse",
                "helperReady",
                "cycles",
                "hostCpu",
                "helperCpu",
                "worstBeat",
                "lag",
                "allMax",
                "after",
                "shown",
            ):
                if fld not in stats[a] or fld not in stats[b]:
                    continue
                ds = [r[fld] - l[fld] for l, r in zip(samples[a], samples[b], strict=True)]
                changes[fld] = dict(
                    change=median(ds), wins=sum(d < 0 for d in ds), losses=sum(d > 0 for d in ds)
                )
            paired[a + "-" + b] = changes
    return dict(
        stats=stats,
        pairs=paired,
        busy=sum(bool(row["busy"]) for row in rows),
        host=host,
        groups=meta["groups"],
    )


def run(args):
    folder = args.folder
    if args.check:
        enforce(report(folder) == read(folder / "summary.json"), "Invalid summary")
        print("Verified", folder.name)
        return
    enforce(
        1 <= args.groups <= 48
        and 3 <= args.stride <= args.n <= 50000
        and len(set(args.arms)) == len(args.arms) >= 2,
        "Invalid options",
    )
    artifacts = [
        "bench_v11_overlay.py",
        "bench_v11_overlap.py",
        "bench_v11_gate.h",
        "bench_v11_shapes.cpp",
        "bench_v11_path_host.cpp",
        "catalog_dispatch.h",
        "catalog_batch.h",
        "model_picker.py",
        "modules.py",
        "picker_windows.py",
        "ui_delivery.py",
        ".work/" + base.HOSTS[args.host] + ".exe",
    ]
    sha = {Path(p).name: digest(ROOT / p) for p in artifacts}
    folder.mkdir(exist_ok=False, parents=True)
    exclusive(
        folder / "meta.json",
        dict(
            at=stamp(),
            schedule=args.schedule,
            host=args.host,
            n=args.n,
            stride=args.stride,
            arms=args.arms,
            groups=args.groups,
            sha=sha,
        ),
    )
    LAB.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=LAB) as tmp, isolated() as (_, d):
        doc = Path(tmp) / "Offline.SC2Map"
        doc.touch()
        with (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out:
            for i in range(args.groups):
                for arm in order(i, args.arms):
                    busy = other_work()
                    row = invoke(d, arm, args.host, args.n, args.stride, doc, args.schedule)
                    row.update(group=i, busy=sorted(set(busy) | set(other_work())))
                    out.write(json.dumps(row, separators=(",", ":")) + "\n")
                    out.flush()
                    summarize(row, args.host, args.n, args.stride, args.schedule)
                print(stamp(), i, flush=True)
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    args = parser().parse_args()
    if args.child:
        base.exercise = exercise
        base.child(args)
    else:
        run(args)
