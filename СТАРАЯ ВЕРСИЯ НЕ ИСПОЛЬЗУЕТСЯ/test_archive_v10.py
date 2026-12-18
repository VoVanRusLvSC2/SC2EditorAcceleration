"""Reader concurrency and cache invalidation for saved-document fingerprints."""
from concurrent.futures import ThreadPoolExecutor, Future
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
import archive_identity
import launch_cache as cache

class ArchiveKeys(unittest.TestCase):
    def setUp(self):
        temp=tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.doc=Path(temp.name).resolve()/"Карта.SC2Map"
        self.doc.write_bytes(b"00000000")
        self.addCleanup(setattr,cache,"_warm",cache._warm)
        cache._warm=None
        env=patch.dict(os.environ,SC2_ACCEL_SHARE_ARCHIVES="1",SC2_ACCEL_PREFETCH="1",SC2_ACCEL_INDEX="auto")
        env.start()
        self.addCleanup(env.stop)
        self.assertTrue(cache._before_read(self.doc,background=True))
    def key(self):
        return cache.index_key(self.doc,"ruRU")
    def test_model_dependency_changed_in_one_tick(self):
        import model_catalog as catalog
        record=archive_identity.identity(self.doc)
        self.assertIsNotNone(record)
        with patch.object(cache,"native_stamp",return_value=record),                 patch.object(catalog,"coarse_clock",return_value=record[-1]) as clock,                 patch.object(catalog,"fingerprint",wraps=core.fingerprint) as read:
            old=catalog.source_stamp(self.doc)
            self.assertTrue(catalog.current_sources({self.doc:old}))
            self.doc.write_bytes(b"11111111")
            self.assertFalse(catalog.current_sources({self.doc:old}))
            current=catalog.source_stamp(self.doc)
            clock.return_value+=1
            self.assertFalse(catalog.current_sources({self.doc:old}))
            calls=read.call_count
            self.assertTrue(catalog.current_sources({self.doc:current}))
            self.assertEqual(read.call_count,calls)
            self.assertLessEqual(len(catalog._guarded),64)

    def test_model_fallback_and_expiry(self):
        import model_catalog as catalog
        with patch.object(cache,"native_stamp",return_value=False),                 patch.object(catalog,"change_time",return_value=42),                 patch.object(catalog,"coarse_clock",return_value=42) as clock:
            old=catalog.source_stamp(self.doc)
            previous=self.doc.stat()
            self.doc.write_bytes(b"22222222")
            os.utime(self.doc,ns=(previous.st_atime_ns,previous.st_mtime_ns))
            self.assertFalse(catalog.current_sources({self.doc:old}))
            for i in range(80):
                catalog._guard_stamp(self.doc,(i,42),42)
            self.assertLessEqual(len(catalog._guarded),64)
            clock.return_value=43
            self.assertFalse(catalog.current_sources({self.doc:old}))

    def test_old_dependency_does_not_read_contents(self):
        import model_catalog as catalog
        record=archive_identity.identity(self.doc)
        with patch.object(cache,"native_stamp",return_value=record),                 patch.object(catalog,"coarse_clock",return_value=record[-1]+1),                 patch.object(catalog,"fingerprint",side_effect=AssertionError("unexpected full read")):
            old=catalog.source_stamp(self.doc)
            self.assertEqual(old,catalog._watch_fields(record))
            self.assertTrue(catalog.current_sources({self.doc:old}))

    def _overlap(self,case):
        expected=core.fingerprint(self.doc,"ruRU")
        stamp=cache._before_read(self.doc)
        self.assertIsNotNone(stamp)
        start=threading.Event()
        release=threading.Event()
        joined=threading.Event()
        readers=set()
        lock=threading.Lock()
        owner_cancel=threading.Event()
        other_cancel=threading.Event()
        full=core.fingerprint
        class Shared(Future):
            def result(self,*a,**kw):
                with lock:
                    readers.add(threading.get_ident())
                    if len(readers)==6:
                        joined.set()
                return super().result(*a,**kw)
        def read(*a,**kw):
            value=full(*a,**kw)
            if not start.is_set():
                start.set()
                if not release.wait(5):
                    raise AssertionError("Owner stalled")
                if case=="retry":
                    raise OSError("read failed")
            return value
        def verify(cancel):
            return cache.verify_complete(self.doc,"ruRU",expected,cancel.is_set)
        with (patch.object(core,"fingerprint",side_effect=read) as count,
              patch.object(cache,"_MIN_VERIFY",1),patch.object(cache,"Future",Shared),
              ThreadPoolExecutor(7) as pool):
            owner=pool.submit(verify,owner_cancel)
            try:
                self.assertTrue(start.wait(3))
                followers=[pool.submit(verify,other_cancel) for _ in range(6)]
                self.assertTrue(joined.wait(1))
                if case=="altered":
                    previous=self.doc.stat()
                    self.doc.write_bytes(b"99999999")
                    os.utime(self.doc,ns=(previous.st_atime_ns,previous.st_mtime_ns))
                if case=="leave":
                    other_cancel.set()
                    for follower in followers:
                        with self.assertRaises(InterruptedError):
                            follower.result(1)
                    self.assertFalse(owner.done())
                if case=="cancel":
                    owner_cancel.set()
            finally:
                release.set()
            if case in ("cancel","retry"):
                with self.assertRaises(InterruptedError if case=="cancel" else OSError):
                    owner.result(3)
            else:
                self.assertEqual(owner.result(3),case!="altered")
            if case!="leave":
                self.assertEqual([x.result(3) for x in followers],[case!="altered"]*6)
            self.assertFalse(cache._verifying)
            self.assertEqual(count.call_count,7 if case=="retry" else 1)
            self.assertEqual(verify(threading.Event()),case!="altered")
            self.assertEqual(count.call_count,8 if case=="retry" else 2)

    def test_verify_six_consumers(self):
        self._overlap("unchanged")
    def test_verify_replacement(self):
        self._overlap("altered")
    def test_verify_owner_cancelled(self):
        self._overlap("cancel")
    def test_verify_follower_cancelled(self):
        self._overlap("leave")
    def test_verify_failed_read(self):
        self._overlap("retry")
    def test_verify_ineligible(self):
        expected=core.fingerprint(self.doc,"ruRU")
        with patch.object(cache,"_before_read",return_value=None), patch.object(core,"fingerprint",wraps=core.fingerprint) as read:
            self.assertTrue(cache.verify_complete(self.doc,"ruRU",expected))
            self.assertFalse(cache.verify_complete(self.doc,"enUS",expected))
            self.assertEqual(read.call_count,2)
            self.assertFalse(cache._verifying)

    def test_exact_prefix(self):
        self.assertEqual(self.key(),core.fingerprint(self.doc,"ruRU"))
        for path,locale in ((self.doc,"enUS"),(self.doc.with_name("карта.SC2map"),"ruRU")):
            self.assertEqual(cache.index_key(path,locale),core.fingerprint(path,locale))
    def test_memoized_without_prime(self):
        with patch.object(core,"fingerprint",wraps=core.fingerprint) as read:
            self.assertEqual(self.key(),self.key())
            self.assertEqual(read.call_count,1)
    def test_rapid_rewrites(self):
        stamp=self.doc.stat()
        for i in range(128):
            payload=f"{i:08d}".encode()
            self.doc.write_bytes(payload)
            os.utime(self.doc,ns=(stamp.st_atime_ns,stamp.st_mtime_ns))
            expected=hashlib.sha256(f"v5-index-3|{self.doc}|ruRU".encode()+payload).hexdigest()
            self.assertEqual(self.key(),expected)
    def test_replacement_same_size_mtime(self):
        old=self.key()
        at=self.doc.stat()
        replacement=self.doc.with_suffix(".new")
        replacement.write_bytes(b"12345678")
        os.utime(replacement,ns=(at.st_atime_ns,at.st_mtime_ns))
        os.replace(replacement,self.doc)
        self.assertNotEqual(self.key(),old)
        self.assertEqual(self.key(),core.fingerprint(self.doc,"ruRU"))
    def test_directory_fallback(self):
        root=self.doc.parent
        source=root/"DocumentInfo"
        source.write_bytes(b"test")
        with patch.object(core,"fingerprint",wraps=core.fingerprint) as read:
            cache.index_key(root,"ruRU")
            cache.index_key(root,"ruRU")
            self.assertEqual(read.call_count,2)
    def test_missing_identity(self):
        with patch.object(cache,"_stamp",return_value=None),patch.object(core,"fingerprint",wraps=core.fingerprint) as read:
            self.assertEqual(self.key(),self.key())
            self.assertEqual(read.call_count,2)
    def test_same_tick_no_share(self):
        stamp=cache._stamp(self.doc)
        with patch.object(archive_identity,"coarse_clock",return_value=stamp[-1]), \
             patch.object(core,"fingerprint",wraps=core.fingerprint) as read:
            self.assertEqual(self.key(),self.key())
            self.assertEqual(read.call_count,2)
    def test_input_changed_during_hash(self):
        original=core.fingerprint
        def changing(*args):
            result=original(*args)
            self.doc.write_bytes(b"changed")
            return result
        with patch.object(core,"fingerprint",side_effect=changing):
            with self.assertRaises(ValueError):
                self.key()
        self.assertEqual(self.key(),original(self.doc,"ruRU"))
    def test_read_failure(self):
        with patch.object(core,"fingerprint",side_effect=PermissionError()):
            with self.assertRaises(PermissionError):
                self.key()
        self.assertEqual(self.key(),core.fingerprint(self.doc,"ruRU"))
    def test_parallel_read(self):
        original=core.fingerprint
        gate=threading.Event()
        start=threading.Event()
        def gated(*args):
            start.set()
            assert gate.wait(5)
            return original(*args)
        with patch.object(core,"fingerprint",side_effect=gated) as read,ThreadPoolExecutor(8) as pool:
            jobs=[pool.submit(self.key) for _ in range(8)]
            try:
                self.assertTrue(start.wait(3))
                future=cache.prime(self.doc)
                self.assertFalse(future.cancel())
            finally:
                gate.set()
            self.assertEqual([j.result(5) for j in jobs],[original(self.doc,"ruRU")]*8)
            self.assertEqual(read.call_count,1)
    def test_waiter_cancellation_and_timeout(self):
        key=cache._key(self.doc,"ruRU")
        future,_=cache._reserve(key)
        try:
            checks=iter([False,False,True])
            with self.assertRaises(InterruptedError):
                cache.index_key(self.doc,"ruRU",cancelled=lambda:next(checks))
            with patch.object(cache,"_WAIT",.003):
                self.assertEqual(self.key(),core.fingerprint(self.doc,"ruRU"))
            self.assertFalse(future.done())
        finally:
            cache._publish(key,future,(None,None))
    def test_changed_while_decoding(self):
        import json,zlib
        folder=self.doc.parent/"cache"
        (folder/"index").mkdir(parents=True)
        key=self.key()
        (folder/"index"/(key+".z")).write_bytes(zlib.compress(b"{}"))
        original=json.loads
        def decode(payload):
            data=original(payload)
            self.doc.write_bytes(b"modified")
            return data
        with patch.object(json,"loads",side_effect=decode),self.assertRaises(ValueError):
            core.build(self.doc,"ruRU",folder)
    def test_capacity(self):
        for i in range(15):
            cache.index_key(self.doc,str(i))
        self.assertEqual(len(cache._warm),cache._CAPACITY)
    def test_expiry(self):
        with patch.object(cache,"_TTL",0),patch.object(core,"fingerprint",wraps=core.fingerprint) as read:
            self.assertEqual(self.key(),self.key())
            self.assertEqual(read.call_count,2)
    def test_no_negative_cache(self):
        with patch.object(cache,"_stamp",side_effect=PermissionError()):
            with self.assertRaises(PermissionError): self.key()
        self.assertEqual(self.key(),core.fingerprint(self.doc,"ruRU"))

if __name__=="__main__":
    unittest.main()
