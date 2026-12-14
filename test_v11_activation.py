"""Verify registration choices only with fake process handles. No target programs are run."""

import os
import unittest
from unittest.mock import MagicMock, patch, call

import catalog_launch as launch


class Setup(unittest.TestCase):
    def assert_launch(self, flag, hook_type=None, commands="1", secondary=49):
        proc, thread, dll, user = [MagicMock() for _ in range(4)]
        user.SetWindowsHookExW.side_effect = [48, secondary]
        environment = {"SC2_V11_DISPATCH": flag, "SC2_V16_COMMANDS":commands, "SC2_V16_GRID":commands, "SC2_V14_ASSETS":"1"}
        with (
            patch.dict(os.environ, environment),
            patch.object(launch, "compatibility", return_value="compatible"),
            patch.object(launch.c, "WinDLL", side_effect=[dll, user]),
            patch("win32process.CreateProcess", return_value=(proc, thread, 56, 64)) as start,
        ):
            observer=MagicMock()
            with launch.start_editor(["Dummy.exe"],on_hook=observer) as pid:
                self.assertEqual(pid, 56)
            start.assert_called_once()
            observer.assert_called_once_with("hook-registered",pid=56,tid=64)
            hook = dll.EditorLayoutTest if hook_type == 5 else dll.EditorCatalogMessage
            expected = [call(hook_type, hook, dll._handle, 64)]
            cleanup = [call(48)]
            if hook_type == 5 and commands != "0":
                expected.append(call(3, dll.EditorCommands16, dll._handle, 64))
                if secondary:
                    cleanup.insert(0, call(secondary))
            self.assertEqual(user.SetWindowsHookExW.call_args_list, expected)
            self.assertEqual(user.UnhookWindowsHookEx.call_args_list, cleanup)
            thread.Close.assert_called_once()
            proc.Close.assert_called_once()

    def test_experiments_require_opt_in(self):
        env = {}
        launch.control_defaults(env)
        self.assertEqual((env["SC2_V16_TREE"],env["SC2_V16_CELLS"]), ("0","0"))
        env = {"SC2_V16_TREE":"1","SC2_V16_CELLS":"1"}
        launch.control_defaults(env)
        self.assertEqual((env["SC2_V16_TREE"],env["SC2_V16_CELLS"]), ("1","1"))

    def test_scoped(self):
        self.assert_launch("1", 5)

    def test_command_opt_out(self):
        self.assert_launch("1", 5, commands="0")

    def test_missing_command_hook_still_closes_primary(self):
        self.assert_launch("1", 5, secondary=0)

    def test_legacy(self):
        self.assert_launch("0", 4)

    def test_disabled_never_registers(self):
        with (
            patch.dict(os.environ, SC2_ACCEL_CATALOG="0", SC2_V11_DISPATCH="1"),
            patch.object(launch.c, "WinDLL") as dll,
            patch.object(launch.subprocess, "Popen") as start,
        ):
            with launch.start_editor(["Dummy.exe"]) as pid:
                self.assertEqual(pid, start.return_value.pid)
            dll.assert_not_called()
            start.assert_called_once()

    def test_unknown_never_registers(self):
        with (
            patch.dict(os.environ, SC2_ACCEL_CATALOG="1", SC2_V11_DISPATCH="1"),
            patch.object(launch.c, "WinDLL") as dll,
            patch.object(launch.subprocess, "Popen") as start,
        ):
            with launch.start_editor([__file__]) as pid:
                self.assertEqual(pid, start.return_value.pid)
            dll.assert_not_called()
            start.assert_called_once()


if __name__ == "__main__":
    unittest.main()
