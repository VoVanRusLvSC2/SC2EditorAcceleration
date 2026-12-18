import json
import struct
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch
from core import Library
from native import SearchIndex, terrain_image
from toolkit import WarmEditor


class Checks(unittest.TestCase):
    def test_profile_failure_is_saved_and_editor_closed(self):
        import bench_first_open
        import os
        with (tempfile.TemporaryDirectory() as tmp,
              patch.object(bench_first_open,"ROOT",Path(tmp)),
              patch.object(bench_first_open,"WarmEditor") as factory,
              patch.dict(os.environ)):
            editor = factory.return_value
            editor.prepare.side_effect = RuntimeError("startup failed")
            with self.assertRaisesRegex(RuntimeError,"startup failed"):
                bench_first_open.run(Path("Big.SC2Map"),"Cutscenes","cold")
            editor.close.assert_called_once()
            report = Path(tmp)/".work/cold-profiles/cold/result.json"
            self.assertEqual(json.loads(report.read_text())["error"],"startup failed")

    def test_warm_order_and_cancellation(self):
        from threading import Event
        editor = WarmEditor()
        stop = Event()
        visits = []
        def menu(session,receipt,name=None):
            if name is None:
                return ["Data","UI","Triggers"]
            visits.append(name)
        with patch.object(editor,"prepare"), patch("modules.modules",side_effect=menu):
            opened = editor.warm_windows("map","vulkan","UI",stop)
        self.assertEqual(opened,["UI","Data","Triggers"])
        self.assertEqual(visits,[*opened,"UI"])
        def interrupted(session,receipt,name=None):
            if name is None:
                return ["Data","UI"]
            stop.set()
        with patch.object(editor,"prepare"), patch("modules.modules",side_effect=interrupted):
            self.assertEqual(editor.warm_windows("map","vulkan","UI",stop),["UI"])

    def test_desktop_window_preparation(self):
        from direct_open import warm_launched_windows
        from threading import Event
        process = Mock(pid=42)
        process.poll.return_value=None
        frame = [(123,"Cutscenes - [K:/Maps/Big.SC2Map > Scene] - StarCraft II Editor")]
        with (patch("modules.frames",return_value=frame), patch("modules.active_frame",return_value=True),
              patch("modules.window_module",side_effect=[["Cutscenes","Data"],{},{}]) as switch):
            self.assertEqual(warm_launched_windows(process,"Big.SC2Map","Cutscenes",Event()),["Data","Cutscenes"])
        self.assertEqual([call.args[1] for call in switch.call_args_list],[42,42,42])

    def test_map_preparation_queues_selected_module(self):
        from panel import Panel
        panel = Mock()
        panel.version = 0
        panel.pending = {}
        panel.table.get_children.return_value = ()
        panel.module_name.get.return_value = "Cutscenes"
        panel.backend.get.return_value = "vulkan"
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"Demo.SC2Map"
            path.touch()
            panel.auto_module.get.return_value = True
            Panel.load(panel,path)
            kind, run, _ = panel.task.call_args.args
            self.assertEqual(kind,"warm")
            run()
            panel.editor.warm_windows.assert_called_once_with(path,"vulkan","Cutscenes",panel.stop_warm)
            panel.auto_module.get.return_value = False
            panel.task.reset_mock()
            Panel.load(panel,path)
            self.assertEqual([call.args[0] for call in panel.task.call_args_list],["load"])

    def test_native_search_workers(self):
        rows = ["юнит морпех", "триггер 57", "юнит 57"] * 500
        idx = SearchIndex(rows)
        for terms in ([],["57"],["юнит","57"],["missing"]):
            expected = bytes(all(term in row for term in terms) for row in rows)
            for workers in (1,2,3,4):
                self.assertEqual(idx.find(terms,workers),expected)

    def test_search_worker_limit(self):
        rows = ["unit marine", "trigger"] * (512*8)
        idx = SearchIndex(rows)
        self.assertEqual(idx.find(["marine"],16),idx.find(["marine"],1))
        with self.assertRaises(ValueError):
            idx.find([],17)

    def test_heightmap_and_d3d11(self):
        grid = b"HMAP" + struct.pack("<III",101,3,2) + bytes(16)
        data = grid + b"".join(struct.pack("<HHH",x,100,0) for x in (100,4200,100,500,700,400))
        image = terrain_image(data,True)
        self.assertEqual(image.size,(3,2))
        self.assertGreater(len(set(image.getdata())),1)
        with self.assertRaises(ValueError):
            terrain_image(data[:-1],True)

    def test_dependency_changes_and_trigger_identity(self):
        with tempfile.TemporaryDirectory() as tmp:
            base=Path(tmp)
            mapdir,mod=base/"Demo.SC2Map",base/"Base.SC2Mod"
            data=mod/"Base.SC2Data/GameData"
            data.mkdir(parents=True)
            mapdir.mkdir()
            (mapdir/"DocumentInfo").write_text("<DocInfo><Dependencies><Value>file:Base.SC2Mod</Value></Dependencies></DocInfo>")
            catalog=data/"UnitData.xml"
            catalog.write_text('<Catalog><CUnit id="Marine"/></Catalog>')
            (mapdir/"Triggers").write_text('<TriggerData><Library Id="A"><Element Type="Trigger" Id="1"/></Library>'
                                          '<Element Type="Trigger" Id="1"/></TriggerData>')
            locale=mapdir/"ruRU.SC2Data/LocalizedData"
            locale.mkdir(parents=True)
            (locale/"TriggerStrings.txt").write_text("Trigger/Name/lib_A_1=Запуск",encoding="utf8")
            cachedir=base/"cache"
            lib=Library(mapdir,cache=cachedir)
            self.assertEqual(len(lib.search("","Триггеры")),2)
            self.assertEqual(len(lib.search("запуск")),1)
            self.assertEqual(len(lib.search("marine")),1)
            catalog.write_text('<Catalog><CUnit id="Marine"/><CUnit id="Medic"/></Catalog>')
            second=Library(mapdir,cache=cachedir)
            self.assertEqual(len(second.search("Medic")),1)
            self.assertEqual(second.warnings,[])

    def test_warm_reuse_requires_live_instance(self):
        from contextlib import contextmanager
        launches=[]
        @contextmanager
        def fake():
            session=len(launches)
            launches.append(session)
            def post(route, args, timeout=None):
                if route=="/health":
                    return dict(workerRunning=True,instanceId=session,renderBackend="vulkan")
                return dict(renderBackend="vulkan",instanceId=session,pid=session)
            yield post, Path(".")
        with tempfile.TemporaryDirectory() as tmp, patch("toolkit.worker",fake):
            path=Path(tmp)/"test.SC2Map"
            path.write_bytes(b"one")
            editor=WarmEditor()
            self.assertFalse(editor.prepare(path,"vulkan"))
            self.assertTrue(editor.prepare(path,"vulkan"))
            path.write_bytes(b"two")
            self.assertFalse(editor.prepare(path,"vulkan"))
            self.assertEqual(len(launches),1)
            editor.close()


if __name__=="__main__":
    unittest.main()
