"""Verify the observer against a private, instrumented Win32 control. No game or editor."""

import argparse
import csv
import ctypes as c
import json
import os
import subprocess as sp
import time
import uuid
from contextlib import contextmanager
from ctypes import wintypes as w
from pathlib import Path

import win32event as waits
import win32job as jobs
import win32process as proc

import modules as win
from bench_primary_v10 import prepare_job
from bench_visible import desktop_name
from counters import snapshot
from v11_readiness import Attempt, Evidence, InvalidRun, Route
from v11_watch import Clock, EventStream, WindowView, identity

ROOT = Path(__file__).resolve().parent
LAB = ROOT / ".work/v11-events"
_create = win.api(
    "CreateDesktopW", w.HANDLE, w.LPCWSTR, w.LPCWSTR, c.c_void_p, w.DWORD, w.DWORD, c.c_void_p
)
COMMANDS = ("open", "dismiss", "recycle", "resume", "stow", "done", "pulse")


def need(condition, message):
    if not condition:
        raise InvalidRun(message)


@contextmanager
def isolated():
    """Private desktop for our owned CPU-only Win32 controls. Never switch user input."""
    name = "SC2V11-Lab-" + uuid.uuid4().hex
    original = win.thread_desk(win.kernel.GetCurrentThreadId())
    d = _create(name, None, None, 0, 0x10000000, None)
    need(d, "Cannot create test desktop")
    try:
        need(win.set_desk(d), "Cannot enter isolated test desktop")
        need(desktop_name(d) == name, "Unexpected test desktop")
        yield d, name
    finally:
        if win.thread_desk(win.kernel.GetCurrentThreadId()) != original:
            need(win.set_desk(original), "Cannot restore original desktop")
        need(win.close_desk(d), "Cannot close private desktop")


