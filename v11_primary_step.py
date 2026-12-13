"""Observe a verified editor frame. No external count probes, no pointer messages and no focus changes."""

import ctypes as c
import time
from collections import Counter

import modules as win
from v11_readiness import Attempt, Evidence, Route
from v11_series import ROUTE, enforce
from v11_watch import _ANCESTOR, _CHILD_ID, Clock, kind

TREE_IDS = {"UI": 18, "Triggers": 28}
NEXT = 0x110A
SELECT = 0x110B
CARET = 9
ROOT = 0
LIST_NEXT = 0x100C
SELECTED = 2


def inventory(controls):
    """Only class groups, control IDs and visibility. Do not retain any content."""
    counts = Counter(
        (
            k.role,
            k.number if k.role in ("tree", "list", "listbox", "tabs") else None,
            k.visible,
            k.enabled,
        )
        for k in controls
    )
    return [
        dict(kind=role, number=number, visible=visible, enabled=enabled, count=count)
        for (role, number, visible, enabled), count in sorted(counts.items())
    ]


def known_tree(frame, controls):
    expected = TREE_IDS.get(frame.module)
    if expected is None:
        return None
    matches = [
        c
        for c in controls
        if c.role == "tree"
        and c.number == expected
        and c.enabled
        and c.visible
        and c.key.owner == frame.window.owner
        and c.key.thread == frame.window.thread
    ]
    return matches[0] if len(matches) == 1 else None


class Controls:
    def __init__(self, view, frame, child):
        self.view = view
        self.frame = frame
        self.child = child
        self.work = []

    def check(self):
        f = self.frame
        ctrl = self.child
        h = ctrl.key.hwnd
        enforce(
            ctrl.key.owner == f.window.owner
            and ctrl.key.thread == f.window.thread
            and self.view.still_matches(f)
            and self.view.stream.same(ctrl.key)
            and _ANCESTOR(h, 2) == f.window.hwnd
            and _CHILD_ID(h) == ctrl.number
            and kind(h) == ctrl.role
            and win.visible(h)
            and win.enabled(h)
            and self.view.stream.same(ctrl.key),
            "Control no longer accessible",
        )

    def _query(self, op, wp, lp):
        f = self.frame
        item = self.child
        tree = (
            TREE_IDS.get(f.module) == item.number
            and item.role == "tree"
            and (
                (op == NEXT and wp in (CARET, ROOT) and lp == 0)
                or (op == SELECT and wp == CARET and lp > 0)
            )
        )
        listing = (
            f.module in ("Data", "Text")
            and item.role == "list"
            and op == LIST_NEXT
            and wp == -1
            and lp == SELECTED
        )
        enforce(tree or listing, "Unsupported control operation")
        self.check()
        value = c.c_size_t()
        before = Clock()
        ok = win.send_timeout(item.key.hwnd, op, wp, lp, 2, 900, c.byref(value))
        self.work.append(dict(op=op, ns=Clock() - before))
        enforce(ok, "Control timeout")
        self.view.stream.pump()
        self.check()
        return value.value

    def root(self):
        return self._query(NEXT, ROOT, 0)

    def caret(self):
        return self._query(NEXT, CARET, 0)

    def select_root(self, target):
        enforce(target and self.root() == target, "Selection target changed")
        return bool(self._query(SELECT, CARET, target))

    def has_selection(self):
        return c.c_ssize_t(self._query(LIST_NEXT, -1, SELECTED)).value >= 0


def data_marker(frame, tree, expected):
    return Evidence(
        Clock(),
        frame.window,
        tree.key,
        frame.document,
        frame.module,
        tree.visible,
        tree.enabled,
        expected,
    )


def detail_enabled(controls):
    """Only the isolated companion fixture has an explicit data-ready acknowledgement."""
    found = [k for k in controls if k.role == "label" and k.number == 470]
    return len(found) == 1 and found[0].visible and found[0].enabled


