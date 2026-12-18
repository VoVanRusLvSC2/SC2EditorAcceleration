"""Read CPU counters for one owned Editor during an isolated module opening."""

import ctypes as c
from ctypes import wintypes as w
from contextlib import contextmanager
import threading
import time

kernel = c.WinDLL("kernel32", use_last_error=True)


def api(name, result, *args):
    fn = getattr(kernel, name)
    fn.restype = result
    fn.argtypes = args
    return fn


class ThreadEntry(c.Structure):
    _fields_ = [
        ("size", w.DWORD), ("usage", w.DWORD), ("tid", w.DWORD), ("pid", w.DWORD),
        ("priority", w.LONG), ("delta", w.LONG), ("flags", w.DWORD),
    ]


snapshot_threads = api("CreateToolhelp32Snapshot", w.HANDLE, w.DWORD, w.DWORD)
first_thread = api("Thread32First", w.BOOL, w.HANDLE, c.POINTER(ThreadEntry))
next_thread = api("Thread32Next", w.BOOL, w.HANDLE, c.POINTER(ThreadEntry))
open_thread = api("OpenThread", w.HANDLE, w.DWORD, w.BOOL, w.DWORD)
thread_pid = api("GetProcessIdOfThread", w.DWORD, w.HANDLE)
close = api("CloseHandle", w.BOOL, w.HANDLE)
time_fields = [c.POINTER(w.FILETIME)] * 4
get_thread_times = api("GetThreadTimes", w.BOOL, w.HANDLE, *time_fields)
get_process_times = api("GetProcessTimes", w.BOOL, w.HANDLE, *time_fields)


def times(handle, read_times):
    fields = [w.FILETIME() for _ in range(4)]
    if not read_times(handle, *(c.byref(t) for t in fields)):
        return None
    created, _, kernel_time, user_time = [(t.dwHighDateTime << 32) | t.dwLowDateTime for t in fields]
    return created, (kernel_time + user_time) / 10_000_000


def threads(pid):
    catalog = snapshot_threads(4, 0)  # TH32CS_SNAPTHREAD
    if catalog == c.c_void_p(-1).value:
        raise c.WinError(c.get_last_error())
    rows = {}
    try:
        entry = ThreadEntry()
        entry.size = c.sizeof(entry)
        more = first_thread(catalog, c.byref(entry))
        while more:
            if entry.pid == pid:
                thread = open_thread(0x0800, False, entry.tid)  # THREAD_QUERY_LIMITED_INFORMATION
                if thread:
                    try:
                        if thread_pid(thread) == pid:
                            result = times(thread, get_thread_times)
                            if result:
                                rows[entry.tid, result[0]] = result[1]
                    finally:
                        close(thread)
            more = next_thread(catalog, c.byref(entry))
        return rows
    finally:
        close(catalog)


@contextmanager
def profile_open_cpu(pid, handle, report):
    started_filetime = time.time_ns() // 100 + 116444736000000000
    before = threads(pid)
    stop = threading.Event()
    points = []

    def sample():
        value = times(handle, get_process_times)
        if value:
            points.append((time.perf_counter(), value[1]))

    def run():
        while not stop.wait(0.25):
            sample()

    sample()
    worker = threading.Thread(target=run, name="Editor CPU sampler", daemon=True)
    worker.start()
    try:
        yield
    finally:
        stop.set()
        worker.join()
        sample()
        after = threads(pid)
        active = sorted(((cpu - before.get(key, 0), key[0]) for key, cpu in after.items()
                         if (key in before or key[1] >= started_filetime) and cpu > before.get(key, 0)), reverse=True)
        intervals = [(b[1] - a[1]) / (b[0] - a[0]) for a, b in zip(points, points[1:])
                     if b[0] - a[0] >= 0.1]
        report.update(sampleSeconds=0.25, samples=len(intervals), peakEquivalentCores=max(intervals, default=None),
                      intervalsOverOneCore=sum(v > 1 for v in intervals),
                      observedActiveThreads=len(active), threadsGoneBeforeEnd=len(before.keys() - after.keys()),
                      busiestThreads=[{"tid": tid, "cpuSeconds": dt} for dt, tid in active[:8]])
