import unittest
from unittest.mock import patch,Mock
import compare13 as c

class Compare(unittest.TestCase):
    args=["editor.exe","-product","SC2","-loadfile","A.SC2Map","-modtrigger"]

    def reply(self,pid,start,log,target,module):
        self.assertEqual((target,module),("a.sc2map","Triggers"))
        for v in (100,200):
            log("window-replied",sinceLaunchMs=v)

    def test_original(self):
        with patch.object(c.subprocess,"Popen") as popen,patch.object(c,"start_editor") as ext, \
             patch.object(c,"warm_install") as warm,patch.object(c,"prepare") as prep, \
             patch.object(c,"monitor",self.reply):
            self.assertEqual(c.trial(self.args,"Original"),100)
            popen.assert_called_once()
            for f in (ext,warm,prep):
                f.assert_not_called()

    def test_extension(self):
        def observe(pid,start,log,*args):
            log("hook-registered")
            self.reply(pid,start,log,*args)
        with patch.object(c,"start_editor"),patch.object(c,"warm_install") as warm, \
             patch.object(c,"prepare") as prep,patch.object(c,"monitor",observe):
            self.assertEqual(c.trial(self.args,"V13"),100)
            warm.return_value.set.assert_called_once()
            prep.return_value.set.assert_called_once()

    def test_reject_fallback(self):
        with patch.object(c,"start_editor"),patch.object(c,"warm_install"), \
             patch.object(c,"prepare"),patch.object(c,"monitor",self.reply):
            with self.assertRaises(RuntimeError):
                c.trial(self.args,"V13")

    def test_reject_missing(self):
        with patch.object(c.subprocess,"Popen"),patch.object(c,"monitor"):
            with self.assertRaises(RuntimeError):
                c.trial(self.args,"Original")

    def test_ratio(self):
        self.assertNotIn("×",c.report("Triggers",[100]))
        self.assertIn("2.00×",c.report("Triggers",[100,50,1000]))
        self.assertIn("0.50×",c.report("Triggers",[100,50,350,100]))
