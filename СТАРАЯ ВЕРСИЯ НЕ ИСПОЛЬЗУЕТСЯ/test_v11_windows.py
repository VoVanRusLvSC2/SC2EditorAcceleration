"""Local-only fixture and counter tests. No editor or graphics workload."""

import json
import os
import time
import unittest
import uuid
from pathlib import Path
from unittest.mock import patch

import win32api

from bench_v11_events import LAB, check_action, isolated, launch, one_control
from counters import snapshot
from v11_metrics import Counters, delta
from v11_readiness import InvalidRun, Route
from v11_watch import Clock, EventStream, WindowView, identity


class MetricTests(unittest.TestCase):
    def setUp(self):
        self.pid = os.getpid()
        self.created = snapshot(self.pid)["created"]
        self.process = win32api.GetCurrentProcess()

    def test_self(self):
        t = Clock()
        with Counters(self.process, self.pid, self.created, win32api.GetCurrentThreadId()) as m:
            a = m.sample(t)
            total = sum(i * i for i in range(50000))
            b = m.sample(t)
        self.assertGreater(total, 0)
        self.assertGreater(b["private"], 0)
        self.assertGreater(b["peak_rss"], 0)
        self.assertGreater(a["handles"], 0)
        self.assertGreater(a["priority"], 0)
        self.assertIn("ui_cycles", a)
        d = delta(a, b)
        self.assertGreater(d["ui_cycles"], 0)
        self.assertGreater(d["elapsed_ns"], 0)
        with self.assertRaises(InvalidRun):
            m.sample(t)

    def test_wrong_process(self):
        with self.assertRaises(InvalidRun):
            Counters(self.process, self.pid, self.created + 1)
        with self.assertRaises(InvalidRun):
            Counters(self.process, self.pid + 1, self.created)

    def test_bad_counter_progress(self):
        a, b = dict(at=5, kernel_ns=100), dict(at=7, kernel_ns=90)
        with self.assertRaises(InvalidRun):
            delta(a, b)
        with self.assertRaises(InvalidRun):
            delta(a, a)
        self.assertEqual(
            delta(dict(at=0, private=10), dict(at=1, private=6)), dict(elapsed_ns=1, private=-4)
        )

    def test_no_counter_leaks(self):
        with Counters(self.process, self.pid, self.created) as own:
            before = own.sample(0)
            for _ in range(200):
                with Counters(
                    self.process, self.pid, self.created, win32api.GetCurrentThreadId()
                ) as m:
                    m.sample(0)
            after = own.sample(0)
        self.assertEqual(before["handles"], after["handles"])

    def test_event_filter(self):
        e = EventStream(self.pid, self.created, capacity=32)
        with patch("v11_watch.identity", return_value=(222, self.pid)):
            for child, objectid, event in ((1, 0, 0x8000), (0, -4, 0x8000), (0, 0, 0x8009)):
                e._receive(0, event, 100, objectid, child, 222, 0)
            self.assertEqual(e.notices, [])
            for _ in range(34):
                e._receive(0, 0x8002, 100, 0, 0, 222, 0)
            key = e.windows.live[100]
            e._receive(0, 0x8001, 100, 0, 0, 222, 0)
        self.assertFalse(e.windows.current(key))
        self.assertEqual(e.dropped, 3)
        self.assertEqual(len(e.notices), 32)
        self.assertIsNone(e.error)

    def test_missing_event_pid(self):
        for pid in (0, -1, 2**32):
            with self.assertRaises(ValueError):
                EventStream(pid, self.created)
        with self.assertRaises(InvalidRun):
            with EventStream(self.pid, self.created + 1):
                self.fail("Reused pid accepted")


def drain_until(stream, condition, timeout=2):
    stop = time.monotonic() + timeout
    while time.monotonic() < stop:
        stream.pump()
        if condition():
            return
        time.sleep(0.002)
    raise InvalidRun("Lifecycle timeout")


def scenario(output, cycles):
    """Real window creation, hide, re-show and destroy under a new generation."""
    folder = LAB / uuid.uuid4().hex
    start = Clock()
    rows = []
    with isolated() as (desk, name), launch(name, folder) as app:
        tid, _ = identity(app.hwnd)
        with (
            EventStream(app.pid, app.created) as stream,
            Counters(app.process, app.pid, app.created, tid) as m,
        ):
            view = WindowView(stream, desk)
            previous = None
            for i in range(cycles):
                a = m.sample(start)
                origin = app.post("open", i % 2, 64)
                row, key = check_action(
                    view,
                    stream.windows.owner,
                    origin,
                    64,
                    0.002,
                    Route.OPEN if previous is None else Route.REOPEN,
                    previous,
                )
                # Retain handle identity on hide. Treat a new generation as a different frame.
                if previous is not None and stream.windows.current(previous):
                    raise InvalidRun("Prior frame still tracked")
                if row["useful_ns"] is None:
                    raise InvalidRun("Missing first selection")
                first = m.sample(start)
                app.post("stow")
                app.wait()
                stream.pump()
                if any(f.visible for f in view.collect().frames):
                    raise InvalidRun("Visible after hide")
                tick = app.post("resume")
                until = time.monotonic() + 2
                while time.monotonic() < until:
                    seen = [f for f in view.collect().frames if f.visible and f.window == key]
                    if seen and view.probe(seen[0])[1]:
                        child = one_control(view.children(seen[0]), "label", 470)
                        if not child.enabled:
                            raise InvalidRun("First selection lost during hide")
                        break
                    time.sleep(0.001)
                else:
                    raise InvalidRun("Return timed out")
                resume = Clock() - tick
                app.post("recycle", 0, 16)
                app.wait()
                drain_until(stream, lambda: not stream.windows.current(key))
                seen = view.collect()
                if len(seen.frames) != 1 or seen.frames[0].window == key:
                    raise InvalidRun("Regenerated frame missing")
                previous = seen.frames[0].window
                app.post("dismiss")
                app.wait()
                drain_until(stream, lambda: not stream.windows.current(previous))
                b = m.sample(start)
                rows.append(
                    dict(
                        cycle=i,
                        ready=row,
                        return_ns=resume,
                        first=delta(a, first),
                        total=delta(a, b),
                        after=b,
                    )
                )
            stream.confirm()
            stats = view.summary()
    report = dict(count=len(rows), cycles=rows, stats=stats)
    if output:
        with Path(output).open("x", encoding="utf8", newline="\n") as f:
            json.dump(report, f, indent=2)
            f.write("\n")
    return report


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exercise", type=int)
    parser.add_argument("--save", type=Path)
    opt = parser.parse_args()
    if opt.exercise is not None:
        if not 1 <= opt.exercise <= 250:
            parser.error("Choose 1 to 250 cycles")
        output = scenario(opt.save, opt.exercise)
        print(output["count"], output["stats"])
    else:
        unittest.main(argv=["test_v11_windows"])
