"""No external windows. Simulate owner changes across a bounded query."""

import unittest
from types import SimpleNamespace
from unittest.mock import Mock, patch

import anchor_gate as gate


class GateTests(unittest.TestCase):
    def setUp(self):
        self.tool = SimpleNamespace(pid=99, private=False, valid_doc=Mock(return_value=True))
        self.state = gate.FirstAnchor()
        self.frame = 400
        self.title = "UI - [Test.SC2Map] - StarCraft II Editor"
        self.fields = {
            "pid_of": 99,
            "visible": True,
            "enabled": True,
            "caption": self.title,
            "foreground": 400,
        }
        self.probe = self.replace(gate, "responsive", True)
        self.active = self.replace(gate.win, "active_frame", True)
        self.ui = {k: self.replace(gate.ui, k, v) for k, v in self.fields.items()}

    def replace(self, owner, name, default):
        p = patch.object(owner, name, return_value=default)
        self.addCleanup(p.stop)
        return p.start()

    def ready(self):
        return self.state.ready(self.tool, self.frame, self.title)

    def test_idle_only(self):
        self.assertTrue(self.ready())
        self.probe.assert_called_once_with(400)
        self.assertTrue(self.ready())
        self.assertEqual(self.probe.call_count, 2)
        self.assertEqual(self.tool.valid_doc.call_count, 4)
        self.assertEqual(self.state.retry_ms(), 150)

    def test_backoff(self):
        self.probe.return_value = False
        for expected in [40] * 4 + [80] * 4 + [150] * 12:
            self.assertFalse(self.ready())
            self.assertEqual(self.state.retry_ms(), expected)
        self.probe.return_value = True
        self.assertTrue(self.ready())
        self.assertEqual(self.state.misses, 0)

    def test_stale_before(self):
        for name, value in self.fields.items():
            f = self.ui[name]
            f.return_value = False
            with self.subTest(name=name):
                self.assertFalse(self.ready())
            f.return_value = value
        self.probe.assert_not_called()

    def test_stale_after(self):
        for name, value in self.fields.items():
            f = self.ui[name]
            f.side_effect = [value, False]
            with self.subTest(name=name):
                self.assertFalse(self.ready())
            f.side_effect = None
        self.assertEqual(self.probe.call_count, len(self.fields))

    def test_document_and_focus(self):
        self.active.side_effect = [True, False]
        self.assertFalse(self.ready())
        self.active.side_effect = None
        self.tool.valid_doc.side_effect = [True, False]
        self.assertFalse(self.ready())

    def test_other_desktop(self):
        self.tool.private = True
        self.ui["foreground"].return_value = 900
        self.assertTrue(self.ready())
        self.ui["foreground"].assert_not_called()
        self.active.assert_not_called()
        self.ui["pid_of"].return_value = 34
        self.assertFalse(self.ready())

    def test_only_null(self):
        with patch.object(gate.win, "send_timeout", return_value=0) as send:
            # Exercise the unpatched function through a separate saved reference.
            self.assertFalse(original(233))
            self.assertEqual(send.call_args.args[:-1], (233, 0, 0, 0, 2, 2))


original = gate.responsive

if __name__ == "__main__":
    unittest.main()
