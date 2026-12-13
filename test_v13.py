"""Ordinary session, launch lifetime, marker privacy, and concurrent I/O. No UI."""
from contextlib import contextmanager
import os
from pathlib import Path
import tempfile
import threading
import time
import unittest
from unittest.mock import patch, Mock

import catalog_launch
import editor_start
import session13 as s
import session_summary as summary
from direct_open import FLAGS


class Session(unittest.TestCase):
    def setUp(self):
        self.home=Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.enterContext(patch.dict(os.environ,{},clear=True))
        self.game=self.enterContext(patch("project_paths.GAME",self.home))
        self.exe=self.home/"Support64"/"SC2Editor_x64.exe"
        self.exe.parent.mkdir()
        self.exe.touch()

    def test_normal_lifetime(self):
        events=[]
        @contextmanager
        def start(command):
            self.assertEqual(command,[str(self.exe),"-product","SC2"])
            events.append("launch")
            try:
                yield 52
            finally:
                events.append("exit")
        def observe(pid,started,log):
            self.assertEqual(pid,52)
            events.append("monitor")
        with patch("sys.argv",["editor_start.py"]),patch.object(editor_start,"start_editor",start), \
             patch.object(s,"monitor",observe),patch("first_open.choose") as chooser:
            editor_start.main()
            chooser.assert_not_called()
        self.assertEqual(events,["launch","monitor","exit"])

    def test_visible_names(self):
        calls=[]
        obs=s.Observations(time.perf_counter(),lambda name,**kw:calls.append((name,kw)))
        probe=Mock(return_value=True)
        for i,k in enumerate(FLAGS):
            title=k+" - [PrivateName.SC2Map] - StarCraft II Editor"
            for j in range(3):
                obs.visit(i,title,time.perf_counter(),probe)
        self.assertEqual(obs.seen,set(FLAGS))
        self.assertEqual(probe.call_count,9)
        self.assertNotIn("PrivateName",str(calls))
        self.assertEqual(s.module_name("Триггеры - [x] - StarCraft II Editor"),"Triggers")
        self.assertIsNone(s.module_name("Unrelated dialog"))

    def test_busy_reopen(self):
        calls=[]
        obs=s.Observations(time.perf_counter(),lambda name,**kw:calls.append((name,kw)))
        probe=Mock(side_effect=[False,True,True])
        for h in (1,1,2):
            obs.visit(h,"Triggers - [x] - StarCraft II Editor",time.perf_counter(),probe)
        self.assertEqual([x["first"] for k,x in calls if k=="window-replied"],[True,False])

    def test_two_workers(self):
        barrier=threading.Barrier(2)
        done=threading.Event()
        results=set()
        lock=threading.Lock()
        def read(root,role,cancel):
            barrier.wait(timeout=3)
            return 15
        def log(name,**kw):
            with lock:
                results.add(kw["group"])
                if len(results)==2:
                    done.set()
        with patch.object(s,"read_group",read):
            s.warm_install(log)
            self.assertTrue(done.wait(4))
        self.assertEqual(results,{"runtime","index"})

    def test_read_budget(self):
        folder=self.home/"SC2Data"/"data"
        folder.mkdir(parents=True)
        for i in range(34):
            (folder/f"{i:010x}.idx").write_bytes(b"abc")
        self.assertEqual(s.read_group(self.home,"index",threading.Event()),96)
        cancel=threading.Event()
        cancel.set()
        self.assertEqual(s.read_group(self.home,"index",cancel),0)
        self.assertEqual(s.read_group(self.home,"runtime",threading.Event()),0)

    def test_fallback(self):
        e={"SC2_V13_DENSE":"0"}
        catalog_launch.control_defaults(e)
        self.assertEqual(e["SC2_V11_TREE_SHAPE"],"5")
        e={"SC2_V12_FLAT":"0"}
        catalog_launch.control_defaults(e)
        self.assertEqual(e["SC2_V11_TREE_BATCH"],"0")

    def test_summary(self):
        with patch.object(s,"__file__",str(self.home/"session13.py")):
            s.start_report()
        path=Path(os.environ["SC2_V13_MARKS"])
        catalog_launch.record("compatibility",reason="compatible")
        catalog_launch.record("hook-registered")
        catalog_launch.record("window-replied",module="Triggers",first=True,sinceLaunchMs=400,sinceSeenMs=55)
        path.write_text("100,batch-begin,28,150\\n180,batch-end,28,2900\\n".replace("\\n","\n"))
        summary.finish()
        result=path.with_suffix(".txt").read_text("utf-8-sig")
        self.assertIn("Triggers | 400 | 55",result)
        self.assertIn("80 | конец пакета | 28 | 2900",result)

    def test_disabled_report(self):
        os.environ["SC2_V13_REPORT"]="0"
        s.start_report()
        self.assertNotIn("SC2_V13_MARKS",os.environ)
        self.assertNotIn("SC2_ACCEL_LAUNCH_LOG",os.environ)
