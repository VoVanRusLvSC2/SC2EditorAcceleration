from pathlib import Path
import ctypes as c
import os
import unittest
from unittest.mock import patch
import archive_manifest as manifest
import core
import native

class Manifest(unittest.TestCase):
    def test_unsafe(self):
        for name in (b"",b"\\root",b"a\\\\b",b"..\\bad",b"C:\\x",b"a:b",b"aux.xml",
                     b".",b"cOn",b"COM5.txt",b"Lpt3.bin",b"test.",b"dir \\x",b"bad?",
                     b"ab\x1fc",b".sc2mcp-locales/a",b".sc2uimcp.example",b"File00000012.abc",
                     b"\xff",b"x"*260):
            with self.subTest(name=name),self.assertRaises(ValueError):
                manifest._validate(name,0)
    def test_accepted(self):
        self.assertEqual(manifest._validate(b"A\\B.SC2Layout",0),((0,b"a/b.sc2layout"),"A/B.SC2Layout"))
        self.assertNotEqual(manifest._validate(b"x",1)[0],manifest._validate(b"x",2)[0])
    def test_helper_on_error(self):
        data=b'{"entries":[{"localPath":"one","locale":0,"internal":false},' \
             b'{"localPath":"two","locale":1,"internal":false},' \
             b'{"localPath":"three","locale":0,"internal":true}]}'
        with patch.object(core,"run",return_value=data) as helper, \
             patch.object(manifest,"names",side_effect=ValueError("incomplete")), \
             patch.dict(os.environ,SC2_ACCEL_MANIFEST="native"):
            self.assertEqual(core.archive_names(Path("dummy")),["one"])
            helper.assert_called_once()
    def test_no_inspector_if_complete(self):
        with patch.object(core,"run",side_effect=AssertionError()), \
             patch.object(manifest,"names",return_value=["entry"]), \
             patch.dict(os.environ,SC2_ACCEL_MANIFEST="native"):
            self.assertEqual(core.archive_names(Path("dummy")),["entry"])
    def test_old_library(self):
        with patch.object(native,"lib",object()),patch.object(core,"run",return_value=b'{"entries":[]}'):
            self.assertEqual(core.archive_names(Path("dummy")),[])
    def test_abi_checks(self):
        fn=native.lib.EnumerateMapNames
        fn.argtypes=[c.c_void_p,c.c_void_p,c.c_void_p,c.c_uint32,c.POINTER(c.c_uint32)]
        fn.restype=c.c_int
        size=c.c_uint32()
        self.assertEqual(fn(None,None,None,0,c.byref(size)),0)
        self.assertEqual(fn(None,None,None,100,None),0)
    def test_capacity(self):
        class Fake:
            calls=0
            def __call__(self,module,handle,out,n,size):
                self.calls+=1
                if self.calls==1:
                    size._obj.value=65538
                    return -1
                self.assert_capacity=n
                out.raw=b"one\0two\0"
                size._obj.value=8
                return 1
        fake=Fake()
        with patch.object(manifest,"library",return_value=type("Lib",(),dict(_handle=0))()):
            self.assertEqual(manifest._native(None,fake),["one","two"])
            self.assertEqual(fake.assert_capacity,65538)
    def test_over_limit(self):
        class Fake:
            def __call__(self,module,handle,out,n,size):
                size._obj.value=30000000
                return -1
        with patch.object(manifest,"library",return_value=type("Lib",(),dict(_handle=0))()):
            with self.assertRaises(ValueError):
                manifest._native(None,Fake())

if __name__=="__main__":
    unittest.main()
