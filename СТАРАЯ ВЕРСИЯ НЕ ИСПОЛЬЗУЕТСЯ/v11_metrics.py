"""Read-only process and UI-thread counters sampled at phase boundaries in the lab."""

import ctypes as c
from ctypes import wintypes as w
from time import perf_counter_ns

from counters import IoCounters, Memory
from v11_readiness import InvalidRun


class MemoryEx(Memory):
    _fields_ = [("privateUsage", c.c_size_t)]


_k = c.WinDLL("kernel32", use_last_error=True)
_u = c.WinDLL("user32", use_last_error=True)
U64 = c.c_ulonglong
P64 = c.POINTER(U64)


def api(library, name, result, *args):
    fn = getattr(library, name)
    fn.restype = result
    fn.argtypes = args
    return fn


open_thread = api(_k, "OpenThread", w.HANDLE, w.DWORD, w.BOOL, w.DWORD)
process_of = api(_k, "GetProcessIdOfThread", w.DWORD, w.HANDLE)
identity = api(_k, "GetProcessId", w.DWORD, w.HANDLE)
priority = api(_k, "GetPriorityClass", w.DWORD, w.HANDLE)
thread_priority = api(_k, "GetThreadPriority", c.c_int, w.HANDLE)
process_times = api(_k, "GetProcessTimes", w.BOOL, w.HANDLE, P64, P64, P64, P64)
thread_times = api(_k, "GetThreadTimes", w.BOOL, w.HANDLE, P64, P64, P64, P64)
cycles = api(_k, "QueryThreadCycleTime", w.BOOL, w.HANDLE, P64)
mem_info = api(_k, "K32GetProcessMemoryInfo", w.BOOL, w.HANDLE, c.POINTER(MemoryEx), w.DWORD)
gui_count = api(_u, "GetGuiResources", w.DWORD, w.HANDLE, w.DWORD)
handle_count = api(_k, "GetProcessHandleCount", w.BOOL, w.HANDLE, c.POINTER(w.DWORD))
io = api(_k, "GetProcessIoCounters", w.BOOL, w.HANDLE, c.POINTER(IoCounters))
close = api(_k, "CloseHandle", w.BOOL, w.HANDLE)


def times(reader, handle):
    fields = [U64() for _ in range(4)]
    if not reader(handle, *(c.byref(x) for x in fields)):
        raise c.WinError(c.get_last_error())
    if fields[1].value:
        raise InvalidRun("Counter target exited")
    return fields[0].value, fields[2].value * 100, fields[3].value * 100


def resources(handle, flag):
    c.set_last_error(0)
    value = gui_count(handle, flag)
    if not value and c.get_last_error():
        return None
    return value


class Counters:
    """The owner keeps its verified process handle alive. Only the thread handle is acquired here."""

    def __init__(self, process, pid, created, tid=None):
        self.handle = int(process)
        self.thread = None
        self.thread_created = None
        self.pid = pid
        self.created = created
        if identity(self.handle) != pid or times(process_times, self.handle)[0] != created:
            raise InvalidRun("Process identity check failed")
        if tid is not None:
            self.thread = open_thread(0x0040, False, tid)
            if not self.thread:
                raise c.WinError(c.get_last_error())
            try:
                if process_of(self.thread) != pid:
                    raise InvalidRun("Thread not owned by this process")
                self.thread_created = times(thread_times, self.thread)[0]
            except BaseException:
                self.close()
                raise

    def close(self):
        if self.thread:
            close(self.thread)
            self.thread = None
        self.handle = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def sample(self, origin_ns):
        if not self.handle:
            raise InvalidRun("Counter session closed")
        t0 = perf_counter_ns()
        created, sysns, userns = times(process_times, self.handle)
        if created != self.created:
            raise InvalidRun("Process lifetime changed")
        row = {
            "at": t0 - origin_ns,
            "kernel_ns": sysns,
            "user_ns": userns,
            "priority": priority(self.handle),
        }
        if self.thread:
            when, ks, us = times(thread_times, self.thread)
            if self.thread_created != when:
                raise InvalidRun("Thread lifetime changed")
            value = U64()
            prio = thread_priority(self.thread)
            row.update(
                ui_kernel_ns=ks,
                ui_user_ns=us,
                ui_priority=prio if prio != 0x7FFFFFFF else None,
                ui_cycles=value.value if cycles(self.thread, c.byref(value)) else None,
            )
        mem = MemoryEx()
        mem.cb = c.sizeof(mem)
        if mem_info(self.handle, c.byref(mem), mem.cb):
            row.update(
                private=mem.privateUsage,
                rss=mem.workingSet,
                peak_rss=mem.peakWorkingSet,
                page_faults=mem.faults,
            )
        current = IoCounters()
        if io(self.handle, c.byref(current)):
            row.update(
                read_operations=current.readOperations,
                read_bytes=current.readBytes,
                write_operations=current.writeOperations,
                write_bytes=current.writeBytes,
            )
        handles = w.DWORD()
        row.update(
            handles=handles.value if handle_count(self.handle, c.byref(handles)) else None,
            gdi=resources(self.handle, 0),
            user=resources(self.handle, 1),
        )
        row["sample_ns"] = perf_counter_ns() - t0
        return row


def delta(first, last):
    """CPU is summed across threads. Never convert elapsed minus aggregate CPU to wait."""
    if last["at"] <= first["at"]:
        raise InvalidRun("Non-monotonic sampling")
    result = {}
    for k in (
        "at",
        "kernel_ns",
        "user_ns",
        "ui_kernel_ns",
        "ui_user_ns",
        "ui_cycles",
        "read_operations",
        "read_bytes",
        "write_operations",
        "write_bytes",
        "page_faults",
        "private",
        "rss",
        "handles",
        "user",
        "gdi",
    ):
        if first.get(k) is None or last.get(k) is None:
            continue
        d = last[k] - first[k]
        if d < 0 and k not in ("private", "rss", "handles", "gdi", "user"):
            raise InvalidRun("Counter reset: " + k)
        result["elapsed_ns" if k == "at" else k] = d
    return result