class PrimaryStep:
    """Preserve first WM_NULL and confirm before optional navigation. Counts can activate the V10 DLL."""

    def __init__(
        self, view, document, module, origin, route, reference, guard, sample, *, fixture=False
    ):
        enforce(module in ROUTE, "Unexpected measurement target")
        enforce(not fixture or document == "Synthetic.SC2Map", "Fixture mode is lab-only")
        self.view = view
        self.guard = guard
        self.sample = sample
        self.run = Attempt(
            owner=view.stream.windows.owner,
            document=document,
            module=module,
            start=origin,
            route=route,
            reference=reference,
        )
        self.fixture = fixture
        self.origin = origin
        self.notes = {}
        self.last_frame = None
        self.child_key = None
        self.last_poll = origin
        self.notes.update(
            guard_ns=0, max_guard_ns=0, max_reply_gap_ns=0, max_reply_probe_ns=0, reply_failures=0
        )

    def guarded(self):
        start = Clock()
        if "reply" not in self.run.marks:
            self.notes["max_reply_gap_ns"] = max(
                self.notes["max_reply_gap_ns"], start - self.last_poll
            )
        self.last_poll = start
        snap = self.view.collect()
        before = Clock()
        self.guard(snap)
        cost = Clock() - before
        self.notes["guard_ns"] += cost
        self.notes["max_guard_ns"] = max(self.notes["max_guard_ns"], cost)
        return self.run.snapshot(snap)

    def observe(self):
        f = self.guarded()
        if not f:
            return None
        begin = Clock()
        tick, ok = self.view.probe(f)
        if "reply" not in self.run.marks:
            self.notes["max_reply_probe_ns"] = max(self.notes["max_reply_probe_ns"], tick - begin)
            if not ok:
                self.notes["reply_failures"] += 1
        if not self.run.response(tick, f, ok):
            return None
        self.last_frame = f
        return f

    def wait(self):
        run = self.run
        returning = run.route is Route.RETURN
        delay = 0.012 if run.route is Route.LAUNCH else 0.003
        settle = 1.0 if run.route is Route.LAUNCH else (0.25 if returning else 0.45)
        limit = 7 if returning else 70
        while Clock() - self.origin < limit * 10**9:
            f = self.observe()
            if f:
                self.sample("reply", f)
                break
            time.sleep(delay)
        else:
            run.fail("First response timeout")
        reply = self.origin + run.marks["reply"]
        while Clock() - reply < (settle + 6) * 1e9:
            time.sleep(0.025)
            if Clock() - reply < settle * 1e9:
                self.guarded()
                continue
            f = self.observe()
            if f and "confirm" in run.marks:
                self.sample("confirm", f)
                self.notes.update(foreground_at_confirm=f.foreground, active_at_confirm=f.active)
                return f
        run.fail("Confirmation timeout")

    def inspect(self, f, *, select):
        kids = self.view.children(f)
        self.notes.update(children=inventory(kids), inventory_ns=Clock() - self.origin)
        tree = known_tree(f, kids)
        if tree is None:
            self.notes["probe"] = "passive"
            if f.module in ("Data", "Text"):
                lists = [
                    k
                    for k in kids
                    if k.visible
                    and k.enabled
                    and k.role == "list"
                    and k.key.thread == f.window.thread
                    and (f.module == "Text" or k.number in (1025, 2022, 2023, 2024, 2025, 2026))
                ]
                for item in lists[:6]:
                    check = Controls(self.view, f, item)
                    selected = check.has_selection()
                    self.notes.setdefault("list_checks", []).append(
                        dict(id=item.number, selected=selected, queries=check.work)
                    )
            return
        self.child_key = tree.key
        control = Controls(self.view, f, tree)
        self.notes.update(probe="root-only", queries=control.work)
        root = control.root()
        self.notes["root_present"] = bool(root)
        if not root:
            return
        current = control.caret()
        self.notes.update(selected_before=bool(current), root_already_selected=current == root)
        self.notes["root_seen_ns"] = Clock() - self.origin
        if not select or current == root:
            return
        # The first root is a stable positional target only. Do not claim a matching layout,
        # localized value or trigger action without an independent detail acknowledgement.
        f2 = self.observe()
        enforce(f2 == f or (f2 and f2.window == f.window), "No longer the current module")
        enforce(
            known_tree(f2, self.view.children(f2)) == tree and control.root() == root,
            "Tree or root changed before selection",
        )
        run = self.run
        if self.fixture:
            enforce(run.inspect(data_marker(f2, tree, True)), "Missing fixture data")
            run.action(Clock(), f.window, tree.key)
        self.notes.update(probe="select-first-root", selection_start_ns=Clock() - self.origin)
        accepted = control.select_root(root)
        self.notes.update(selection_return_ns=Clock() - self.origin, accepted=accepted)
        deadline = Clock() + 2_000_000_000
        f3 = self.observe()
        while not f3 and Clock() < deadline:
            time.sleep(0.01)
            f3 = self.observe()
        enforce(f3 and f3.window == f.window, "Lost frame after selection")
        kids_after = self.view.children(f3)
        enforce(known_tree(f3, kids_after) == tree, "Control replaced during selection")
        selected = bool(accepted and control.root() == root and control.caret() == root)
        self.notes.update(caret_verified=selected, caret_check_ns=Clock() - self.origin)
        self.notes["inventory_changed"] = inventory(kids_after) != self.notes["children"]
        if self.fixture:
            enforce(
                run.result(
                    data_marker(f3, tree, True),
                    selection=selected,
                    dependent=detail_enabled(kids_after),
                ),
                "Fixture action failed",
            )
        self.sample("caret", f3)

    def execute(self, *, select=False):
        f = self.wait()
        self.inspect(f, select=select)
        return self.last_frame

    def report(self):
        result = self.run.report()
        if "selection_start_ns" in self.notes:
            result["read_only"] = False
        result.update(proof=self.notes)
        return result
