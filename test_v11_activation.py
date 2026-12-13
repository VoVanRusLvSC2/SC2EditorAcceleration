"""Verify registration choices only with fake process handles. No target programs are run."""

import os
import unittest
from unittest.mock import MagicMock, patch

import catalog_launch as launch


class Setup(unittest.TestCase):
    def assert_launch(self, flag, hook_type=None):
        proc, thread, dll, user = [MagicMock() for _ in range(4)]
        user.SetWindowsHookExW.return_value = 48
        environment = {"SC2_V11_DISPATCH": flag}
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
            user.SetWindowsHookExW.assert_called_once_with(hook_type, hook, dll._handle, 64)
            user.UnhookWindowsHookEx.assert_called_once_with(48)
            thread.Close.assert_called_once()
            proc.Close.assert_called_once()

    def test_scoped(self):
        self.assert_launch("1", 5)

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
