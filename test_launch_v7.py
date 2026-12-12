from contextlib import contextmanager
import hashlib
import os
from pathlib import Path
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

import core
import launch_cache as cache
import opening_burst as burst


class LaunchArchive(unittest.TestCase):
    def setUp(self):
        old=cache._warm
        self.addCleanup(setattr,cache,"_warm",old)
        cache._warm=None
        temp=tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.doc=Path(temp.name)/"Тест.SC2Map"
        self.doc.write_bytes(b"before")
        env=patch.dict(os.environ,SC2_ACCEL_PREFETCH="1",SC2_ACCEL_INDEX="auto")
        env.start()
        self.addCleanup(env.stop)

    def test_hash_and_locale(self):
        expected=hashlib.sha256(f"v5-index-3|{self.doc}|ruRU".encode()+b"before").hexdigest()
        with patch.object(core,"fingerprint",wraps=core.fingerprint) as read:
            key=cache.prime(self.doc)
            self.assertEqual(key.result(5)[1],expected)
            self.assertEqual(cache.index_key(self.doc,"ruRU"),expected)
            self.assertEqual(cache.index_key(self.doc,"ruRU"),expected)
            self.assertEqual(read.call_count,1)
            self.assertNotEqual(cache.index_key(self.doc,"enUS"),expected)
            self.assertEqual(read.call_count,2)

    def test_change_with_preserved_time(self):
        before=self.doc.stat()
        key=cache.prime(self.doc).result(5)[1]
        time.sleep(.025)
        self.doc.write_bytes(b"update")
        os.utime(self.doc,ns=(before.st_atime_ns,before.st_mtime_ns))
        self.assertNotEqual(cache.index_key(self.doc,"ruRU"),key)
        self.assertEqual(cache.index_key(self.doc,"ruRU"),core.fingerprint(self.doc,"ruRU"))

    def test_read_failure_and_skip(self):
        with patch.object(core,"fingerprint",side_effect=OSError()):
            self.assertEqual(cache.prime(self.doc).result(5),(None,None))
        self.assertEqual(cache.index_key(self.doc,"ruRU"),core.fingerprint(self.doc,"ruRU"))
        with patch.dict(os.environ,SC2_ACCEL_INDEX="off"):
            self.assertIsNone(cache.prime(self.doc))
        self.assertIsNone(cache.prime(self.doc.parent))

    def test_remote_archive_is_not_probed(self):
        path=Path("//server/share/example.SC2Map")
        with patch.object(Path,"stat",side_effect=AssertionError("network access")):
            self.assertIsNone(cache.prime(path))

    def test_change_before_publish(self):
        with patch.object(cache,"_stamp",side_effect=[("before",),("changed",)]):
            self.assertEqual(cache.prime(self.doc).result(5),(None,None))


class Priority(unittest.TestCase):
    def setUp(self):
        self.opened=threading.Event()
        self.closed=threading.Event()
        self.enters=0
        @contextmanager
        def fake(pid,created,boost,schedule):
            self.assertEqual((pid,created,boost),(22,33,True))
            schedule["during"]=32768
            self.enters+=1
            self.opened.set()
            try:
                yield
            finally:
                self.closed.set()
        setting=patch.object(burst,"opening_cpu",fake)
        setting.start()
        self.addCleanup(setting.stop)

    def test_restoration_and_first_visit_only(self):
        ctl=burst.FirstOpen(22,33,timeout=5)
        self.addCleanup(ctl.close)
        ctl.begin("Terrain")
        self.assertTrue(self.opened.wait(3))
        ctl.observe("Terrain - [Test.SC2Map] - StarCraft II Editor",ready=True)
        self.assertTrue(self.closed.wait(3))
        self.opened.clear()
        ctl.begin("Terrain")
        self.assertIsNone(ctl.expected)
        ctl.observe("UI - StarCraft II Editor")
        self.assertTrue(self.opened.wait(3))
        ctl.close()
        self.assertEqual(self.enters,2)

    def test_timeout_and_unknown_windows(self):
        ctl=burst.FirstOpen(22,33,timeout=.05)
        self.addCleanup(ctl.close)
        ctl.begin("Messages")
        self.assertIsNone(ctl.expected)
        ctl.log("warm-command",module="Data")
        self.assertTrue(self.opened.wait(3))
        self.assertTrue(self.closed.wait(3))
        self.assertIsNone(ctl.expected)

    def test_boost_default_and_cleanup(self):
        with patch.dict(os.environ), patch.object(burst,"snapshot",return_value={"created":33}):
            os.environ.pop("SC2_ACCEL_BOOST_OPEN",None)
            with burst.temporary_priority(22,"Terrain") as ctl:
                self.assertTrue(self.opened.wait(3))
                self.assertEqual(ctl.expected,"Terrain")
            self.assertTrue(self.closed.is_set())

    def test_non_terrain_launch_and_handoff(self):
        with patch.dict(os.environ,SC2_ACCEL_BOOST_OPEN="1"), \
                patch.object(burst,"snapshot",return_value={"created":33}):
            with burst.temporary_priority(22,"Text") as ctl:
                self.assertTrue(self.opened.wait(3))
                self.opened.clear()
                ctl.observe("Data - StarCraft II Editor")
                self.assertTrue(self.opened.wait(3))
                self.assertEqual(ctl.expected,"Data")
                self.assertEqual(self.enters,2)

    def test_manual_window_checked_once(self):
        from model_picker import Picker
        from unittest.mock import Mock
        picker=Picker.__new__(Picker)
        picker.locates=0
        picker.pid=22
        picker.private=False
        picker.desk=1
        picker.layout=None
        picker.warm=None
        picker.priority=Mock()
        picker.valid_doc=Mock(return_value=True)
        title="UI - [Test.SC2Map] - StarCraft II Editor"
        with patch("model_picker.ui.foreground",return_value=9), \
                patch("model_picker.ui.pid_of",return_value=22), \
                patch("model_picker.frames",return_value=[(9,title)]), \
                patch("model_picker.active_frame",return_value=True) as active, \
                patch("model_picker.ui.archive_context",return_value=False):
            self.assertEqual(picker.locate(),(9,None))
        active.assert_called_once_with(9)
        picker.valid_doc.assert_called_once_with(9)
        picker.priority.observe.assert_called_once_with(title)

    def test_opt_out(self):
        with patch.dict(os.environ,SC2_ACCEL_BOOST_OPEN="0"),patch.object(burst,"snapshot") as read:
            with burst.temporary_priority(123,"Data") as mode:
                self.assertIsNone(mode)
            read.assert_not_called()


if __name__=="__main__":
    unittest.main()
