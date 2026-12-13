"""Document-scoped window readiness. Uses monotonic QPC timestamps, never stores document text."""

from dataclasses import dataclass
from enum import Enum
from typing import Optional


class InvalidRun(RuntimeError):
    """Stop the current attempt without manufacturing a readiness timestamp."""


class Route(str, Enum):
    LAUNCH = "launch"
    OPEN = "first-open"
    SHOW = "first-show"
    RETURN = "return"
    REOPEN = "reopen"
    DOCUMENT = "document-change"


@dataclass(frozen=True, slots=True)
class Window:
    """Process creation time and window generation are part of the identity."""

    pid: int
    created: int
    hwnd: int
    thread: int
    generation: int

    def __post_init__(self):
        if min(self.pid, self.created, self.hwnd, self.thread, self.generation) <= 0:
            raise ValueError("Missing window identity")

    @property
    def owner(self):
        return self.pid, self.created


class WindowLifetimes:
    """Only for windows of one verified process. Keep no handles after destruction."""

    def __init__(self, pid: int, created: int):
        if min(pid, created) <= 0:
            raise ValueError("Missing process identity")
        self.owner = (pid, created)
        self.live: dict[int, Window] = {}
        self.serial = 0

    def invalidate(self, hwnd: int):
        self.live.pop(hwnd, None)

    def bind(self, hwnd: int, thread: int, pid: int, created: int) -> Window:
        if self.owner != (pid, created):
            self.invalidate(hwnd)
            raise InvalidRun("Foreign or reused process identity")
        value = self.live.get(hwnd)
        if value is None or value.thread != thread:
            self.serial += 1
            value = Window(pid, created, hwnd, thread, self.serial)
            self.live[hwnd] = value
        return value

    def current(self, window):
        return self.live.get(window.hwnd) == window


@dataclass(frozen=True, slots=True)
class Frame:
    window: Window
    module: str
    document: str
    visible: bool = True
    enabled: bool = True
    menu: bool = True
    iconic: bool = False
    foreground: bool = False
    active: bool = False


@dataclass(frozen=True, slots=True)
class Observation:
    """A snapshot in top-to-bottom order. Omit palettes, tooltips and non-document windows."""

    tick: int
    frames: tuple[Frame, ...]
    blocked: bool = False


@dataclass(frozen=True, slots=True)
class Evidence:
    """Content is checked independently. Empty is a valid result only when explicitly expected."""

    tick: int
    frame: Window
    control: Window
    document: str
    module: str
    visible: bool
    enabled: bool
    expected: bool
    empty: bool = False


