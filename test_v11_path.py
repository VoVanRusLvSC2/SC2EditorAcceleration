"""Verify navigation cancellation and read-only path checks on owned synthetic trees."""

import os
import unittest
from contextlib import ExitStack
from unittest.mock import Mock, call, patch

import picker_windows as ui


class Tests(unittest.TestCase):
    def setUp(self):
        stack = ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(
            patch.dict(os.environ, SC2_V11_NATIVE_PATH="1", SC2_ACCEL_NATIVE_READBACK="1")
        )
        self.tree = 400
        self.pid = 21
        self.frame = 12
        self.is_attached = True
        self.available = True
        self.name = "Map.SC2Map"
        self.chosen = 89
        self.module = "UI"
        self.cancelled = False
        self.parts = ("A", "Раздел", "B")
        fake = dict(
            visible=lambda h: True,
            enabled=lambda h: self.available,
            pid_of=lambda h: self.pid if h in (self.tree, self.frame) else 0,
            caption=lambda h: self.module + " - [" + self.name + "] - StarCraft II Editor",
            children=lambda h: [self.tree],
            control_id=lambda h: 18,
            cls=lambda h: "SysTreeView32",
            ancestor=lambda h, k: self.frame,
            _catalog_prop=lambda h, k: self.is_attached,
            tree_message=Mock(side_effect=lambda *a: self.chosen),
            NativeTree=Mock(),
            module_candidate=Mock(return_value=self.chosen),
            selected_module_path=Mock(return_value=True),
            _checked_candidate=Mock(return_value=self.chosen),
        )
        self.base = ui._checked_candidate
        stack.enter_context(patch.multiple(ui, **fake))

    def go(self):
        return ui.navigate_module(21, 12, "Map.SC2Map", self.parts, lambda: self.cancelled)

    def test_without_com(self):
        self.assertEqual(self.go(), 89)
        ui.NativeTree.assert_not_called()
        self.assertEqual(
            ui._checked_candidate.call_args_list,
            [call(400, self.parts), call(400, self.parts, selected=True)],
        )
        self.assertEqual(
            ui.tree_message.call_args_list,
            [call(400, 0x1105), call(400, 0x110B, 9, 89), call(400, 0x110A, 9)],
        )

    def test_fallback_without_second_count(self):
        self.is_attached = False
        self.assertEqual(self.go(), 89)
        ui.NativeTree.assert_called_once_with(400)
        ui._checked_candidate.assert_not_called()
        self.assertEqual(ui.tree_message.call_args_list.count(call(400, 0x1105)), 1)

    def test_disable(self):
        for k in ("SC2_ACCEL_NATIVE_READBACK", "SC2_V11_NATIVE_PATH"):
            with patch.dict(os.environ, {k: "0"}):
                self.assertEqual(self.go(), 89)
        ui._checked_candidate.assert_not_called()
        self.assertEqual(ui.NativeTree.call_count, 2)

    def test_no_candidate_no_selection(self):
        ui._checked_candidate.return_value = None
        with self.assertRaises(ValueError):
            self.go()
        self.assertEqual(ui.tree_message.call_args_list, [call(400, 0x1105)])
        ui.NativeTree.assert_not_called()

    def test_changed_during_resolution(self):
        for key, new in [
            ("cancelled", True),
            ("module", "Data"),
            ("name", "Other.SC2Map"),
            ("is_attached", False),
            ("available", False),
            ("tree", 401),
            ("pid", 22),
        ]:
            old = getattr(self, key)

            def change(*a, **kwargs):
                setattr(self, key, new)
                return self.chosen

            ui._checked_candidate.side_effect = change
            ui.tree_message.reset_mock()
            with self.assertRaises(ValueError):
                self.go()
            self.assertEqual(ui.tree_message.call_args_list, [call(400, 0x1105)])
            setattr(self, key, old)

    def test_changed_during_readback(self):
        ui._checked_candidate.side_effect = [self.chosen, 123]
        with self.assertRaises(ValueError):
            self.go()
        self.assertEqual(ui._checked_candidate.call_count, 2)

    def test_same_id_twice(self):
        with patch.object(ui, "children", return_value=[400, 400]):
            with self.assertRaises(ValueError):
                self.go()
        ui.tree_message.assert_not_called()

    def test_bounds_without_sending(self):
        with patch.object(ui, "send") as send:
            for parts in [(), ("x",) * 49, ("a\0b",), ("",), ("a" * 2048,), ("😀" * 1024,)]:
                self.assertIsNone(self.base(400, parts))
            send.assert_not_called()

    def test_28_native_cases(self):
        from bench_v11_events import ROOT, isolated
        from bench_v11_trace import run_child

        exe = ROOT / ".work/pathproof.exe"
        if not exe.exists():
            self.skipTest("Compile test_v11_path.cpp as pathproof")
        env = {k: v for k, v in os.environ.items() if not k.startswith(("SC2_", "DXVK_", "VK_"))}
        with isolated() as (_, name):
            out = run_child([str(exe), name], env, name)
        self.assertIn("cases,28", out.splitlines())
