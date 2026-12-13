import os
import unittest
from argparse import Namespace
from pathlib import Path
from unittest.mock import patch
import test_warm_windows as base
import modules as win
from direct_open import FLAGS
from first_open import configure, choose
from warm_windows import WarmWindows, warm_order


class FirstOpen(unittest.TestCase):
    def setUp(self):
        env = patch.dict(os.environ, {})
        env.start()
        self.addCleanup(env.stop)
        self.args = Namespace(map=None)

    def test_select_each(self):
        for name in FLAGS:
            configure(self.args, name, [name])
            self.assertFalse(self.args.warm)
            self.assertEqual(self.args.module, name)
            self.assertEqual(os.environ["SC2_ACCEL_INDEX"], "on-demand")

    def test_gui(self):
        import tkinter as tk
        from tkinter import ttk
        def pick(root):
            root.withdraw()
            for widget in root.winfo_children()[0].winfo_children():
                if isinstance(widget, ttk.Checkbutton) and widget["text"]=="AI":
                    widget.invoke()
                if isinstance(widget, ttk.Button) and widget["text"]=="Overview Manager":
                    widget.invoke()
                    return
            self.fail()
        with patch.object(tk.Tk, "mainloop", pick):
            self.assertTrue(choose(self.args))
        self.assertEqual(self.args.module, "Overview Manager")
        self.assertTrue(self.args.warm)
        self.assertEqual(os.environ["SC2_ACCEL_WARM_MODULES"], "AI")

    def test_launch_without_search_index(self):
        import editor_start
        configure(self.args, "UI", [])
        with patch("sys.argv", ["start","--module","UI","Demo.SC2Map"]), \
             patch.object(editor_start, "command", return_value=["exe","-loadfile","Demo.SC2Map"]), \
             patch.object(editor_start, "start_editor", side_effect=InterruptedError) as launch, \
             patch("opening_io.prepare") as ahead, \
             patch("launch_cache.prime") as prime:
            with self.assertRaises(InterruptedError):
                editor_start.main()
            prime.assert_not_called()
            ahead.assert_called_once()
            launch.assert_called_once()

    def fixture(self, quick):
        stub = base.ModulePreparation()
        self.addCleanup(stub.doCleanups)
        stub.setUp()
        os.environ["SC2_V11_FAST_WARM"] = str(int(quick))
        stub.app = WarmWindows(81, Path("K:/Test/Demo.SC2Map"), "Terrain",
                                ",".join(FLAGS), clock=lambda:stub.now)
        return stub

    def test_busy_and_input(self):
        s = self.fixture(True)
        s.ready.side_effect = [True, False, True, True]
        for i in range(3):
            s.now = i * .075
            s.app.tick(1, lambda _:True)
        self.assertFalse(s.commands)
        s.now = .225
        s.app.tick(1, lambda _:False)
        self.assertEqual(s.app.reason, "interrupted")
        self.assertFalse(s.commands)

    def test_document(self):
        s = self.fixture(True)
        s.app.tick(1, lambda _:True)
        s.now = .075
        s.windows[0] = (1,s.title("Terrain").replace("Demo","Other"))
        s.app.tick(1, lambda _:True)
        self.assertEqual(s.app.reason, "document-changed")
        self.assertFalse(s.commands)

    def route(self, quick, delay):
        s = self.fixture(quick)
        names = list(FLAGS)
        ready_at = delay
        with patch.multiple(win, count=lambda m:1 if m==1 else len(names),
                            caption=lambda m,i:"Modules" if m==1 else names[i]):
            for i in range(500):
                s.now = i*.075
                s.ready.return_value = i>=ready_at
                before = len(s.commands)
                s.app.tick(1, lambda _:True)
                if s.app.reason:
                    break
                if before<len(s.commands):
                    n = s.commands[-1][2]-10
                    s.active = n+1
                    s.windows = [(n+1,s.title(names[n]))]
                    ready_at = i+1+delay
        self.assertEqual(s.app.reason, "complete")
        self.assertEqual(s.app.completed, names+[names[0]])
        self.assertEqual(len(s.commands), len(names))
        return round(s.now*1000)

    def test_simulation(self):
        for delay in range(6):
            normal = self.route(False, delay)
            quick = self.route(True, delay)
            self.assertLessEqual(quick, normal)
            if not delay:
                self.assertLess(quick, normal)
            print("simulated delay, normal, quick (ms)", delay*75, normal, quick)
