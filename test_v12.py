"""Launch policy and bounded local I/O checks without Editor or a visible window."""
import hashlib
import os
from pathlib import Path
import tempfile
import threading
import unittest
from unittest.mock import patch
import catalog_launch
import direct_open
import editor_start
import opening_io as io


class Launch(unittest.TestCase):
    def setUp(self):
        folder=self.enterContext(tempfile.TemporaryDirectory())
        self.root=Path(folder)
        self.map=self.root/"Карта с пробелами.SC2Map"
        self.map.write_bytes(os.urandom(2*io.MIB+53))
        self.stop=threading.Event()

    def test_real_read_without_writes(self):
        before=hashlib.sha256(self.map.read_bytes()).digest()
        self.assertEqual(io.read_ahead(self.map,self.stop),self.map.stat().st_size)
        self.assertEqual(before,hashlib.sha256(self.map.read_bytes()).digest())
        self.stop.set()
        self.assertEqual(io.read_ahead(self.map,self.stop),0)

    def test_decline(self):
        self.assertFalse(io.read_ahead(Path("example.SC2Map"),self.stop))
        self.assertFalse(io.read_ahead(self.root,self.stop))
        self.assertFalse(io.read_ahead(Path(r"\\server\test\file.SC2Mod"),self.stop))
        self.assertFalse(io.read_ahead(self.map,self.stop,seconds=0))

    def test_limits(self):
        for size in (1,io.LIMIT-1,io.LIMIT,io.LIMIT+1,2**34):
            ranges=io.regions(size)
            self.assertEqual(sum(n for _,n in ranges),min(size,io.LIMIT))
            self.assertEqual(sum(ranges[-1]),size)
            self.assertEqual(ranges[0][0],0)

    def test_profile(self):
        for options,batch in [({},'1'),({'SC2_V12_FLAT':'0'},'0'),
                              ({'SC2_V11_TREE_SHAPE':'2'},'0'),({'SC2_V11_TREE_BATCH':'0'},'0')]:
            catalog_launch.control_defaults(options)
            self.assertEqual(options['SC2_V11_TREE_BATCH'],batch)
            if batch=='1':
                self.assertEqual(options['SC2_V11_TREE_SHAPE'],'5')
                self.assertEqual(options['SC2_V11_TREE_TEXT'],'1')

    def test_all_direct_opens(self):
        exe=self.root/"Support64"/"SC2Editor_x64.exe"
        exe.parent.mkdir()
        exe.touch()
        for module,flag in direct_open.FLAGS.items():
            with patch.dict(os.environ,{},clear=True),patch.object(direct_open,"GAME",self.root), \
                 patch("sys.argv",["launch","--module",module,str(self.map)]), \
                 patch.object(io,"prepare") as prepare, \
                 patch.object(editor_start,"start_editor",side_effect=InterruptedError) as launch:
                with self.assertRaises(InterruptedError):
                    editor_start.main()
                self.assertEqual(os.environ["SC2_ACCEL_INDEX"],"on-demand")
                prepare.assert_called_once_with(self.map,editor_start.record)
                launch.assert_called_once_with([str(exe),"-product","SC2","-loadfile",str(self.map),"-"+flag])
