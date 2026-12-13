"""Concurrent editor control and real saved-index tasks on an isolated Win32 desktop."""

import argparse
import json
import os
import shutil
import site
import subprocess as sp
import sys
import tempfile
import time
from pathlib import Path
from statistics import median

if __name__ == "__main__" and sys.flags.isolated:
    project = Path(__file__).resolve().parent
    sys.path.insert(0, str(project))
    site.addsitedir(str(project / ".venv/Lib/site-packages"))

import modules as win
from bench_primary_v10 import other_work
from bench_v11_events import LAB, ROOT, isolated
from bench_v11_panels import order
from bench_v11_shapes import FIELDS, calculate
from bench_v11_shapes import check as check_control
from bench_v11_trace import percentile, run_child
from bench_visible import desktop_name, digest
from v11_metrics import Counters, delta, process_times, times
from v11_series import enforce, exclusive, read, stamp

clock = time.perf_counter_ns
MAPS = {
    "small": "DustlineJunction.SC2Map",
    "large": "DangerZone.SC2Map",
    "third": "NightfallEvacuation.SC2Map",
}
# P = poll, R = prime read, I = model index, D = saved document index.
TASKS = dict(
    none="",
    poll="P",
    prime="R",
    index="I",
    document="D",
    both="ID",
    full="PRID",
    no_read="PID",
    no_poll="RID",
    no_models="PRD",
    no_saved="PRI",
    prepared="PRID",
    rested="PRID",
    after="PRID",
)
HOSTS = {"stock": "overlap10", "v10": "overlap10", "auto": "overlap11"}
SIGNALS = ("open", "ready", "release")


def relative(events, t0):
    return {k: [(t - t0) for t in values] for k, values in events.items()}


def exercise(proc, tid, signals, arm, document):
    import tkinter as tk

    import win32api
    import win32event as evt

    import core
    import launch_cache
    import model_picker as model

    enforce(
        core.CACHE.resolve().is_relative_to(LAB.resolve())
        and core.GAME.resolve().is_relative_to(LAB.resolve())
        and not core.GAME.exists(),
        "Use only an isolated local cache and a nonexistent install path",
    )
    started, ready, release = signals
    log = {}

    def mark(event, **kw):
        log.setdefault(event, []).append(clock())

    model.record = mark
    root = tk.Tk()
    root.withdraw()
    errors = []

    def on_error(kind, value, trace):
        errors.append(kind.__name__ + " " + str(value)[-92:])
        root.quit()

    root.report_callback_exception = on_error
    features = TASKS[arm]

    class Picker(model.Picker):
        def poll(self):
            mark("poll-start")
            super().poll()
            mark("poll-end")

        def prepare_saved(self, key):
            mark("saved-start")
            result = super().prepare_saved(key)
            mark("saved-end")
            return result

    picker = Picker(root, proc.pid, document, document.name, private=True)
    root.after_cancel(picker.timer)
    picker.process = int(proc._handle)
    # This fixture schedules both jobs explicitly so changing polling never
    # changes the set of measured jobs. No simulated keystrokes or injection.
    picker.plan = "early" if "I" in features else "off"
    picker.prepared_for = 1
    win.kernel.WaitForSingleObject.argtypes = [model.w.HANDLE, model.w.DWORD]
    host_created = times(process_times, int(proc._handle))[0]
    own = int(win32api.GetCurrentProcess())
    own_created = times(process_times, own)[0]
    myself = Counters(own, os.getpid(), own_created, win.kernel.GetCurrentThreadId())
    host = Counters(proc._handle, proc.pid, host_created, tid)
    t0 = clock()
    state = {}
    costs = {}

    def snapshot(key):
        costs[key] = (host.sample(t0), myself.sample(t0))

    def go():
        enforce("open" not in log, "Duplicate start")
        snapshot("open")
        mark("open")
        evt.SetEvent(started)

    def work():
        mark("work")
        if "R" in features:
            future = launch_cache.prime(document, log=mark)
            enforce(future is not None, "Prime not scheduled")
            state["prime"] = future
            future.add_done_callback(lambda future: mark("prime-done"))
        if "I" in features:
            picker.index()
            enforce(picker.index_job is not None, "Missing index job")
            state["model"] = picker.index_job
        if "D" in features:
            if picker.signature is None:
                picker.signature = picker.source_signature()
            picker.prepared_for = picker.version
            state["saved"] = picker.finder.submit(
                picker.prepare_saved, (picker.signature, picker.version)
            )
        if "P" in features:
            picker.poll()
        mark("scheduled")

    def start():
        snapshot("start")
        if arm not in ("prepared", "rested"):
            go()
        if arm != "after":
            work()
        root.after(5, check)

    def check():
        enforce(
            proc.poll() is None and clock() - t0 < 45_000_000_000, "Host disappeared or timed out"
        )
        if "seen" not in log and evt.WaitForSingleObject(ready, 0) == 0:
            mark("seen")
            snapshot("seen")
            if arm == "after":
                work()
        if "scheduled" in log and "end" not in log and all(f.done() for f in state.values()):
            for f in state.values():
                f.result()
            if "I" in features:
                enforce(
                    "index-complete" in log, "Model indexing failed " + str(picker.status)[-100:]
                )
            mark("end")
            if arm == "prepared":
                go()
            if arm == "rested":
                root.after(350, go)
        if "seen" in log and "end" in log:
            picker._deliver()
            snapshot("stop")
            root.quit()
        else:
            root.after(5, check)

    try:
        root.after(0, start)
        root.mainloop()
        enforce(not errors and "stop" in costs, "Tk failure " + str(errors))
        summary = {}
        for name, (a, b) in dict(overlap=("open", "seen"), overall=("start", "stop")).items():
            summary[name] = {
                k: delta(costs[a][j], costs[b][j]) for j, k in enumerate(("host", "helper"))
            }
        summary["peak"] = {
            k: costs["stop"][j]["peak_rss"] for j, k in enumerate(("host", "helper"))
        }
        summary["priority"] = costs["open"][0]["priority"]
        return dict(
            start=t0,
            times=relative(log, t0),
            costs=summary,
            locates=picker.locates,
            modelRows=sum(len(rows) for rows, _ in picker.blocks),
            savedRows=len(picker.map_library.rows) if picker.map_library else 0,
            primed=bool(state.get("prime") and state["prime"].result()[0]),
        )
    finally:
        host.close()
        myself.close()
        picker.close()
        evt.SetEvent(release)


