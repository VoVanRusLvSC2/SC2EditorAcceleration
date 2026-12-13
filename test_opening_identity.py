import hashlib
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import catalog_launch
from opening_identity import OpeningIdentity


class IdentityTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.file = Path(folder.name) / "Тест Editor.exe"
        self.file.write_bytes(b"original")
        self.expected = hashlib.sha256(b"original").hexdigest()

    def begin(self, **kw):
        a = OpeningIdentity(self.file, **kw)
        self.addCleanup(lambda: a.worker.join(2))
        self.enterContext(a)
        self.assertTrue(a.done.wait(2))
        return a

    def test_digest_only_once(self):
        a = self.begin()
        self.assertEqual(a.get(self.file), self.expected)
        self.assertIsNone(a.get(self.file))

    def test_replaced_same_length_and_timestamp(self):
        a = self.begin()
        tmp = self.file.with_suffix(".new")
        tmp.write_bytes(b"modified")
        t = self.file.stat().st_mtime_ns
        os.utime(tmp, ns=(t,t))
        self.file.rename(self.file.with_suffix('.old'))
        tmp.replace(self.file)
        self.assertIsNone(a.get(self.file))

    def test_no_inplace_write_during_verification(self):
        a = self.begin()
        with self.assertRaises(PermissionError):
            self.file.write_bytes(b"modified")
        self.assertEqual(a.get(self.file), self.expected)
        a.worker.join(2)
        self.file.write_bytes(b"modified")

    def test_timeout_and_fallback(self):
        a = self.begin(lifetime=0)
        a.worker.join(2)
        self.assertIsNone(a.get(self.file))
        with patch.object(catalog_launch,"GAME",self.file.parent), \
             patch.object(catalog_launch,"LIBRARY",self.file), \
             patch.object(Path,"samefile",return_value=True), \
             patch.object(catalog_launch,"SUPPORTED",self.expected), \
             patch.dict(os.environ,SC2_ACCEL_CATALOG="1"):
            self.assertEqual(catalog_launch.compatibility(self.file,a),"compatible")
            self.file.write_bytes(b"modified")
            self.assertEqual(catalog_launch.compatibility(self.file,a),"unsupported-version")

    def test_missing(self):
        self.file.unlink()
        self.assertIsNone(self.begin().get(self.file))

    def test_cancel(self):
        a = self.begin()
        a.__exit__()
        self.assertIsNone(a.get(self.file))
