"""Verify target filtering and matched command lines without starting Galaxy Editor."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch, Mock
import win32event
import compare13 as c


class Modules(unittest.TestCase):
    def test_matched_sessions(self):
        with TemporaryDirectory() as tmp, patch("direct_open.GAME",Path(tmp)):
            exe=Path(tmp)/"Support64"/"SC2Editor_x64.exe"
            exe.parent.mkdir()
            exe.touch()
            doc=Path(tmp)/"Test.SC2Map"
            doc.touch()
            for name,flag in c.FLAGS.items():
                with self.subTest(module=name):
                    args=c.command(doc,name)
                    self.assertEqual(args,[str(exe),"-product","SC2","-loadfile",str(doc),"-"+flag])
                    with patch.object(c.subprocess,"Popen") as original,patch.object(c,"start_editor") as accelerated, \
                         patch.object(c,"prepare"),patch.object(c,"warm_install"),patch.object(c,"monitor") as monitor:
                        def respond(pid,start,log,target,module):
                            self.assertEqual((target,module),("test.sc2map",name))
                            log("hook-registered")
                            log("window-replied",sinceLaunchMs=100)
                        monitor.side_effect=respond
                        for arm in c.ORDER[:2]:
                            self.assertEqual(c.trial(args,arm),100)
                        self.assertEqual(original.call_args.args,accelerated.call_args.args)

    def test_only_requested_window_counts(self):
        for module,local in (("UI","Интерфейс"),("Data","Данные"),("Triggers","Триггеры"),
                             ("Cutscenes","Кат-сцены")):
            for title in (module,local):
                with self.subTest(title=title):
                    captions=[f"{label} - [{doc}.SC2Map] - StarCraft II Editor"
                              for label,doc in (("Terrain","A"),(title,"B"),(title,"A"))]
                    log=Mock()
                    with patch.dict("os.environ",{"SC2_V13_REPORT":"1"}), \
                         patch("win32api.OpenProcess"),patch("win32event.WaitForSingleObject",
                            side_effect=[win32event.WAIT_TIMEOUT]*3+[0]), \
                         patch("picker_windows.foreground",return_value=12), \
                         patch("picker_windows.pid_of",return_value=42), \
                         patch("picker_windows.caption",side_effect=captions), \
                         patch("modules.responsive_document",return_value=True) as ready:
                        c.monitor(42,0,log,"a.sc2map",module)
                        ready.assert_called_once_with(12,captions[-1])
                        self.assertEqual([x.kwargs["module"] for x in log.call_args_list
                                          if x.args==("window-replied",)],[module])