class Fixture:
    def __init__(self, process, pid, ready, path):
        self.pid = pid
        self.process = process
        self.path = path
        self.ready = ready
        self.wait()
        keys = (path / "host.txt").read_text("ascii").split()
        self.hwnd, self.hz = map(int, keys)
        info = snapshot(pid)
        need(info, "Fixture process missing")
        self.created = info["created"]
        self.check()

    def check(self):
        need(
            waits.WaitForSingleObject(self.process, 0) == waits.WAIT_TIMEOUT,
            "Unexpected exit of fixture process",
        )
        need(identity(self.hwnd)[1] == self.pid, "Controller owner mismatch")

    def wait(self):
        what = waits.WaitForMultipleObjects((self.ready, self.process), False, 5000)
        if what == 1:
            raise InvalidRun("Fixture exit %d" % proc.GetExitCodeProcess(self.process))
        need(what == 0, "Fixture timeout")

    def post(self, operation, wparam=0, lparam=0):
        self.check()
        tick = Clock()
        need(
            win.post(self.hwnd, 0x8000 + 10 + COMMANDS.index(operation), wparam, lparam),
            "Fixture command failed",
        )
        return tick

    def markers(self):
        with (self.path / "truth.csv").open("r", encoding="ascii", newline="") as src:
            return [
                (int(x["round"]), x["event"], int(x["qpc"]) * 10**9 // self.hz, int(x["value"]))
                for x in csv.DictReader(src)
            ]


@contextmanager
def launch(desk_name, path):
    exe = ROOT / ".work/fixture11.exe"
    need(exe.is_file(), "Compile the fixture using compile-v10.cmd first")
    path.mkdir(parents=True, exist_ok=False)
    argv = [str(exe), desk_name, str(path / "truth.csv"), str(path / "host.txt")]
    event = waits.CreateEvent(None, False, False, desk_name + "-ready")
    job = prepare_job()
    handle = None
    try:
        si = proc.STARTUPINFO()
        si.lpDesktop = "WinSta0\\" + desk_name
        env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
        handle, thread, pid, _ = proc.CreateProcess(
            str(exe),
            sp.list2cmdline(argv),
            None,
            None,
            False,
            sp.CREATE_NO_WINDOW | proc.CREATE_SUSPENDED,
            env,
            str(path),
            si,
        )
        try:
            try:
                jobs.AssignProcessToJobObject(job, handle)
            except Exception:
                proc.TerminateProcess(handle, 1)
                raise
            need(jobs.IsProcessInJob(handle, job), "Wrong job")
            need(Path(proc.GetModuleFileNameEx(handle, 0)).samefile(exe), "Wrong executable")
            proc.ResumeThread(thread)
        finally:
            thread.Close()
        fixture = Fixture(handle, pid, event, path)
        fixture.job = job
        yield fixture
        fixture.post("done")
        need(waits.WaitForSingleObject(handle, 3000) == 0, "Exit timeout")
        need(proc.GetExitCodeProcess(handle) == 0, "Error closing fixture")
    finally:
        job.Close()
        if handle:
            waits.WaitForSingleObject(handle, 2000)
            handle.Close()
        event.Close()


def tree_query(stream, key, msg, wp=0, lp=0):
    """Integer-only queries on our own fixture after reply. Never accept arbitrary messages."""
    need(msg in (0x1105, 0x110A, 0x110B) and stream.same(key), "Invalid test query")
    value = c.c_size_t()
    need(win.send_timeout(key.hwnd, msg, wp, lp, 2, 100, c.byref(value)), "Tree response timeout")
    need(stream.same(key), "Window replaced during test query")
    return value.value


def one_control(found, role, number):
    exact = [k for k in found if k.role == role and k.number == number]
    need(len(exact) == 1, "Absent or ambiguous " + role)
    return exact[0]


def check_action(view, owner, origin, expected_count, delay, route=Route.OPEN, reference=None):
    run = Attempt(
        owner=owner,
        document="Synthetic.SC2Map",
        module="UI",
        route=route,
        start=origin,
        reference=reference,
        empty_ok=not expected_count,
    )
    stage = 0
    selected = None
    control = None
    stream = view.stream
    while Clock() - origin < 45_000_000_000:
        f = run.snapshot(view.collect())
        if f:
            tick, ok = view.probe(f)
            if run.response(tick, f, ok):
                controls = view.children(f)
                tree = one_control(controls, "tree", 18)
                detail = one_control(controls, "label", 470)
                loaded = one_control(controls, "label", 471)
                # A deferred fill can begin just after a successful WM_NULL.
                # Wait for the independent content marker before a synchronous query.
                if not loaded.enabled:
                    if delay:
                        time.sleep(delay)
                    continue
                count = tree_query(stream, tree.key, 0x1105)
                proof = Evidence(
                    Clock(),
                    f.window,
                    tree.key,
                    f.document,
                    "UI",
                    tree.visible,
                    tree.enabled,
                    loaded.enabled and count == expected_count,
                    not count,
                )
                if stage == 0:
                    if run.inspect(proof):
                        control = tree.key
                        if count:
                            selected = tree_query(stream, tree.key, 0x110A)
                            need(selected, "No root item")
                            need(
                                view.still_matches(f), "Frame changed before selecting fixture row"
                            )
                            run.action(Clock(), f.window, tree.key)
                            need(
                                tree_query(stream, tree.key, 0x110B, 9, selected),
                                "Selection failed",
                            )
                            stage = 1
                        else:
                            stage = 2
                elif stage == 1:
                    caret = tree_query(stream, tree.key, 0x110A, 9)
                    proof = Evidence(
                        Clock(),
                        f.window,
                        tree.key,
                        f.document,
                        "UI",
                        tree.visible,
                        tree.enabled,
                        loaded.enabled and count == expected_count,
                        not count,
                    )
                    if run.result(proof, selection=caret == selected, dependent=detail.enabled):
                        break
                elif run.inspect(proof) and run.report()["confirmed"]:
                    break
        if delay:
            time.sleep(delay)
    else:
        raise InvalidRun("Fixture did not become usable")
    need(control is not None, "No verified control")
    stream.pump()
    out = run.report()
    out["frame_events"] = stream.offsets(run.frame, origin)
    out["tree_events"] = stream.offsets(control, origin)
    need(out["verified"] == bool(expected_count), "Wrong result")
    return out, run.frame


def validate(samples, marks):
    """Every external proof should follow its corresponding in-process event."""
    rows = {}
    for index, name, stamp, value in marks:
        row = rows.setdefault(index, {})
        row.setdefault(name, []).append((stamp, value))
    need(len(rows) == len(samples), "Missing fixture samples")
    for number, sample in enumerate(samples, 1):
        inside = rows[number]
        origin = sample.pop("_origin")
        observed = sample["offset_ns"]
        ticks = {k: values[0][0] - origin for k, values in inside.items()}
        need(
            0 <= ticks["command"] <= ticks["created"] <= ticks["show-return"],
            "Invalid module timeline",
        )
        need(ticks["null"] <= observed["reply"], "Reply before WM_NULL")
        need(ticks["fill-end"] <= observed["content"], "False content readiness")
        need(ticks["count-external"] >= observed["reply"], "Probe influenced first reply")
        need(inside["fill-end"][0][1] == sample["n"], "Wrong content size")
        if sample["n"]:
            need(ticks["select-external"] >= observed["action"], "Wrong selection origin")
            need(ticks["dependent-ready"] <= observed["verified"], "Premature first-action proof")
        sample["inside_ns"] = ticks
        sample["observed_reply_cost_ns"] = observed["reply"] - ticks["null"]
        sample["content_lag_ns"] = observed["content"] - ticks["fill-end"]
        sample["tree_counts"] = inside["total-queries"][-1][1]
    return samples


def run(args):
    samples = []
    path = LAB / uuid.uuid4().hex
    print("Fixture", path.name, flush=True)
    with isolated() as (desk, name), launch(name, path) as app:
        with EventStream(app.pid, app.created, capacity=args.capacity, mode=args.mode) as stream:
            view = WindowView(stream, desk)
            for cycle in range(args.cycles):
                for scenario in args.scenarios:
                    app.check()
                    stream.pump()
                    n = args.n
                    origin = app.post("open", scenario, n)
                    result, frame = check_action(
                        view, stream.windows.owner, origin, n, args.pause_ms / 1000
                    )
                    result.update(_origin=origin, n=n, cycle=cycle, scenario=scenario)
                    app.post("dismiss")
                    app.wait()
                    stream.pump()
                    samples.append(result)
            stream.confirm()
            stats = view.summary()
    marks = app.markers()
    rows = validate(samples, marks)
    report = dict(observer=stats, samples=rows)
    if args.save:
        with args.save.open("x", encoding="utf8", newline="\n") as f:
            json.dump(report, f, indent=2)
            f.write("\n")
    print("Samples", len(rows), stats)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cycles", type=int, default=1)
    parser.add_argument(
        "--scenarios", nargs="+", type=int, choices=range(7), default=list(range(6))
    )
    parser.add_argument("--n", type=int, default=1000)
    parser.add_argument("--pause-ms", type=float, default=2)
    parser.add_argument("--capacity", type=int, default=16384)
    parser.add_argument("--mode", choices=("full", "poll", "creation", "presence"), default="full")
    parser.add_argument("--save", type=Path)
    opt = parser.parse_args()
    if not (0 <= opt.n <= 50000 and 0 <= opt.pause_ms <= 100 and 1 <= opt.cycles <= 200):
        parser.error("Out of range")
    run(opt)
