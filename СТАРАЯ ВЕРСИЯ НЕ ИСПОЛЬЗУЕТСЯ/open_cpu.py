"""Temporarily raise scheduling priority for one verified Toolkit worker during module opening."""

import ctypes
from ctypes import wintypes
from contextlib import contextmanager

import win32api
import win32con
import win32event
import win32process


@contextmanager
def opening_cpu(pid, created, boost, measurements):
    access = win32con.PROCESS_QUERY_INFORMATION | win32con.SYNCHRONIZE
    if boost:
        access |= win32con.PROCESS_SET_INFORMATION
    handle = win32api.OpenProcess(access, False, pid)
    try:
        # Keep the verified handle through restoration, including exceptions.
        times = [wintypes.FILETIME() for _ in range(4)]
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel.GetProcessTimes.argtypes = [wintypes.HANDLE] + [ctypes.POINTER(wintypes.FILETIME)] * 4
        if not kernel.GetProcessTimes(int(handle), *(ctypes.byref(t) for t in times)):
            raise ctypes.WinError(ctypes.get_last_error())
        if (times[0].dwHighDateTime << 32 | times[0].dwLowDateTime) != created:
            raise RuntimeError("The test worker PID was reused")
        original = win32process.GetPriorityClass(handle)
        allowed, system = win32process.GetProcessAffinityMask(handle)
        target = original
        if boost and original in (win32process.IDLE_PRIORITY_CLASS,
                                  win32process.BELOW_NORMAL_PRIORITY_CLASS,
                                  win32process.NORMAL_PRIORITY_CLASS):
            target = win32process.ABOVE_NORMAL_PRIORITY_CLASS
        measurements.update(original=original, requested=target, allowedCPUs=allowed.bit_count(),
                            systemCPUs=system.bit_count())
        changed = target != original
        if changed:
            win32process.SetPriorityClass(handle, target)
        try:
            measurements["during"] = win32process.GetPriorityClass(handle)
            if measurements["during"] != target:
                raise RuntimeError("Requested scheduling priority was not applied")
            yield handle
        finally:
            if win32event.WaitForSingleObject(handle, 0) == win32event.WAIT_TIMEOUT:
                current = win32process.GetPriorityClass(handle)
                if changed and current == target:
                    win32process.SetPriorityClass(handle, original)
                measurements["after"] = win32process.GetPriorityClass(handle)
            else:
                measurements["workerExited"] = True
    finally:
        handle.Close()