def child(args):
    import win32api
    import win32event as evt

    desk = args.child
    tid = win.kernel.GetCurrentThreadId()
    enforce(
        sys.flags.isolated
        and desk.startswith("SC2V11-Lab-")
        and desktop_name(win.thread_desk(tid)) == desk,
        "Private controller required",
    )
    print(f"{os.getpid()},{tid},test", flush=True)
    signals = []
    for key in SIGNALS:
        event = evt.CreateEvent(None, True, False, "Local\\" + desk + "-" + key)
        enforce(win32api.GetLastError() != 183, "Signal already exists")
        signals.append(event)
    document = Path(args.document).resolve(strict=True)
    enforce(
        document.is_relative_to(LAB.resolve()) and document.name == "Offline.SC2Map",
        "A private working copy is required",
    )
    executable = ROOT / ".work" / (HOSTS[args.host] + ".exe")
    env = dict(os.environ)
    env.update(
        SC2_ACCEL_CATALOG="1",
        SC2_V11_TREE_FORWARD="1",
        SC2_V11_TREE_ACTIVE="1",
        SC2_V11_WAIT_ROWS="1",
        SC2_V11_TREE_BATCH="1",
        SC2_V11_TREE_SHAPE="1",
    )
    cmd = [
        str(executable),
        desk,
        str(args.n),
        str(int(args.host != "stock")),
        "0",
        str(args.stride),
        "2",
    ]
    with sp.Popen(
        cmd, env=env, stdin=sp.DEVNULL, stdout=sp.PIPE, creationflags=sp.CREATE_NO_WINDOW
    ) as p:
        try:
            proc, owner, hz = map(int, p.stdout.readline().split(b","))
            enforce(proc == p.pid and owner and hz > 0, "Invalid process")
            results = exercise(p, owner, signals, args.arm, document)
            raw = dict(
                zip(FIELDS + ["adjusted"], map(int, p.stdout.readline().split()), strict=True)
            )
            enforce(p.wait(5) == 0 and not p.stdout.read(), "Incomplete exit")
        finally:
            if p.poll() is None:
                p.terminate()
            for signal in signals:
                signal.Close()
    results.update(arm=args.arm, hz=hz, control=raw)
    print(json.dumps(results, separators=(",", ":")))


