import ctypes as c
from ctypes import wintypes as w


class Memory(c.Structure):
    _fields_ = [("cb", w.DWORD), ("faults", w.DWORD)] + [
        (field,c.c_size_t) for field in ("peakWorkingSet","workingSet","peakPaged","paged",
                                         "peakNonPaged","nonPaged","pageFile","peakPageFile")]


class IoCounters(c.Structure):
    _fields_ = [(name, c.c_ulonglong) for name in (
        "readOperations", "writeOperations", "otherOperations",
        "readBytes", "writeBytes", "otherBytes")]


def snapshot(pid):
    kernel = c.WinDLL("kernel32",use_last_error=True)
    kernel.OpenProcess.argtypes = [w.DWORD,w.BOOL,w.DWORD]
    kernel.OpenProcess.restype = w.HANDLE
    kernel.GetProcessIoCounters.argtypes = [w.HANDLE,c.POINTER(IoCounters)]
    kernel.CloseHandle.argtypes = [w.HANDLE]
    kernel.GetProcessHandleCount.argtypes = [w.HANDLE,c.POINTER(w.DWORD)]
    kernel.GetProcessTimes.argtypes = [w.HANDLE]+[c.POINTER(w.FILETIME)]*4
    kernel.K32GetProcessMemoryInfo.argtypes = [w.HANDLE,c.POINTER(Memory),w.DWORD]
    handle = kernel.OpenProcess(0x0400|0x0010,False,pid)
    if not handle:
        return None
    try:
        times = [w.FILETIME() for _ in range(4)]
        memory = Memory()
        memory.cb = c.sizeof(memory)
        if not kernel.GetProcessTimes(handle,*(c.byref(t) for t in times)):
            return None
        if not kernel.K32GetProcessMemoryInfo(handle,c.byref(memory),memory.cb):
            return None
        ticks = [(t.dwHighDateTime<<32)+t.dwLowDateTime for t in times]
        io=IoCounters()
        io_stats={name:getattr(io,name) for name,_ in io._fields_} if kernel.GetProcessIoCounters(handle,c.byref(io)) else {}
        count=w.DWORD()
        handles=count.value if kernel.GetProcessHandleCount(handle,c.byref(count)) else None
        return dict(io=io_stats,pid=pid,handles=handles, created=ticks[0], cpuSeconds=sum(ticks[2:])*1e-7,
                    workingSetMiB=memory.workingSet/1048576, peakWorkingSetMiB=memory.peakWorkingSet/1048576)
    finally:
        kernel.CloseHandle(handle)
