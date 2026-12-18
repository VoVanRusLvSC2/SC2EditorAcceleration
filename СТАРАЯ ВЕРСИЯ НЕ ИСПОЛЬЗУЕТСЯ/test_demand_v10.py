"""Promotion applies only to the requested document. No editor or UI needed."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import os
import threading
import unittest
from unittest.mock import patch
from workload import WorkBudget
from model_picker import Picker

class Demand(unittest.TestCase):
    def setUp(self):
        env=patch.dict(os.environ,SC2_ACCEL_ADAPTIVE="1")
        env.start()
        self.addCleanup(env.stop)
        self.b=WorkBudget()
        self.b.interact(30)

    def test_promote_current_key_only(self):
        b=self.b
        p=Picker.__new__(Picker)
        p._requested=None
        key=("Map",2)
        stop=threading.Event()
        sleeping=threading.Event()
        def inspect():
            sleeping.set()
            return 2 if p._requested==key else 0
        with patch("model_picker.budget",b),ThreadPoolExecutor(1) as pool:
            future=pool.submit(b.checkpoint,stop.is_set,inspect)
            try:
                self.assertTrue(sleeping.wait(2))
                sleeping.clear()
                p.request_document(("Map",1))
                self.assertTrue(sleeping.wait(2))
                self.assertFalse(future.done())
                p.request_document(key)
                future.result(2)
                self.assertEqual(p._requested,key)
                p.request_document(None)
                self.assertIsNone(p._requested)
            finally:stop.set()

    def test_slots_never_added_over_limit(self):
        b=self.b
        blocked=threading.Event()
        stop=threading.Event()
        def request():
            blocked.set()
            return 2
        def enter():
            with b.slots(4,1,demand=request,cancelled=stop.is_set):
                return b.used
        with ThreadPoolExecutor(1) as pool:
            try:
                with b.slots(4,2,foreground=True):
                    job=pool.submit(enter)
                    self.assertTrue(blocked.wait(2))
                    self.assertFalse(job.done())
                self.assertEqual(job.result(2),1)
            finally:stop.set()
        self.assertEqual(b.used,0)

    def test_foreground_goes_first(self):
        b=self.b
        gate=threading.Event()
        entered=threading.Event()
        stop=threading.Event()
        order=[]
        def demand():
            entered.set()
            return 1
        def request(kind):
            with b.slots(1,1,demand=demand if kind=="read" else None,
                         foreground=kind=="query",cancelled=stop.is_set):
                order.append(kind)
        with ThreadPoolExecutor(2) as pool:
            try:
                with b.slots(1,1,foreground=True):
                    read=pool.submit(request,"read")
                    self.assertTrue(entered.wait(2))
                    def mark():
                        gate.set()
                        return stop.is_set()
                    def query():
                        with b.slots(1,1,foreground=True,cancelled=mark):
                            order.append("query")
                    search=pool.submit(query)
                    self.assertTrue(gate.wait(2))
                search.result(2)
                read.result(2)
                self.assertEqual(order,["query","read"])
            finally:stop.set()
        self.assertEqual((b.used,b.waiting),(0,0))

    def test_cancellation_precedes_admission(self):
        b=self.b
        def cancelled():return True
        with self.assertRaises(InterruptedError):
            b.checkpoint(cancelled,demand=lambda:4)
        with self.assertRaises(InterruptedError):
            with b.slots(16,demand=lambda:8,cancelled=cancelled):
                self.fail("Cancelled request started")
        self.assertEqual(b.used,0)

    def test_unrelated_background_is_paused(self):
        b=self.b
        checked=threading.Event()
        stop=threading.Event()
        def active():
            checked.set()
            return stop.is_set()
        def background():
            with b.slots(4,cancelled=active):
                raise AssertionError("Unexpected background work")
        with ThreadPoolExecutor(1) as pool:
            task=pool.submit(background)
            try:
                self.assertTrue(checked.wait(2))
                with b.slots(4,demand=lambda:2):
                    self.assertEqual(b.used,1)
                    self.assertFalse(task.done())
            finally:stop.set()
            with self.assertRaises(InterruptedError):task.result(2)
        self.assertEqual(b.used,0)

class CollectionScope(unittest.TestCase):
    def setUp(self):
        import gc,os
        self.gc=gc
        self.addCleanup(gc.set_threshold,*gc.get_threshold())
        gc.set_threshold(700,10,10)
        env=patch.dict(os.environ,SC2_ACCEL_BUILD_GC="16384")
        env.start()
        self.addCleanup(env.stop)
    def test_scoped_restoration(self):
        import gc_phase
        with self.assertRaises(RuntimeError):
            with gc_phase.building():
                self.assertEqual(self.gc.get_threshold(),(16384,10,10))
                with gc_phase.building():
                    self.assertEqual(gc_phase._depth,2)
                raise RuntimeError("interrupted build")
        self.assertEqual(self.gc.get_threshold(),(700,10,10))
        self.assertEqual(gc_phase._depth,0)
    def test_custom_values(self):
        import gc_phase
        self.gc.set_threshold(900,11,12)
        with gc_phase.building():
            self.assertEqual(self.gc.get_threshold(),(900,11,12))
        self.gc.set_threshold(700,10,10)
        with gc_phase.building():
            self.gc.set_threshold(1024,10,10)
        self.assertEqual(self.gc.get_threshold(),(1024,10,10))
    def test_reverse_exit(self):
        import gc_phase
        from threading import Event
        from concurrent.futures import ThreadPoolExecutor
        entered=Event()
        stop=Event()
        def worker():
            with gc_phase.building():
                entered.set()
                if not stop.wait(3):
                    raise AssertionError("blocking")
        with ThreadPoolExecutor(1) as pool:
            try:
                with gc_phase.building():
                    job=pool.submit(worker)
                    self.assertTrue(entered.wait(2))
                self.assertEqual(self.gc.get_threshold(),(16384,10,10))
            finally:
                stop.set()
            job.result()
        self.assertEqual(self.gc.get_threshold(),(700,10,10))


    def test_large_document_threshold(self):
        import core
        import gc_phase
        from pathlib import Path
        from tempfile import TemporaryDirectory
        from bench_v10_edit import populate
        observed=[]
        old=core.assemble
        def probe(*args):
            observed.append(self.gc.get_threshold()[0])
            return old(*args)
        with TemporaryDirectory() as tmp, patch.object(core,"assemble",probe), patch.dict(
                os.environ,SC2_ACCEL_BUILD_SCOPE="size",SC2_ACCEL_FUSE_ROWS="1",
                SC2_ACCEL_DIR_CACHE_MIB="8"):
            root=Path(tmp).resolve()
            for n in (1000,9000):
                doc=root/(str(n)+".SC2Map")
                populate(doc,n)
                core.Library(doc,cache=root/"cache",game_cache=root/"cache")
                self.assertEqual(self.gc.get_threshold(),(700,10,10))
            self.assertEqual(observed,[700,16384])
            self.assertEqual(gc_phase._depth,0)

class ExtendedQueries(unittest.TestCase):
    def test_only_foreground_with_free_space(self):
        with patch.dict(os.environ,SC2_ACCEL_ADAPTIVE="1"):
            b=WorkBudget()
            b.interactive_limit=2
            b.scan_limit=8
            b.interact(2)
            with b.slots(16,16,foreground=True) as small:
                self.assertEqual(small,2)
                with b.slots(16,16,foreground=True,long_scan=True) as wide:
                    self.assertEqual(wide,8)
                    with b.slots(16,16,foreground=True,long_scan=True) as rest:
                        self.assertEqual(rest,6)
            with b.slots(16,16,demand=lambda:16,long_scan=True) as low:
                self.assertEqual(low,2)
            with b.slots(1,1,foreground=True,long_scan=True) as single:
                self.assertEqual(single,1)
            self.assertEqual((b.used,b.waiting),(0,0))