def invoke(name, arm, host, n, stride, document, cache):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
    env.update(SC2_ACCEL_CACHE=str(cache), SC2_INSTALL=str(document.parent / "missing-game"))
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
    output = run_child(cmd, env, name, timeout_ms=65000)
    result = json.loads(output.strip().splitlines()[-1])
    enforce(result["arm"] == arm, "Mismatched arm")
    return result


def summarize(row, host, n, stride):
    raw, hz, arm = row["control"], row["hz"], row["arm"]
    check_control(dict(arm=host, hz=hz, rows=[raw]), host, n, 0, [str(stride) + "x2"])
    data = calculate(raw, hz)
    times = row["times"]
    start = row["start"]

    def at(event):
        enforce(len(times[event]) == 1, "Unexpected event count for " + event)
        return times[event][0]

    def point(key):
        return raw[key] * 10**9 // hz - start

    opening, seen = at("open"), at("seen")
    end, work = at("end"), at("work")
    enforce(
        0 <= opening <= point("begin") < point("ready") <= seen
        and 0 <= work <= at("scheduled") <= end,
        "Invalid phase boundaries",
    )
    if arm in ("prepared", "rested"):
        enforce(end <= opening, "Late preparation")
    elif arm == "after":
        enforce(work >= seen, "Premature work")
    else:
        enforce(work >= opening, "Non-overlap")
    data.update(
        command=(point("ready") - opening) / 1e6,
        beginLag=(point("begin") - opening) / 1e6,
        observeLag=(seen - point("ready")) / 1e6,
        scheduled=(at("scheduled") - work) / 1e6,
        helperDone=(end - work) / 1e6,
        combined=max(point("ready"), end) / 1e6,
        count=row["locates"],
        models=row["modelRows"],
        saved=row["savedRows"],
        helperPeak=row["costs"]["peak"]["helper"],
    )
    tasks = TASKS[arm]
    enforce(bool(row["locates"]) == ("P" in tasks), "Unexpected poll count")
    enforce(bool(row["primed"]) <= ("R" in tasks), "Unexpected read")
    for key, first, last, label in [
        ("P", "poll-start", "poll-end", "poll"),
        ("R", "file-read-begin", "file-read-end", "prime"),
        ("I", "index-start", "index-complete", "model"),
        ("D", "saved-start", "saved-end", "document"),
    ]:
        begins, ends = times.get(first, []), times.get(last, [])
        enforce(
            len(begins) == len(ends) and all(work <= a <= b for a, b in zip(begins, ends)),
            "Timing " + label,
        )
        required = key in tasks and (key != "R" or row["primed"])
        enforce(bool(begins) == required and (key == "P" or len(ends) <= 1), "Event count " + label)
        if key == "P":
            enforce(len(begins) == row["locates"], "Skipped poll")
        data[label + "Cost"] = sum(b - a for a, b in zip(begins, ends)) / 1e6
        data[label + "Overlap"] = (
            sum(max(0, min(point("ready"), b) - max(opening, a)) for a, b in zip(begins, ends))
            / 1e6
        )
        data[label + "End"] = (ends[-1] - opening) / 1e6 if ends else 0
    for target in ("host", "helper"):
        vals = row["costs"]["overlap"][target]
        data[target + "Cpu"] = (vals["kernel_ns"] + vals["user_ns"]) / 1e6
        data[target + "Read"] = vals["read_bytes"]
        data[target + "Window"] = vals["elapsed_ns"] / 1e6
        total = row["costs"]["overall"][target]
        data[target + "TotalCpu"] = (total["kernel_ns"] + total["user_ns"]) / 1e6
        data[target + "TotalRead"] = total["read_bytes"]
        data[target + "TotalWrite"] = total["write_bytes"]
    return data


def parser():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", nargs="?", type=Path)
    p.add_argument("--child")
    p.add_argument("--document", type=Path)
    p.add_argument("--arm", choices=TASKS)
    p.add_argument("--host", choices=HOSTS, default="auto")
    p.add_argument("--n", type=int, default=20000)
    p.add_argument("--stride", type=int, default=10)
    p.add_argument("--map", choices=MAPS, default="small")
    p.add_argument("--groups", type=int, default=8)
    p.add_argument("--arms", nargs="+", choices=TASKS, default=list(TASKS))
    p.add_argument("--check", action="store_true")
    return p


