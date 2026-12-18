"""Approximate non-Editor CPU use during explicit comparisons only."""
import ctypes as c
from ctypes import wintypes as w
import os
import time

# Diagnostic criterion, not a limit on starting or using the regular Editor.
LIMIT = 25.0


def system_ticks():
    if (os.cpu_count() or 0) > 64:
        raise OSError("Multiple processor groups")
    kernel = c.WinDLL("kernel32", use_last_error=True)
    values = (w.FILETIME * 3)()
    kernel.GetSystemTimes.argtypes = [c.POINTER(w.FILETIME)] * 3
    if not kernel.GetSystemTimes(*(c.byref(x) for x in values)):
        raise c.WinError(c.get_last_error())
    idle, system, user = [(x.dwHighDateTime << 32) + x.dwLowDateTime for x in values]
    return system + user, idle


def process_ticks(pid):
    import win32api
    handle = win32api.OpenProcess(0x1000, False, pid)
    try:
        kernel = c.WinDLL("kernel32", use_last_error=True)
        values = (w.FILETIME * 4)()
        kernel.GetProcessTimes.argtypes = [w.HANDLE] + [c.POINTER(w.FILETIME)] * 4
        if not kernel.GetProcessTimes(int(handle), *(c.byref(x) for x in values)):
            raise c.WinError(c.get_last_error())
        start, _, system, user = [(x.dwHighDateTime << 32) + x.dwLowDateTime for x in values]
        return start, system + user
    finally:
        handle.Close()


def other_cpu(a, b, own):
    total = b[0] - a[0]
    idle = b[1] - a[1]
    if total <= 0 or idle < 0 or idle > total or own < 0:
        raise ValueError("Invalid processor interval")
    # Windows samples the two counters separately. Clamp small quantization errors.
    return round(100 * max(0, total-idle-own) / total, 1)


class Background:
    def __init__(self):
        self.samples = []
        self.failure = False
        self.pid = None
        self.start = None
        self.used = 0

    def before(self):
        try:
            a = system_ticks()
            time.sleep(.75)
            self.last = system_ticks()
            self.samples.append(other_cpu(a, self.last, 0))
        except (ValueError, OSError):
            self.failure = True

    def attach(self, pid):
        self.pid = pid

    def checkpoint(self):
        if self.failure:
            return
        try:
            import pywintypes
            try:
                stamp, used = process_ticks(self.pid)
            except pywintypes.error:
                self.failure = True
                return
            now = system_ticks()
            if self.start is not None and self.start != stamp:
                self.failure = True
                return
            if now[0] == self.last[0]:
                return
            self.samples.append(other_cpu(self.last, now, used-self.used))
            self.last, self.start, self.used = now, stamp, used
        except (ValueError, OSError, ImportError):
            self.failure = True

    @property
    def valid(self):
        return not self.failure and len(self.samples) >= 2 and max(self.samples) <= LIMIT

    def summary(self):
        if self.failure or len(self.samples) < 2:
            return "Фоновая загрузка неизвестна, пара исключена"
        flag = "учтено" if self.valid else "пара исключена"
        return (f"Фоновая загрузка CPU до запуска {self.samples[0]:.1f}%, "
                f"максимум по интервалам {max(self.samples[1:]):.1f}% • {flag}")
