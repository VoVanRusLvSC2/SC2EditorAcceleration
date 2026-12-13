"""Replay readiness sequences without importing the editor or creating a graphics device."""

import json
import unittest
from dataclasses import replace
from pathlib import Path

from v11_baseline import analyze
from v11_readiness import (
    Attempt,
    Evidence,
    Frame,
    InvalidRun,
    Observation,
    Route,
    WindowLifetimes,
)


class WindowChecks(unittest.TestCase):
    def setUp(self):
        self.live = WindowLifetimes(111, 222)
        self.root = self.live.bind(333, 444, 111, 222)
        self.child = self.live.bind(555, 444, 111, 222)
        self.second = self.live.bind(666, 444, 111, 222)
        self.document = "private-name.SC2Map"
        self.frame = Frame(self.root, "UI", self.document)
        self.content = Evidence(170, self.root, self.child, self.document, "UI", True, True, True)
        self.run1 = self.new()

    def new(self, route=Route.OPEN, **params):
        return Attempt(
            owner=self.live.owner,
            document=self.document.upper(),
            module="UI",
            start=100,
            route=route,
            **params,
        )

    def shown(self, run, frame=None, tick=120):
        frame = frame or self.frame
        self.assertEqual(frame, run.snapshot(Observation(tick, (frame,))))
        self.assertTrue(run.response(tick + 10, frame, True))

    def shown_twice(self, run):
        self.shown(run)
        self.shown(run, tick=150)

    def action(self, run):
        self.shown_twice(run)
        self.assertTrue(run.inspect(self.content))
        run.action(180, self.root, self.child)

    def test_multiple_readiness_points(self):
        run = self.run1
        self.action(run)
        self.assertFalse(
            run.result(replace(self.content, tick=220), selection=True, dependent=False)
        )
        self.assertFalse(
            run.result(replace(self.content, tick=221), selection=False, dependent=True)
        )
        self.assertTrue(run.result(replace(self.content, tick=230), selection=True, dependent=True))
        self.assertTrue(run.result(replace(self.content, tick=240), selection=True, dependent=True))
        row = run.report()
        self.assertEqual(
            row["offset_ns"],
            dict(
                title=20,
                visible=20,
                menu=20,
                eligible=20,
                reply=30,
                confirm=60,
                control=70,
                content=70,
                action=80,
                verified=130,
            ),
        )
        self.assertTrue(row["verified"])
        self.assertEqual(row["useful_ns"], 130)
        self.assertFalse(row["read_only"])
        self.assertNotIn(self.document, json.dumps(row))
        self.assertNotIn("hwnd", json.dumps(row).lower())

    def test_readonly_result_not_counted_as_an_action(self):
        r = self.run1
        self.shown_twice(r)
        self.assertTrue(r.inspect(self.content))
        row = r.report()
        self.assertTrue(row["confirmed"])
        self.assertTrue(row["read_only"])
        self.assertFalse(row["verified"])
        self.assertIsNone(row["useful_ns"])

    def test_a_single_reply_is_not_enough(self):
        r = self.run1
        self.shown(r)
        self.assertTrue(r.inspect(self.content))
        r.action(180, self.root, self.child)
        self.assertTrue(r.result(replace(self.content, tick=200), selection=True, dependent=True))
        self.assertIsNone(r.report()["useful_ns"])
        self.shown(r, tick=210)
        self.assertEqual(r.report()["useful_ns"], 100)

    def test_order_and_modal(self):
        r = self.run1
        old = Frame(self.second, "Text", self.document)
        self.assertIsNone(r.snapshot(Observation(101, (old, self.frame))))
        self.assertIsNone(r.snapshot(Observation(102, (self.frame, old), True)))
        for tick, update in enumerate(
            (dict(iconic=True), dict(visible=False), dict(enabled=False), dict(menu=False)), 103
        ):
            self.assertIsNone(r.snapshot(Observation(tick, (replace(self.frame, **update),))))
        self.shown(r, tick=111)
        self.assertEqual(r.report()["offset_ns"]["title"], 1)
        self.assertEqual(r.report()["offset_ns"]["eligible"], 11)
        self.assertEqual(r.report()["blocked"], 1)

    def test_modal_during_action(self):
        r = self.run1
        self.action(r)
        self.assertIsNone(r.snapshot(Observation(210, (), True)))
        with self.assertRaises(InvalidRun):
            r.result(replace(self.content, tick=230), selection=True, dependent=True)

    def test_invalid_frame(self):
        for changed in (
            dict(module="Data"),
            dict(document="other.sc2map"),
            dict(window=self.second),
            dict(window=replace(self.root, pid=112)),
        ):
            r = self.new()
            r.snapshot(Observation(120, (self.frame,)))
            with self.assertRaises(InvalidRun):
                r.response(130, replace(self.frame, **changed), True)
            with self.assertRaises(InvalidRun):
                r.snapshot(Observation(140, (self.frame,)))
            self.assertIsNotNone(r.report()["error"])

    def test_duplicate_frame(self):
        for second in (self.frame, replace(self.frame, window=self.second)):
            with self.assertRaises(InvalidRun):
                self.new().snapshot(Observation(120, (self.frame, second)))

    def test_empty_content(self):
        for allow in (True, False):
            r = self.new(empty_ok=allow)
            self.shown_twice(r)
            self.assertEqual(r.inspect(replace(self.content, empty=True)), allow)
            self.assertEqual("content" in r.marks, allow)

    def test_mismatched_content(self):
        for changed in (
            dict(frame=self.second),
            dict(document="foreign.sc2map"),
            dict(module="Data"),
            dict(control=replace(self.child, created=223)),
        ):
            r = self.new()
            self.shown_twice(r)
            with self.assertRaises(InvalidRun):
                r.inspect(replace(self.content, **changed))

    def test_disabled_or_wrong_rows(self):
        for changed in (dict(enabled=False), dict(visible=False), dict(expected=False)):
            r = self.new()
            self.shown_twice(r)
            self.assertFalse(r.inspect(replace(self.content, **changed)))
            with self.assertRaises(InvalidRun):
                r.action(180, self.root, self.child)

    def test_recheck_before_action(self):
        r = self.run1
        self.shown_twice(r)
        r.inspect(self.content)
        r.snapshot(Observation(175, (self.frame,)))
        with self.assertRaises(InvalidRun):
            r.action(180, self.root, self.child)

    def test_replaced_before_and_after_first_response(self):
        r = self.run1
        r.snapshot(Observation(120, (self.frame,)))
        self.assertFalse(r.response(130, self.frame, False))
        changed = replace(self.frame, window=self.second)
        self.shown(r, changed, tick=140)
        self.assertEqual(r.report()["revisions"], 1)
        self.assertEqual(r.report()["offset_ns"]["eligible"], 40)
        with self.assertRaises(InvalidRun):
            r.snapshot(Observation(160, (self.frame,)))

    def test_handle_recycling(self):
        self.assertTrue(self.live.current(self.root))
        self.assertEqual(self.root, self.live.bind(333, 444, 111, 222))
        self.live.invalidate(333)
        recreated = self.live.bind(333, 444, 111, 222)
        self.assertFalse(self.live.current(self.root))
        self.assertNotEqual(recreated, self.root)
        other = self.live.bind(333, 445, 111, 222)
        self.assertNotEqual(recreated, other)
        self.assertTrue(self.live.current(other))
        with self.assertRaises(InvalidRun):
            self.live.bind(333, 445, 111, 223)
        self.assertFalse(self.live.current(other))

    def test_lost_control(self):
        r = self.run1
        self.action(r)
        with self.assertRaises(InvalidRun):
            r.result(
                replace(self.content, tick=200, control=replace(self.child, generation=99)),
                selection=True,
                dependent=True,
            )

    def test_distinct_routes(self):
        for route in Route:
            strict = route in (Route.SHOW, Route.RETURN, Route.REOPEN)
            if strict:
                with self.assertRaises(InvalidRun):
                    self.new(route)
            ref = self.second if route is Route.REOPEN else self.root
            r = self.new(route, reference=ref if strict else None)
            self.shown_twice(r)
            self.assertEqual(r.report()["route"], route.value)
        for route, ref in [
            (Route.RETURN, self.second),
            (Route.SHOW, self.second),
            (Route.REOPEN, self.root),
        ]:
            with self.assertRaises(InvalidRun):
                self.shown(self.new(route, reference=ref))

    def test_clock_reversal(self):
        r = self.run1
        self.shown(r)
        with self.assertRaises(InvalidRun):
            r.snapshot(Observation(129, (self.frame,)))

    def test_offline_primary(self):
        folder = Path(__file__).parent
        actual = analyze(folder / "evidence-v10/primary")
        self.assertEqual(
            actual, json.loads((folder / "evidence-v11/desktop-baseline.json").read_text("utf8"))
        )
        self.assertGreater(actual["difference_ui_s"]["command_to_observed_caption"], 3.6)
        self.assertLess(abs(actual["difference_ui_s"]["observed_caption_to_first_response"]), 0.002)


if __name__ == "__main__":
    unittest.main()
