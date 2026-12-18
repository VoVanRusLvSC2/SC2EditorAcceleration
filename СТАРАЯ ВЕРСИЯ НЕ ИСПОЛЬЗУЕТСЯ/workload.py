"""Cooperative budget for the accelerator only. Never throttle the Editor thread."""
from contextlib import contextmanager
import os
import threading
import time


class WorkBudget:
    def __init__(self, clock=time.monotonic):
        self.clock = clock
        self.condition = threading.Condition()
        self.until = 0.0
        self.used = 0
        self.waiting = 0
        self.interactive_limit=2
        self.scan_limit=2 if os.getenv("SC2_ACCEL_SCAN_TAIL")=="0" else 8

    def interact(self, seconds=.32):
        with self.condition:
            self.until = max(self.until, self.clock() + seconds)
            self.condition.notify_all()

    def checkpoint(self, cancelled=None, demand=None):
        with self.condition:
            while True:
                if cancelled and cancelled():
                    raise InterruptedError("Superseded work")
                delay = self.until-self.clock()
                if delay <= 0 or (demand and demand()) or os.getenv("SC2_ACCEL_ADAPTIVE")=="0":
                    return
                self.condition.wait(min(delay,.05))

    @contextmanager
    def slots(self, limit, requested=1, *, foreground=False, cancelled=None, demand=None, long_scan=False):
        """One process-wide budget for OpenMP teams and individual component tasks."""
        if not 1 <= requested <= 16 or not 1 <= limit <= 16:
            raise ValueError("Worker count must be between 1 and 16")
        with self.condition:
            self.waiting += int(foreground)
            try:
                while True:
                    if cancelled and cancelled():
                        raise InterruptedError("Superseded work")
                    busy = self.clock()<self.until and os.getenv("SC2_ACCEL_ADAPTIVE")!="0"
                    available = limit-self.used
                    # A queued background read can become the document the
                    # user just requested. Recheck that exact generation on
                    # every wake-up. Never consume a slot ahead of a search.
                    urgent=demand() if busy and demand is not None else 0
                    if available>0 and (foreground or (not self.waiting and
                            (not busy or urgent>self.used))):
                        # A single search can borrow unused slots, never wait for a full team.
                        ceiling=limit
                        if busy:
                            ceiling=self.interactive_limit if foreground else 2
                            if foreground and long_scan:
                                ceiling=max(ceiling,self.scan_limit)
                        allocated=min(requested,available,ceiling)
                        self.used += allocated
                        break
                    self.condition.wait(.04)
            finally:
                self.waiting -= int(foreground)
        try:
            yield allocated
        finally:
            with self.condition:
                self.used -= allocated
                self.condition.notify_all()


budget = WorkBudget()


def worker_count(limit, size, grain):
    """Use only teams that have useful work. Preserve explicit non-power-of-two caps."""
    useful = max(1, size // grain)
    return min(limit, 1 << (useful.bit_length()-1))


def recent_activity(current, previous):
    """Both clocks are 32-bit Windows tick counts and can wrap."""
    return ((current - previous) & 0xFFFFFFFF) < 340


class _Activity:
    """Check only the verified editor's foreground, capture, menu and disabled owner."""

    def __init__(self):
        import ctypes as c
        from ctypes import wintypes as w
        import modules as m
        import picker_windows as ui

        class LastInput(c.Structure):
            _fields_ = [("cbSize", w.UINT), ("dwTime", w.DWORD)]

        self.c = c
        self.win = m
        self.ui = ui
        self.last_type = LastInput
        self.last_input = m.api("GetLastInputInfo", w.BOOL, c.POINTER(LastInput))
        self.get_prop = m.api("GetPropW", w.HANDLE, w.HWND, w.LPCWSTR)
        self.extended = os.getenv("SC2_V11_ACTIVITY") != "0"

    def sample(self, pid):
        ui, win, c = self.ui, self.win, self.c
        h = ui.foreground()
        if not h or not pid or ui.pid_of(h) != pid:
            return False
        info = win.ThreadInfo()
        info.cbSize = c.sizeof(info)
        tid = win.get_pid(h, None)
        if not tid or not win.gui_thread(tid, c.byref(info)):
            # An ambiguous foreground during a transition must stop optional warm-up.
            return self.extended
        if info.capture:
            return True
        if self.extended:
            if info.active != h or info.menuOwner or info.moveSize or (info.flags & 0x1E):
                return True
            owner = ui.owner(h, 4)  # GW_OWNER
            if owner and ui.pid_of(owner) == pid and not win.enabled(owner):
                return True
        tick = self.get_prop(h, "SC2AccelActiveTick")
        if tick and recent_activity(win.kernel.GetTickCount(), tick):
            return True
        if not self.extended:
            return False
        # The creation-only observer does not see normal keyboard and mouse messages.
        # Read an age, never the input itself. Do not retain it or send it to the log.
        if ui.foreground() != h or ui.pid_of(h) != pid:
            return True
        last = self.last_type()
        last.cbSize = c.sizeof(last)
        if not self.last_input(c.byref(last)):
            return True
        return recent_activity(win.kernel.GetTickCount(), last.dwTime)


_activity = None


def editor_activity(pid):
    global _activity
    if _activity is None:
        _activity = _Activity()
    return _activity.sample(pid)
