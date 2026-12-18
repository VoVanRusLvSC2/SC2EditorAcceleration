"""Resource snapshots for a supervised job. No enumeration of unrelated modules."""

import ctypes as c
import sys
import time
from contextlib import ExitStack
from ctypes import wintypes as w
from dataclasses import asdict
from pathlib import Path

import win32api
import win32event
import win32job
import win32process

from v11_clock import Anchor
from v11_metrics import Counters, api, delta, process_times, times
from v11_series import enforce

_clock = time.perf_counter_ns
_sys = c.WinDLL("kernel32", use_last_error=True)
_pointer = c.POINTER(c.c_ulonglong)
system_times = api(_sys, "GetSystemTimes", w.BOOL, _pointer, _pointer, _pointer)


class Power(c.Structure):
    _fields_ = [
        ("ac", w.BYTE),
        ("flag", w.BYTE),
        ("percent", w.BYTE),
        ("saver", w.BYTE),
        ("life", w.DWORD),
        ("total", w.DWORD),
    ]


_power = api(_sys, "GetSystemPowerStatus", w.BOOL, c.POINTER(Power))


def power():
    p = Power()
    return dict(ac=p.ac, saver=p.saver) if _power(c.byref(p)) else None


def system_sample():
    vals = [c.c_ulonglong() for _ in range(3)]
    enforce(system_times(*(c.byref(x) for x in vals)), "System counters unavailable")
    return dict(zip(("idle", "kernel_including_idle", "user"), (x.value for x in vals)))


def busy_percent(a, b):
    idle = b["idle"] - a["idle"]
    total = sum(b[key] - a[key] for key in ["kernel_including_idle", "user"])
    if total <= 0 or not 0 <= idle <= total:
        return None
    return (total - idle) * 100 / total


def running(handle):
    return win32event.WaitForSingleObject(handle, 0) == win32event.WAIT_TIMEOUT


def process_path(handle):
    return Path(win32process.GetModuleFileNameEx(handle, 0))


def job_info(job):
    v = win32job.QueryInformationJobObject(job, win32job.JobObjectBasicAndIoAccountingInformation)
    return dict(
        active=v["BasicInfo"]["ActiveProcesses"],
        total=v["BasicInfo"]["TotalProcesses"],
        read=v["IoInfo"]["ReadTransferCount"],
        write=v["IoInfo"]["WriteTransferCount"],
    )


class Session:
    def __init__(self, job, editor, pid, created, tid, origin):
        enforce(win32job.IsProcessInJob(editor, job) and running(editor), "Editor outside job")
        self.job = job
        self.origin = origin
        self.pid = pid
        self.tid = tid
        self.stack = ExitStack()
        self.editor = self.stack.enter_context(Counters(editor, pid, created, tid))
        self.helper = None
        self.history = []
        self.flags = {}

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.stack.close()

    def find_helper(self):
        if self.helper:
            return
        candidates = []
        with ExitStack() as pending:
            for pid in win32job.QueryInformationJobObject(
                self.job, win32job.JobObjectBasicProcessIdList
            ):
                if pid == self.pid:
                    continue
                try:
                    handle = win32api.OpenProcess(0x100000 | 0x0400 | 0x0010, False, pid)
                    pending.callback(handle.Close)
                    if not win32job.IsProcessInJob(handle, self.job) or not running(handle):
                        continue
                    if process_path(handle).name.casefold() not in ("pythonw.exe", "python.exe"):
                        continue
                    if process_path(handle).parent.resolve() != Path(sys.base_prefix).resolve():
                        continue
                    created = times(process_times, int(handle))[0]
                    candidates.append((handle, pid, created))
                except (OSError, win32api.error):
                    continue
            if len(candidates) == 1:
                handle, pid, created = candidates[0]
                self.stack.enter_context(pending.pop_all())
                self.helper = self.stack.enter_context(Counters(handle, pid, created))
                self.flags["helper_verified"] = True
            elif len(candidates) > 1:
                self.flags["ambiguous_helper"] = True

    def sample(self, name, frame=None):
        start = _clock()
        if frame is not None:
            enforce(
                frame.window.thread == self.tid and frame.window.pid == self.pid,
                "Unexpected module GUI thread",
            )
        row = dict(marker=name, at_ns=start - self.origin, editor=self.editor.sample(self.origin))
        if self.helper:
            row["helper"] = self.helper.sample(self.origin)
        row.update(machine=system_sample(), job=job_info(self.job))
        if name != "periodic":
            row.update(anchor=asdict(Anchor.capture(self.origin)), power=power())
        row["overhead_ns"] = _clock() - start
        self.history.append(row)
        return len(self.history) - 1

    def diff(self, first, last):
        a, b = self.history[first], self.history[last]
        changes = dict(system_busy_pct=busy_percent(a["machine"], b["machine"]))
        for key in ("editor", "helper"):
            if key in a and key in b:
                changes[key] = delta(a[key], b[key])
        return changes

    def emit(self):
        return dict(samples=self.history, summary=self.flags)
