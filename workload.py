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


def editor_activity(pid):
    """Observe capture/drag and editing in this editor only. Never read input text."""
    import ctypes as c
    import modules as m
    import picker_windows as ui
    h = ui.foreground()
    if not h or ui.pid_of(h)!=pid:
        return False
    info = m.ThreadInfo()
    info.cbSize = c.sizeof(info)
    tid = m.get_pid(h,None)
    if not tid or not m.gui_thread(tid,c.byref(info)):
        return False
    if info.capture:
        return True
    # The DLL marks recent scroll, mouse and edit messages on its own frame.
    import ctypes.wintypes as w
    prop = m.api("GetPropW",w.HANDLE,w.HWND,w.LPCWSTR)
    tick = prop(h,"SC2AccelActiveTick")
    return bool(tick and ((m.kernel.GetTickCount()-tick) & 0xffffffff)<340)
