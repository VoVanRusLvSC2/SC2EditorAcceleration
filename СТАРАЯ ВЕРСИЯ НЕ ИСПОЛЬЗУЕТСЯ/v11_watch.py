"""Read-only, process-scoped Win32 observations for the supervised V11 benchmark.

Use only after checking job membership, image and process creation time. No game input,
no cross-process pointer messages. Event timestamps are observer receipt times in QPC ns.
"""

import ctypes as c
import time
from collections import Counter
from ctypes import wintypes as w
from dataclasses import dataclass

import win32gui as gui
import win32process
import os

import modules as win
from counters import snapshot
from v11_readiness import Frame, InvalidRun, Observation, WindowLifetimes

Clock = time.perf_counter_ns
_GET_CLASS = win.api("GetClassNameW", c.c_int, w.HWND, w.LPWSTR, c.c_int)
_CHILD_ID = win.api("GetDlgCtrlID", c.c_int, w.HWND)
_ANCESTOR = win.api("GetAncestor", w.HWND, w.HWND, w.UINT)
_ICONIC = win.api("IsIconic", w.BOOL, w.HWND)
_WINDOW = win.api("GetWindow", w.HWND, w.HWND, w.UINT)
_ACTIVE = win.api("GetForegroundWindow", w.HWND)
_CHILDREN = win.api("EnumChildWindows", w.BOOL, w.HWND, win.Callback, w.LPARAM)
_EVENT_TYPE = c.WINFUNCTYPE(None, w.HANDLE, w.DWORD, w.HWND, w.LONG, w.LONG, w.DWORD, w.DWORD)
_EVENT = win.api(
    "SetWinEventHook", w.HANDLE, w.DWORD, w.DWORD, w.HMODULE, _EVENT_TYPE, w.DWORD, w.DWORD, w.DWORD
)
_REMOVE = win.api("UnhookWinEvent", w.BOOL, w.HANDLE)
_TICK = win.kernel.GetTickCount
_TICK.restype = w.DWORD
_OBJECTS = {0x8000: "create", 0x8001: "destroy", 0x8002: "show", 0x8003: "hide", 0x800C: "name"}
_CLASSES = {
    "systreeview32": "tree",
    "syslistview32": "list",
    "edit": "edit",
    "sysheader32": "header",
    "combobox": "combo",
    "button": "button",
    "systabcontrol32": "tabs",
    "listbox": "listbox",
    "#32770": "dialog",
    "static": "label",
    "msctls_progress32": "progress",
}


NATIVE_PID = os.environ.get("SC2_V11_NATIVE_PID") == "1"


def identity(h):
    if NATIVE_PID:
        try:
            thread, pid = win32process.GetWindowThreadProcessId(h)
            return (thread, pid) if thread else (0, 0)
        except win32process.error:
            # A window can disappear during enumeration. Retry the original API.
            pass
    value = w.DWORD()
    thread = win.get_pid(h, c.byref(value))
    return thread, value.value


def kind(h):
    cls = c.create_unicode_buffer(128)
    if not _GET_CLASS(h, cls, len(cls)):
        return None
    return _CLASSES.get(cls.value.casefold(), "other")


def title_of(h):
    result = c.create_unicode_buffer(2048)
    win.get_text(h, result, len(result))
    return result.value


@dataclass(frozen=True, slots=True)
class Notice:
    at: int
    hwnd: int
    generation: int
    name: str
    delay_ms: int