def group(values):
    return dict(n=len(values), median=median(values), p95=percentile(values), maximum=max(values))


def report(folder):
    meta = read(folder / "meta.json")
    rows = [json.loads(line) for line in (folder / "raw.jsonl").read_text("utf8").splitlines()]
    arms, host, n, stride = meta["arms"], meta["host"], meta["n"], meta["stride"]
    enforce(
        len(rows) == meta["groups"] * len(arms)
        and read(folder / "integrity.json") == dict(source=True, copy=True, sha=meta["mapSHA"]),
        "Incomplete run",
    )
    samples = {k: [] for k in arms}
    counts = {"D": set(), "I": set()}
    for j, row in enumerate(rows):
        i, index = divmod(j, len(arms))
        arm = order(i, arms)[index]
        enforce(row["arm"] == arm and row["group"] == i, "Wrong order")
        metrics = summarize(row, host, n, stride)
        for task, key in [("D", "saved"), ("I", "models")]:
            if task in TASKS[arm]:
                counts[task].add(metrics[key])
            else:
                enforce(not metrics[key], "Spurious output")
        samples[arm].append(metrics)
    enforce(all(len(v) <= 1 for v in counts.values()), "Index contents differ")
    stats = {
        arm: {k: group([v[k] for v in series]) for k in series[0]}
        for arm, series in samples.items()
    }
    paired = {}
    for i, a in enumerate(arms):
        for b in arms[i + 1 :]:
            changes = {}
            for field in (
                "command",
                "ready",
                "beforeUse",
                "show",
                "afterUse",
                "combined",
                "cycles",
                "hostCpu",
                "helperCpu",
                "helperRead",
                "helperPeak",
                "modelEnd",
                "documentEnd",
                "primeEnd",
            ):
                ds = [r[field] - l[field] for l, r in zip(samples[a], samples[b], strict=True)]
                changes[field] = dict(
                    change=median(ds), wins=sum(d < 0 for d in ds), losses=sum(d > 0 for d in ds)
                )
            paired[a + "-" + b] = changes
    return dict(
        stats=stats,
        pairs=paired,
        primed=sum(row["primed"] for row in rows),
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
    import archive
    import native

    enforce(
        1 <= args.groups <= 48
        and 3 <= args.stride <= args.n <= 50000
        and len(set(args.arms)) == len(args.arms) >= 2,
        "Invalid options",
    )
    source = ROOT.parent / ".work/fixtures" / MAPS[args.map]
    original = digest(source)
    artifacts = [
        "bench_v11_overlap.py",
        "bench_v11_gate.h",
        "bench_v11_shapes.cpp",
        "bench_v11_path_host.cpp",
        "catalog_dispatch.h",
        "catalog_batch.h",
        "model_picker.py",
        "model_catalog.py",
        "launch_cache.py",
        "core.py",
        "native.py",
        "workload.py",
        "ui_delivery.py",
        ".work/" + HOSTS[args.host] + ".exe",
    ]
    sha = {Path(p).name: digest(ROOT / p) for p in artifacts}
    sha.update(StormLib=digest(Path(archive.library()._name)), native=digest(native.DLL))
    folder.mkdir(exist_ok=False, parents=True)
    exclusive(
        folder / "meta.json",
        dict(
            at=stamp(),
            map=args.map,
            mapSHA=original,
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
        shutil.copy2(source, doc)
        enforce(digest(doc) == original, "Copy integrity")
        with (folder / "raw.jsonl").open("x", encoding="utf8", newline="\n") as out:
            for i in range(args.groups):
                for arm in order(i, args.arms):
                    busy = other_work()
                    with tempfile.TemporaryDirectory(dir=tmp) as cache:
                        row = invoke(d, arm, args.host, args.n, args.stride, doc, Path(cache))
                    row.update(group=i, busy=sorted(set(busy) | set(other_work())))
                    out.write(json.dumps(row, separators=(",", ":")) + "\n")
                    out.flush()
                    summarize(row, args.host, args.n, args.stride)
                print(stamp(), i, flush=True)
        exclusive(
            folder / "integrity.json",
            dict(source=digest(source) == original, copy=digest(doc) == original, sha=original),
        )
    exclusive(folder / "summary.json", report(folder))


if __name__ == "__main__":
    args = parser().parse_args()
    if args.child:
        child(args)
    else:
        run(args)
