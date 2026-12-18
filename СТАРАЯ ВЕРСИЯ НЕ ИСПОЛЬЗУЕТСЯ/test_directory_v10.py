from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import os

import core
from source_manifest import scan


class SourceDirectory(unittest.TestCase):
    def setUp(self):
        tree = tempfile.TemporaryDirectory()
        self.addCleanup(tree.cleanup)
        self.doc = Path(tree.name)/"Карта.SC2Map"
        self.cache = Path(tree.name)/"cache"
        self.files = {
            "DocumentInfo":b"<DocInfo/>",
            "Base.SC2Data/GameData/UnitData.xml":b'<Catalog><CUnit id="A"/></Catalog>',
            "ruRU.SC2Data/LocalizedData/GameStrings.txt":b"Unit/Name/A=A",
            "enUS.SC2Data/LocalizedData/GameStrings.txt":b"Unit/Name/A=English",
            "UI/a.SC2Layout":b'<Desc><Frame name="Alpha"/></Desc>',
            "Triggers":b"<TriggerData/>",
            "Архив/model.m3":b"-",
            "t3HeightMap":b"height",
            "other.txt":b"skipped",
        }
        for name,value in self.files.items():
            f = self.doc/name
            f.parent.mkdir(parents=True,exist_ok=True)
            f.write_bytes(value)

    def test_key_order_and_budget(self):
        for locale in ("enUS","ruRU"):
            for budget in (0,160,1<<20):
                key,names,blobs = scan(self.doc,locale,core.kind,budget)
                self.assertEqual(key,core.fingerprint(self.doc,locale))
                self.assertEqual(names,[f.relative_to(self.doc).as_posix()
                                        for f in self.doc.rglob("*") if f.is_file()])
                self.assertLessEqual(sum(128+len(blob) for blob in blobs.values()),budget)
                for name,blob in blobs.items():
                    self.assertEqual(blob,self.files[name])
                    self.assertNotIn(name,("t3HeightMap","Архив/model.m3","other.txt"))
                if budget>1000:
                    self.assertIn("DocumentInfo",blobs)
                    self.assertIn("Base.SC2Data/GameData/UnitData.xml",blobs)

    def test_cancel_while_hashing(self):
        calls = 0
        def cancelled():
            nonlocal calls
            calls += 1
            return calls > len(list(self.doc.rglob("*")))+1
        with self.assertRaises(InterruptedError):
            scan(self.doc,"ruRU",core.kind,1<<20,cancelled)

    def test_changed_but_same_time_and_size(self):
        def changed_once(*args):
            data=scan(*args)
            unit=self.doc/"Base.SC2Data/GameData/UnitData.xml"
            before=unit.stat()
            unit.write_bytes(unit.read_bytes().replace(b'"A"',b'"B"'))
            os.utime(unit,ns=(before.st_atime_ns,before.st_mtime_ns))
            return data
        with patch.dict(os.environ,SC2_ACCEL_DIR_CACHE_MIB="1"), \
             patch("source_manifest.scan",side_effect=changed_once), \
             self.assertRaises(ValueError):
            core.build(self.doc,"ruRU",self.cache)
        self.assertFalse(list((self.cache/"index").glob("*.z")))

    def test_no_second_open(self):
        with patch.dict(os.environ,SC2_ACCEL_DIR_CACHE_MIB="1"), \
             patch.object(core,"read",side_effect=AssertionError("Unnecessary read")):
            data,key=core.build(self.doc,"ruRU",self.cache)
        self.assertEqual(key,core.fingerprint(self.doc,"ruRU"))
        self.assertEqual(data["labels"]["Unit/Name/A"],"A")
        with patch.dict(os.environ,SC2_ACCEL_DIR_CACHE_MIB="0"):
            original=core.build(self.doc,"ruRU",self.cache/"reference")
        self.assertEqual((data,key),original)
