"""Check observer parity without launching the Editor."""
import unittest
from unittest.mock import patch
import v11_watch as watch


class OwnerTest(unittest.TestCase):
    def test_owner(self):
        for hwnd in (watch.gui.GetDesktopWindow(), 0):
            with patch.object(watch, "NATIVE_PID", False):
                expected = watch.identity(hwnd)
            with patch.object(watch, "NATIVE_PID", True):
                self.assertEqual(expected, watch.identity(hwnd))
