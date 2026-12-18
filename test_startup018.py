from contextlib import ExitStack
from pathlib import Path
import tempfile
import threading
import unittest
from unittest.mock import patch

import acceleration018 as app
import startup018 as start


class ReadPlans(unittest.TestCase):
    def test_merge_overlap_and_partial_final_page(self):
        plan=start.schedule(8200,[(0,1),(3,2),(4090,12),(8199,1)])
        self.assertEqual(plan.regions,((0,8200),))
        self.assertEqual(plan.selected,4)

    def test_budget_and_priority(self):
        plan=start.schedule(16384,[(4096,4097),(12345,1),(0,1)],4096)
        self.assertEqual(plan.regions,((12288,4096),))
        self.assertEqual(plan.selected,1)
        self.assertEqual(plan.matched,3)
        for span in ((0,-1),(-1,1),(8191,2)):
            with self.assertRaises(ValueError):
                start.schedule(8192,[span])

    def test_entry_names(self):
        names=["Triggers","TRIGGERS","model.m3","a.SC2Layout","t3HeightMap",
               "text.txt","file.xml","bad\0.xml","a"*300+".xml"]
        layout=list(start.wanted(names,"UI"))
        self.assertNotIn("model.m3",layout)
        self.assertNotIn("t3HeightMap",layout)
        self.assertEqual(sum(name.lower()=="triggers" for name in layout),1)
        self.assertLess(layout.index("a.SC2Layout"),layout.index("text.txt"))
        self.assertFalse(any("\0" in x or len(x)>258 for x in layout))
        self.assertIn("t3HeightMap",list(start.wanted(names,"Terrain")))

    def test_cancel_changed_and_local_only(self):
        with tempfile.TemporaryDirectory() as d:
            src=Path(d)/"map.SC2Map"
            src.write_bytes(b"x"*8192)
            stop=threading.Event()
            self.assertEqual(start.read_map(src,"Text",stop)["bytes"],8192)
            stop.set()
            self.assertEqual(start.read_map(src,"Data",stop)["status"],"cancelled")
            stop.clear()
            with patch.object(start,"_same",return_value=False):
                self.assertEqual(start.read_map(src,"Text",stop)["status"],"changed")
            with patch.object(start,"local",return_value=False):
                self.assertEqual(start.read_map(src,"UI",stop)["status"],"skipped")

    def test_worker_failure_does_not_escape(self):
        records=[]
        group=start.Startup(lambda event,**kw:records.append((event,kw)))
        with patch.object(start,"read_map",side_effect=ValueError("test")):
            group.start(Path("x"),"Text",("map-open",),2)
            group.close(2)
        self.assertEqual(records[0][1]["status"],"unavailable")
        self.assertTrue(group.stop.is_set())


class Launcher(unittest.TestCase):
    def setUp(self):
        guard=ExitStack()
        self.addCleanup(guard.close)
        guard.enter_context(patch.dict(app.os.environ,SC2_V18_STABLE_HOST="1",SC2_ACCEL_LAUNCH_LOG=""))
        guard.enter_context(patch.object(app.catalog_launch,"LIBRARY",Path("dummy")))
        self.popen=guard.enter_context(patch.object(app.subprocess,"Popen"))
        self.extension=guard.enter_context(patch.object(app.catalog_launch,"start_editor"))
        self.check=guard.enter_context(patch.object(app,"OpeningIdentity"))
        self.worker=guard.enter_context(patch.object(start,"Startup"))
        self.monitor=guard.enter_context(patch.object(app.old,"monitor"))
        self.cmd=["dummy.exe","-loadfile","fake.SC2Map","-moddata"]

    def test_plain_and_direct_do_not_require_a_library(self):
        app.launch(self.cmd,"Data",(),0,1.0)
        self.worker.assert_not_called()
        self.popen.assert_called_once()
        self.popen.reset_mock()
        def started(*args):
            self.popen.assert_called_once()
        self.worker.return_value.start.side_effect=started
        app.launch(self.cmd,"Data",("map-open",),2,1.0)
        self.worker.return_value.start.assert_called_once_with(Path("fake.SC2Map"),"Data",("map-open",),2)
        self.worker.return_value.close.assert_called_once_with(timeout=2)
        self.extension.assert_not_called()
        self.check.assert_not_called()

    def test_mixed_still_checks_exe_and_keeps_module(self):
        app.launch(self.cmd,"Data",("map-open","layout-tree","startup-index"),4,12.0)
        self.popen.assert_not_called()
        self.check.assert_called_once_with("dummy.exe")
        self.extension.assert_called_once_with(self.cmd,pending=self.check.return_value.__enter__.return_value,
                                                controls17=True)
        self.worker.return_value.close.assert_called_once()
        self.assertEqual(self.monitor.call_args.args[1],12.0)

    def test_guard_and_failures(self):
        with patch.dict(app.os.environ,SC2_V18_STABLE_HOST="0"):
            with self.assertRaises(RuntimeError):
                app.launch(self.cmd,"Data",("map-open",),2,1.0)
        with self.assertRaises(ValueError):
            app.launch(self.cmd,"Data",("invalid",),2,1.0)
        self.popen.assert_not_called()
        self.popen.side_effect=OSError()
        with self.assertRaises(OSError):
            app.launch(self.cmd,"Data",("map-open",),2,1.0)
        self.worker.assert_not_called()

    def test_without_map(self):
        app.launch(["dummy.exe"],"Text",("startup-index",),1,0)
        self.popen.assert_called_once()
        self.worker.return_value.start.assert_called_once_with(None,"Text",("startup-index",),1)
        self.extension.assert_not_called()
        app.launch(["dummy.exe"],"Text",("map-open",),1,0)
        self.extension.assert_called_once()
