"""Synthetic foreground, ownership, activity, and pause checks. No system input."""

import ctypes as c
import os
import threading
import unittest
from concurrent.futures import ThreadPoolExecutor
from types import SimpleNamespace
from unittest.mock import Mock, patch

import modules as win
import workload as work


class Activity(unittest.TestCase):
    def setUp(self):
        with patch.dict(os.environ, {"SC2_V11_ACTIVITY": "1"}):
            self.probe = work._Activity()
        p = self.probe
        self.focus = 11
        self.pid = 21
        self.owners = {11: self.pid, 12: self.pid, 13: 333}
        self.now = 2000
        self.last = 1600
        self.flags = 0
        self.fields = {}
        self.owner = 0
        self.enabled = True
        p.ui = SimpleNamespace(
            foreground=Mock(side_effect=lambda: self.focus),
            pid_of=Mock(side_effect=lambda h: self.owners.get(h, 0)),
            owner=Mock(side_effect=lambda h, k: self.owner),
        )
        p.win = SimpleNamespace(
            ThreadInfo=win.ThreadInfo,
            get_pid=Mock(return_value=100),
            gui_thread=Mock(side_effect=self.state),
            enabled=Mock(side_effect=lambda h: self.enabled),
            kernel=SimpleNamespace(GetTickCount=Mock(side_effect=lambda: self.now)),
        )
        p.last_input = Mock(side_effect=self.input_age)
        p.get_prop = Mock(return_value=None)

    def state(self, tid, ptr):
        self.assertEqual(tid, 100)
        details = ptr._obj
        self.assertEqual(details.cbSize, c.sizeof(details))
        details.active = self.focus
        details.flags = self.flags
        for key, value in self.fields.items():
            setattr(details, key, value)
        return True

    def input_age(self, ptr):
        self.assertEqual(ptr._obj.cbSize, c.sizeof(ptr._obj))
        ptr._obj.dwTime = self.last
        return True

    def test_idle_active_and_wrap(self):
        for now, last, expected in [
            (1000, 661, True),
            (1000, 660, False),
            (0, 0, True),
            (0x100000020, 0xFFFFFFF0, True),
            (10, 11, False),
            (-100, -120, True),
        ]:
            with self.subTest(now=now, last=last):
                self.now, self.last = now, last
                self.assertEqual(self.probe.sample(self.pid), expected)

    def test_legacy_properties(self):
        p = self.probe
        p.extended = False
        for age in (0, 15, 339, 340, 500):
            p.get_prop.return_value = self.now - age
            self.assertEqual(p.sample(self.pid), age < 340)
        p.last_input.assert_not_called()
        p.get_prop.return_value = None
        self.fields = {"capture": 12}
        self.assertTrue(p.sample(self.pid))

    def test_background_or_unowned(self):
        for h, pid in [(13, self.pid), (None, self.pid), (99, self.pid), (11, 0)]:
            self.focus = h
            self.assertFalse(self.probe.sample(pid))
        self.probe.last_input.assert_not_called()
        self.probe.get_prop.assert_not_called()
        self.probe.win.gui_thread.assert_not_called()

    def test_menu_drag_and_transition(self):
        for key in ("capture", "moveSize", "menuOwner", "active"):
            self.fields = {key: 12}
            self.assertTrue(self.probe.sample(self.pid))
        self.fields = {}
        for flag in (2, 4, 8, 16):
            self.flags = flag
            self.assertTrue(self.probe.sample(self.pid))
        self.probe.last_input.assert_not_called()
        self.flags = 1
        self.assertFalse(self.probe.sample(self.pid))

    def test_modal_owner(self):
        self.owner = 12
        self.enabled = False
        self.assertTrue(self.probe.sample(self.pid))
        self.probe.last_input.assert_not_called()
        self.enabled = True
        self.assertFalse(self.probe.sample(self.pid))
        self.owner = 13
        self.enabled = False
        self.assertFalse(self.probe.sample(self.pid))

    def test_stale_foreground(self):
        self.probe.ui.foreground.side_effect = [11, 13]
        self.assertTrue(self.probe.sample(self.pid))
        self.probe.last_input.assert_not_called()

    def test_reused_handle(self):
        self.probe.ui.pid_of.side_effect = [self.pid, 333]
        self.assertTrue(self.probe.sample(self.pid))
        self.probe.last_input.assert_not_called()

    def test_unavailable_age_stops_warming(self):
        self.probe.last_input.side_effect = None
        self.probe.last_input.return_value = False
        self.assertTrue(self.probe.sample(self.pid))
        self.probe.win.gui_thread.side_effect = None
        self.probe.win.gui_thread.return_value = False
        self.assertTrue(self.probe.sample(self.pid))

    def test_real_call_surface_is_cached(self):
        with patch.object(work, "_activity", self.probe):
            self.last = self.now
            self.assertTrue(work.editor_activity(self.pid))
            self.last -= 340
            self.assertFalse(work.editor_activity(self.pid))

    def test_background_paused_then_resumed(self):
        with patch.dict(os.environ, {"SC2_ACCEL_ADAPTIVE": "1"}):
            time = [1.0]
            q = work.WorkBudget(lambda: time[0])
            self.last = self.now
            if self.probe.sample(self.pid):
                q.interact()
            entered = threading.Event()
            resumed = threading.Event()

            def worker():
                entered.set()
                q.checkpoint()
                with q.slots(4, 4) as slots:
                    resumed.set()
                    return slots

            with ThreadPoolExecutor(1) as pool:
                job = pool.submit(worker)
                try:
                    self.assertTrue(entered.wait(2))
                    self.assertFalse(resumed.wait(0.04))
                    with q.slots(4, 4, foreground=True) as slots:
                        self.assertEqual(slots, 2)
                    q.checkpoint(demand=lambda: 1)
                finally:
                    with q.condition:
                        time[0] += 1
                        q.condition.notify_all()
                self.assertEqual(job.result(timeout=2), 4)
                self.assertEqual(q.used, 0)

    def test_warm_cancels_before_dispatch(self):
        from model_picker import Picker

        p = object.__new__(Picker)
        p.window = None
        p.warm = Mock()
        p.stop_warm = Mock()
        self.fields = {"menuOwner": 12}
        p.advance_warm(self.probe.sample(self.pid))
        p.warm.tick.assert_not_called()
        p.stop_warm.assert_called_once_with("interrupted")