class EventStream:
    """Consume only window-level lifecycle events on the calling thread's desktop."""

    def __init__(self, pid, created, *, capacity=16384, mode="full"):
        if not (0 < pid <= 0xFFFFFFFF) or not (32 <= capacity <= 100000):
            raise ValueError("Invalid process or trace capacity")
        if mode not in ("full", "creation", "presence", "poll"):
            raise ValueError("Invalid trace mode")
        self.mode = mode
        self.windows = WindowLifetimes(pid, created)
        self.pid = pid
        self.created = created
        self.capacity = capacity
        self.notices = []
        self.count = Counter()
        self.dropped = 0
        self.error = None
        self.handles = []
        self.callback = _EVENT_TYPE(self._receive)
        self.owner_thread = None

    def confirm(self):
        state = snapshot(self.pid)
        if not state or state["created"] != self.created:
            raise InvalidRun("Observed process changed or ended")

    def __enter__(self):
        if self.handles or self.owner_thread is not None:
            raise InvalidRun("Reuse of a lifecycle observer")
        self.confirm()
        self.owner_thread = win.kernel.GetCurrentThreadId()
        try:
            ranges = {
                "full": ((0x8000, 0x8003), (0x800C, 0x800C)),
                "creation": ((0x8000, 0x8001),),
                "presence": ((0x8000, 0x8003),),
                "poll": (),
            }
            for lo, hi in ranges[self.mode]:
                handle = _EVENT(lo, hi, None, self.callback, self.pid, 0, 0)
                if not handle:
                    raise c.WinError(c.get_last_error())
                self.handles.append(handle)
            return self
        except BaseException:
            self.close()
            raise

    def _thread(self):
        if self.owner_thread != win.kernel.GetCurrentThreadId():
            raise InvalidRun("Wrong observation thread")

    def close(self):
        self._thread()
        failed = False
        while self.handles:
            failed = not _REMOVE(self.handles.pop()) or failed
        if failed:
            raise c.WinError(c.get_last_error())

    def __exit__(self, *exc):
        self.close()

    def _receive(self, handle, event, h, object_id, child, tid, tick):
        if not h or object_id or child or event not in _OBJECTS:
            return
        try:
            now = Clock()
            name = _OBJECTS[event]
            self.count[name] += 1
            if name == "destroy":
                current = self.windows.live.get(h)
                generation = current.generation if current else 0
                self.windows.invalidate(h)
            else:
                thread, owner = identity(h)
                if owner != self.pid or not thread or thread != tid:
                    self.count["expired"] += 1
                    return
                key = self.windows.bind(h, thread, self.pid, self.created)
                generation = key.generation
            if len(self.notices) < self.capacity:
                self.notices.append(Notice(now, h, generation, name, (_TICK() - tick) & 0xFFFFFFFF))
            else:
                self.dropped += 1
        except BaseException as e:
            self.error = type(e).__name__

    def pump(self):
        self._thread()
        if gui.PumpWaitingMessages():
            raise InvalidRun("Quit during observation")
        if self.error:
            raise InvalidRun("WinEvent callback error: " + self.error)

    def bind(self, h):
        thread, owner = identity(h)
        if not thread or owner != self.pid:
            self.windows.invalidate(h)
            return None
        return self.windows.bind(h, thread, self.pid, self.created)

    def same(self, key):
        return bool(self.windows.current(key) and identity(key.hwnd) == (key.thread, self.pid))

    def offsets(self, key, origin):
        """Do not publish window handles, titles, document text or event payloads."""
        related = {}
        for e in self.notices:
            if e.hwnd == key.hwnd and e.generation == key.generation and e.at >= origin:
                related.setdefault(e.name, {"ns": e.at - origin, "delivery_ms": e.delay_ms})
        return related

    def statistics(self):
        return dict(
            mode=self.mode,
            events=dict(self.count),
            lost=self.dropped,
            capacity=self.capacity,
            retained=len(self.notices),
            callback_error=self.error,
        )


@dataclass(frozen=True, slots=True)
class Control:
    key: object
    role: str
    number: int
    visible: bool
    enabled: bool


def dialog_category(title):
    # This one known modeless palette also becomes the active window.
    # The document itself must still pass all visibility and enabled checks.
    if title == "Messages - StarCraft II Editor":
        return "messages"
    if title.casefold() in ("error", "ошибка", "starcraft ii error", "starcraft ii editor error"):
        return "error"
    return "unknown" if title else "untitled"


