"""Readback protocol and preflight checks. No external windows or graphics."""
import ctypes as c
from types import SimpleNamespace
import os
import unittest
from unittest.mock import patch
import picker_windows as ui

class Readback(unittest.TestCase):
    def setUp(self):
        env=patch.dict(os.environ,SC2_ACCEL_NATIVE_READBACK="1",SC2_ACCEL_ACCESS_TYPE="1")
        env.start()
        self.addCleanup(env.stop)
        self.tree=SimpleNamespace(tree=27)
    def test_exact_payload_and_return_value(self):
        def receive(h,msg,wp,lp,flags,ms,result):
            self.assertEqual((h,msg,wp,flags,ms),(27,0x4A,0,2,2000))
            req=ui.CatalogRequest.from_address(lp)
            self.assertEqual(req.tag,0x53435041)
            self.assertEqual(c.string_at(req.data,req.size).decode("utf-16-le"),"Корень\0Файл 🌌\0")
            c.cast(result,c.POINTER(c.c_size_t))[0]=2**34+75
            return 1
        with patch.object(ui,"_catalog_prop",return_value=1),patch.object(ui,"send",receive),\
             patch.object(ui,"native_branch",side_effect=AssertionError("unexpected fallback")):
            self.assertTrue(ui.selected_module_path(self.tree,2**34+75,["Корень","Файл 🌌"]))
            self.assertFalse(ui.selected_module_path(self.tree,75,["Корень","Файл 🌌"]))
    def test_failure_is_not_retried_as_success(self):
        with patch.object(ui,"_catalog_prop",return_value=1),patch.object(ui,"send",return_value=0) as send,\
             patch.object(ui,"native_branch",side_effect=AssertionError("unexpected fallback")):
            for parts in ([],[""],["a","b\0c"],["x"*2048],["z"]*49):
                self.assertFalse(ui.selected_module_path(self.tree,5,parts))
            self.assertFalse(ui.selected_module_path(self.tree,0,["a"]))
            send.assert_not_called()
            self.assertFalse(ui.selected_module_path(self.tree,5,["a"]))
            self.assertEqual(send.call_count,1)
    def test_missing_property_or_disabled(self):
        for enabled,prop in (("1",0),("0",1)):
            with patch.dict(os.environ,SC2_ACCEL_NATIVE_READBACK=enabled),\
                 patch.object(ui,"_catalog_prop",return_value=prop),patch.object(ui,"send") as send,\
                 patch.object(ui,"native_branch",return_value=("A","B")):
                self.assertTrue(ui.selected_module_path(self.tree,1,["A","B"]))
                self.assertFalse(ui.selected_module_path(self.tree,1,["A","C"]))
                send.assert_not_called()
    def test_interface_cache(self):
        import comtypes.client
        definition=object()
        with patch.object(ui,"_access_interface",None),\
             patch.object(comtypes.client,"GetModule",return_value=SimpleNamespace(IAccessible=definition)) as load:
            self.assertIs(ui.access_interface(),definition)
            self.assertIs(ui.access_interface(),definition)
            load.assert_called_once_with("oleacc.dll")
            with patch.dict(os.environ,SC2_ACCEL_ACCESS_TYPE="0"):
                self.assertIs(ui.access_interface(),definition)
                self.assertEqual(load.call_count,2)