class Attempt:
    """Keep the original V10 response and independently prove a successful action."""

    def __init__(self, *, owner, document, module, route, start, reference=None, empty_ok=False):
        if len(owner) != 2 or min(owner) <= 0 or start < 0 or not document or not module:
            raise ValueError("Incomplete attempt")
        self.owner = tuple(owner)
        self.document = document.casefold()
        self.module = module
        self.route = Route(route)
        self.start = start
        self.latest = start
        self.reference: Optional[Window] = reference
        if reference is not None and reference.owner != self.owner:
            raise InvalidRun("Reference window belongs to a different process")
        if self.route in (Route.RETURN, Route.SHOW, Route.REOPEN) and not reference:
            raise InvalidRun("This transition requires a reference window")
        self.empty_ok = empty_ok
        self.marks = {}
        self.frame: Optional[Window] = None
        self.control: Optional[Window] = None
        self.candidate: Optional[Window] = None
        self.ready_now = False
        self.answered_now = False
        self.content_now = False
        self.flags = {}
        self.revisions = 0
        self.passes = 0
        self.probes = 0
        self.blocked = 0
        self.stop_reason = None

    def fail(self, reason):
        self.stop_reason = reason
        raise InvalidRun(reason)

    def advance(self, tick):
        if self.stop_reason:
            raise InvalidRun(self.stop_reason)
        if not isinstance(tick, int) or tick < self.latest:
            self.fail("Clock moved backwards or timestamp unavailable")
        self.latest = tick

    def mark(self, name):
        self.marks.setdefault(name, self.latest - self.start)

    def check_frame(self, frame):
        if frame.window.owner != self.owner:
            self.fail("Foreign process")
        if frame.document.casefold() != self.document:
            self.fail("Unexpected document")

    def snapshot(self, observation: Observation):
        self.advance(observation.tick)
        self.passes += 1
        self.ready_now = False
        self.answered_now = False
        self.content_now = False
        first = None
        possible = []
        handles = set()
        for f in observation.frames:
            self.check_frame(f)
            if f.window.hwnd in handles:
                self.fail("Duplicate HWND in observation")
            handles.add(f.window.hwnd)
            if f.module == self.module:
                self.mark("title")
                if f.menu:
                    self.mark("menu")
                if f.visible and not f.iconic:
                    self.mark("visible")
            if not (f.visible and f.enabled and f.menu and not f.iconic):
                continue
            if first is None:
                first = f
            if f.module == self.module:
                possible.append(f)
        if len(possible) > 1:
            self.fail("Ambiguous document frames")
        if self.frame and (not possible or possible[0].window != self.frame):
            if not observation.blocked:
                self.fail("Document frame disappeared after response")
        if observation.blocked:
            self.blocked += 1
        if observation.blocked or first is None or first.module != self.module:
            self.candidate = None
            return None
        if self.route in (Route.RETURN, Route.SHOW) and first.window != self.reference:
            self.fail("Expected a previously created frame")
        if self.route is Route.REOPEN and first.window == self.reference:
            self.fail("Reopen reused a live frame")
        if self.candidate != first.window:
            if "eligible" in self.marks and "reply" not in self.marks:
                self.revisions += 1
                self.marks.pop("eligible")
            self.mark("eligible")
        self.candidate = first.window
        self.ready_now = True
        return first

    def response(self, tick, frame: Frame, ok: bool):
        self.advance(tick)
        self.probes += 1
        self.answered_now = False
        self.content_now = False
        self.check_frame(frame)
        if frame.module != self.module or frame.window != self.candidate or not self.ready_now:
            self.fail("Stale response target")
        if not ok or not frame.visible or frame.iconic or not frame.enabled or not frame.menu:
            self.ready_now = False
            return False
        if self.frame is None:
            self.frame = frame.window
            self.mark("reply")
            self.flags.update(active=frame.active, foreground=frame.foreground)
        elif self.frame != frame.window:
            self.fail("Response from a new window")
        elif tick - self.start > self.marks["reply"]:
            self.mark("confirm")
        self.answered_now = True
        return True

    def inspect(self, data: Evidence):
        self.advance(data.tick)
        self.content_now = False
        if not self.answered_now or self.frame is None or self.frame != data.frame:
            self.fail("Content checked on a stale or unresponsive frame")
        if data.module != self.module or data.document.casefold() != self.document:
            self.fail("Content from a different module or document")
        if data.control.owner != self.owner:
            self.fail("Foreign control")
        if self.control is not None and self.control != data.control:
            self.fail("Control recreated during action")
        if not data.visible or not data.enabled:
            return False
        self.mark("control")
        if not data.expected or (data.empty and not self.empty_ok):
            return False
        self.content_now = True
        self.control = data.control
        self.mark("content")
        self.flags["empty"] = data.empty
        return True

    def action(self, tick, frame, control):
        self.advance(tick)
        if (
            not self.content_now
            or self.control is None
            or self.control != control
            or self.frame != frame
            or "action" in self.marks
        ):
            self.fail("Unsafe or duplicate first action")
        self.mark("action")

    def result(self, data: Evidence, *, selection, dependent):
        if "action" not in self.marks:
            self.fail("No matching action")
        if not self.inspect(data) or not selection or not dependent:
            return False
        self.mark("verified")
        return True

    def report(self):
        """No row text, document names, input events, raw HWNDs or PIDs in exported results."""
        confirmed = "confirm" in self.marks and not self.stop_reason
        verified = bool(confirmed and "verified" in self.marks)
        return dict(
            module=self.module,
            route=self.route.value,
            offset_ns=dict(self.marks),
            flags=dict(self.flags),
            confirmed=bool(confirmed),
            verified=verified,
            read_only="action" not in self.marks,
            useful_ns=self.marks.get("verified") if verified else None,
            passes=self.passes,
            probes=self.probes,
            blocked=self.blocked,
            revisions=self.revisions,
            error=self.stop_reason,
        )