class WindowView:
    """Observe frames without querying tree or list content while measuring the first reply."""

    def __init__(self, stream, desk):
        self.stream = stream
        self.desk = desk
        self.work = Counter()
        self.peak = Counter()

    def _bill(self, label, start):
        delta = Clock() - start
        self.work[label + "_calls"] += 1
        self.work[label + "_ns"] += delta
        self.peak[label] = max(self.peak[label], delta)

    def collect(self):
        start = Clock()
        stream = self.stream
        stream.pump()
        ordered = []
        failed = []
        blocked = False
        dialogs = Counter()

        @win.Callback
        def visit(h, _):
            nonlocal blocked
            try:
                if identity(h)[1] != stream.pid:
                    return True
                name = title_of(h)
                doc = win.map_caption(name)
                if not doc:
                    if kind(h) == "dialog" and win.visible(h) and win.enabled(h):
                        if identity(h)[1] != stream.pid:
                            return True
                        role = dialog_category(name)
                        self.work["dialog_" + role] += 1
                        if role != "messages":
                            blocked = True
                            owner = _WINDOW(h, 4)  # GW_OWNER
                            scope = ("none" if not owner else
                                     "editor" if identity(owner)[1] == stream.pid else "external")
                            dialogs[role + "_" + scope] += 1
                    return True
                module = name.split(" - [", 1)[0]
                key = stream.bind(h)
                if key is None:
                    return True
                result = Frame(
                    key,
                    module,
                    doc,
                    bool(win.visible(h)),
                    bool(win.enabled(h)),
                    bool(win.get_menu(h)),
                    bool(_ICONIC(h)),
                    _ACTIVE() == h,
                    bool(win.active_frame(h)),
                )
                if stream.same(key) and title_of(h) == name:
                    ordered.append(result)
            except BaseException as e:
                failed.append(e)
                return False
            return True

        c.set_last_error(0)
        ok = win.enum_windows(self.desk, visit, 0)
        if failed:
            raise failed[0]
        if not ok and c.get_last_error():
            raise c.WinError(c.get_last_error())
        stop = Clock()
        self._bill("collect", start)
        self.blockers = dict(dialogs)
        return Observation(stop, tuple(ordered), blocked)

    def still_matches(self, frame):
        key = frame.window
        if not self.stream.same(key):
            return False
        title = title_of(key.hwnd)
        return bool(
            title.startswith(frame.module + " - [")
            and win.map_caption(title) == frame.document.casefold()
            and win.get_menu(key.hwnd)
            and win.visible(key.hwnd)
            and win.enabled(key.hwnd)
            and not _ICONIC(key.hwnd)
            and self.stream.same(key)
        )

    def probe(self, frame, timeout=50):
        if not 1 <= timeout <= 100:
            raise ValueError("Probe timeout must be bounded")
        t0 = Clock()
        value = c.c_size_t()
        received = False
        before = self.still_matches(frame)
        self._bill("precheck", t0)
        if before:
            t = Clock()
            received = bool(
                win.send_timeout(frame.window.hwnd, 0, 0, 0, 2, timeout, c.byref(value))
            )
            self._bill("wm_null", t)
            t = Clock()
            self.stream.pump()
            self._bill("pump_after", t)
        t = Clock()
        ok = bool(received and self.still_matches(frame))
        self._bill("postcheck", t)
        stop = Clock()
        self._bill("probe", t0)
        return stop, ok

    def children(self, frame):
        start = Clock()
        found = []
        failures = []
        root = frame.window.hwnd
        if not self.still_matches(frame):
            raise InvalidRun("Window changed before child enumeration")

        @win.Callback
        def visit(h, _):
            try:
                key = self.stream.bind(h)
                if key is None:
                    return True
                role = kind(h)
                if role is None:
                    return True
                child = Control(key, role, _CHILD_ID(h), bool(win.visible(h)), bool(win.enabled(h)))
                if self.stream.same(key) and _ANCESTOR(h, 2) == root:
                    found.append(child)
            except BaseException as e:
                failures.append(e)
                return False
            return True

        _CHILDREN(root, visit, 0)
        if failures:
            raise failures[0]
        self.stream.pump()
        if not self.still_matches(frame):
            raise InvalidRun("Window changed during child enumeration")
        result = [ch for ch in found if self.stream.same(ch.key)]
        self._bill("children", start)
        return result

    def summary(self):
        return {
            "observer": dict(self.work),
            "native_pid": NATIVE_PID,
            "longest_ns": dict(self.peak),
            **self.stream.statistics(),
        }
