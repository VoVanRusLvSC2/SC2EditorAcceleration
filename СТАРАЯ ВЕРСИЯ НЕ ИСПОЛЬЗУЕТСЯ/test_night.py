from concurrent.futures import Future
from contextlib import ExitStack
from pathlib import Path
import json
import os
import queue
import tempfile
import unittest
from unittest.mock import Mock, patch

import bench_playback as playback
import bench_visible as visible
import catalog_launch as launch
import core
from cutscene_layout import CutsceneLayout
import model_catalog as catalog
from panel import Panel
import picker_windows as ui
import sc2_fps_ab as ab


class LaunchChecks(unittest.TestCase):
    def test_single_process_in_fallback(self):
        for reason in ("disabled","missing-library","unsupported-version"):
            with patch.object(launch,"compatibility",return_value=reason), \
                    patch.object(launch.subprocess,"Popen") as start:
                start.return_value.pid = 55
                with launch.start_editor(["Editor.exe","a b.SC2Map"]) as pid:
                    self.assertEqual(pid,55)
                    start.assert_called_once()

    def test_wrong_version_and_missing_dll(self):
        with patch.dict(os.environ,SC2_ACCEL_CATALOG="1"),patch.object(launch,"LIBRARY",Path("absent.dll")):
            self.assertEqual(launch.compatibility(Path("Editor.exe")),"missing-library")
        with patch.dict(os.environ,SC2_ACCEL_CATALOG="1"),patch.object(launch,"LIBRARY",Path(__file__)), \
                patch.object(Path,"samefile",return_value=True):
            self.assertEqual(launch.compatibility(Path(__file__)),"unsupported-version")

    def test_no_second_launch_on_hook_failure_and_cleanup(self):
        for hook in [0,99]:
            process, thread, user, dll = Mock(),Mock(),Mock(),Mock()
            user.SetWindowsHookExW.return_value=hook
            with patch.object(launch,"compatibility",return_value="compatible"), \
                    patch.object(launch.c,"WinDLL",side_effect=[dll,user]), \
                    patch("win32process.CreateProcess",return_value=(process,thread,56,64)) as start:
                with self.assertRaisesRegex(RuntimeError,"closed"):
                    with launch.start_editor(["editor.exe","Папка с пробелами/Карта.SC2Map"]) as pid:
                        self.assertEqual(pid,56)
                        self.assertIn('"Папка с пробелами/Карта.SC2Map"',start.call_args.args[1])
                        user.UnhookWindowsHookEx.assert_not_called()
                        raise RuntimeError("closed")
                start.assert_called_once()
                self.assertEqual(user.UnhookWindowsHookEx.call_count,int(bool(hook)))
                thread.Close.assert_called_once()
                process.Close.assert_called_once()

    def test_pure_control_has_no_picker_or_catalog(self):
        with patch.object(visible,"command",return_value=["sc2editor.exe"]), \
                patch.dict(os.environ, SC2_ACCEL_CATALOG_HOST="bad"):
            cmd, env=visible.configuration("V0",Path("."),Path("."),"Terrain",Path("."))
            self.assertEqual(cmd,["sc2editor.exe"])
            self.assertNotIn("SC2_ACCEL_CATALOG_HOST",env)

    def test_style_owner_and_reopen(self):
        with ExitStack() as stack:
            mocks={k:stack.enter_context(patch.object(ui,k)) for k in (
                "pid_of","control_id","children","ancestor","cls","get_long","set_long","position")}
            mocks["pid_of"].return_value=8
            mocks["control_id"].return_value=25
            mocks["children"].return_value=[4]
            mocks["ancestor"].return_value=3
            mocks["cls"].return_value="SysTreeView32"
            mocks["get_long"].side_effect=[1,0x8003,0x8001,3]
            layout=CutsceneLayout(8)
            layout.observe([(3,"Cutscenes - [x")])
            layout.restore()
            mocks["set_long"].assert_called_with(4,-16,3)
            layout.observe([(3,"Cutscenes - [x")])
            self.assertIsNone(layout.tree)
            mocks["children"].return_value=[7]
            layout.observe([(3,"Cutscenes - [x")])
            layout.restore()
            self.assertEqual(mocks["set_long"].call_count,2)
            mocks["children"].return_value=[9]
            layout.observe([(3,"Cutscenes - [x")])
            mocks["pid_of"].return_value=42
            layout.restore()
            self.assertEqual(mocks["set_long"].call_count,3)


class Lifecycle(unittest.TestCase):
    def test_stale_native_completion_cannot_release_new_job(self):
        panel=Mock()
        panel.events=queue.SimpleQueue()
        panel.native_busy=True
        panel.version=4
        panel.pending={"native":Future()}
        callback=Mock()
        panel.events.put(("native",3,None,Future(),callback))
        Panel.poll(panel)
        self.assertTrue(panel.native_busy)
        current=panel.pending["native"]
        current.set_result("new")
        panel.events.put(("native",4,None,current,callback))
        Panel.poll(panel)
        callback.assert_called_once_with("new")
        self.assertFalse(panel.native_busy)
        self.assertFalse(panel.pending)

    def test_incremental_directory_and_locales(self):
        # Keep the original assertion about ElementTree on the fallback path.
        with patch.dict(os.environ,SC2_ACCEL_SAVED_XML="off"):
            self.incremental_directory(core.ET,"fromstring")

    def test_incremental_directory_native(self):
        import native
        with patch.dict(os.environ,SC2_ACCEL_SAVED_XML="all"):
            self.incremental_directory(native,"saved_records")

    def incremental_directory(self,parser,method):
        with tempfile.TemporaryDirectory() as temp,patch.dict(os.environ,SC2_ACCEL_COMPONENTS="1"):
            base=Path(temp)
            doc=base/"Карта с пробелами.SC2Map"
            data=doc/"Base.SC2Data/GameData"
            data.mkdir(parents=True)
            a,b=data/"ModelData.xml",data/"UnitData.xml"
            a.write_text('<Catalog><CModel id="abc"/></Catalog>')
            b.write_text('<Catalog><CUnit id="abc"/></Catalog>')
            first,key=core.build(doc,"ruRU",base/"cache")
            stamp=b.stat()
            b.write_text('<Catalog><CUnit id="xyz"/></Catalog>')
            os.utime(b,ns=(stamp.st_atime_ns,stamp.st_mtime_ns))
            with patch.object(parser,method,wraps=getattr(parser,method)) as decode:
                after,other=core.build(doc,"ruRU",base/"cache")
                self.assertEqual(decode.call_count,1)
            self.assertNotEqual(key,other)
            self.assertNotEqual(first,after)
            self.assertNotEqual(other,core.fingerprint(doc,"enUS"))
            rebuilt,_=core.build(doc,"ruRU",base/"fresh")
            self.assertEqual(after,rebuilt)

    def test_dependency_changes_without_map_touch(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"mod.SC2Mod"
            watch={path:catalog.source_stamp(path)}
            path.write_bytes(b"a")
            self.assertFalse(catalog.current_sources(watch))
            watch[path]=catalog.source_stamp(path)
            self.assertTrue(catalog.current_sources(watch))
            previous=path.stat()
            path.write_bytes(b"b")
            os.utime(path,ns=(previous.st_atime_ns,previous.st_mtime_ns))
            self.assertFalse(catalog.current_sources(watch))
            path.write_bytes(b"bc")
            self.assertFalse(catalog.current_sources(watch))
            with self.assertRaises(InterruptedError):
                list(catalog.batches(path,cancelled=lambda:True))

    def test_filter_duplicate_and_cancel(self):
        tree=Mock(tree=30)
        tree.children.return_value=[1,2]
        tree.label.return_value="a.m3"
        with patch.object(ui,"pid_of",return_value=4),patch.object(ui,"ancestor",return_value=5), \
                patch.object(ui,"visible",return_value=True),patch.object(ui,"linked_to",return_value=True), \
                patch.object(ui,"tree_message") as command:
            for stop in (False,True):
                with self.assertRaises(ValueError):
                    ui._select_archive_file(tree,["a.m3"],4,5,"map",lambda:stop)
            self.assertEqual(tree.label.call_count,2)
            command.assert_not_called()

    def test_data_fresh_field(self):
        with patch.object(ui,"field_context",return_value=(1,3,"other.m3")),patch.object(ui,"send") as send:
            with self.assertRaises(ValueError):
                ui.apply_path(1,2,1,"old.m3","new.m3")
            send.assert_not_called()


class FrameChecks(unittest.TestCase):
    def setUp(self):
        self.log="ab-v1 abc pid=1 backend=vulkan sleep=0 profile=0 status=00000000"
        self.report=dict(pid=1,actualBackend="vulkan",backend="vulkan",instance="own",created=1,
            passes=[dict(playback=True,passNumber=i,viewport=2,root=1,viewportSize=(10,20),
                     firstTick=i*100,lastTick=i*100+30,frequency=1,startTick=i*100,endTick=i*100+30,
                     sceneTimes=list(range(30)),**playback.summarize(list(range(31)),1)) for i in [1,2]])

    def verify(self):
        ab.verify(self.report,self.log,"B","abc",False,False)

    def test_good_and_bad_passes(self):
        self.verify()
        for key,value in [("viewport",3),("passNumber",1),("endTick",210),
                          ("sceneTimes",[2]*30),("frames",1),("durationSeconds",12)]:
            with patch.dict(self.report["passes"][1],{key:value}),self.assertRaises(ValueError):
                self.verify()
        with patch.dict(self.report,actualBackend="legacy"),self.assertRaises(ValueError):
            self.verify()
        self.report["passes"].reverse()
        with self.assertRaises(ValueError):
            self.verify()

    def test_unmarked_mismatch_and_duplicates(self):
        self.log=""
        with self.assertRaises(ValueError):
            self.verify()
        with self.assertRaises(ValueError):
            playback.summarize([0,5,5],1000)
        self.assertEqual([ab.order(i,False) for i in range(2)],["AB","BA"])
        p=playback.summarize([0,5,60,200],1000)
        self.assertEqual(p["averageFps"],15)
        self.assertAlmostEqual(p["fractionsOverMs"]["100"],1/3)

    def test_mismatched_sdk(self):
        with patch.object(ab.subprocess,"check_output",return_value=b"other"),self.assertRaises(ValueError):
            ab.check_sdk(Path("."))


class MoreChecks(unittest.TestCase):
    def test_paired_double_needs_equivalence(self):
        from bench_compare import paired
        raw=[(2.5,1.0)]*4+[(1,1)]
        self.assertFalse(paired(raw)["stableDouble"])
        self.assertFalse(paired(raw[:4],equivalent=True)["stableDouble"])
        self.assertTrue(paired(raw,equivalent=True)["stableDouble"])
        self.assertEqual(paired(raw)["wins"],4)
        self.assertIsNone(paired([]))
        self.assertEqual(paired([(10,15)],higher=True)["percent"],50)

    def test_only_retry_incomplete_level(self):
        tree=Mock(tree=20)
        counts=[0,0]
        def children(node=0):
            if node==0:
                counts[0]+=1
                return [40]
            counts[1]+=1
            if counts[1]==1:
                raise ui.TreeBusy("busy")
            return [42]
        tree.children.side_effect=children
        tree.label.side_effect={40:"Assets",42:"Marine.m3"}.__getitem__
        def message(_,msg,arg,node=None):
            if msg==0x110A and arg==3:
                return {40:0,42:40}[node]
            return 42
        with patch.object(ui,"pid_of",return_value=1),patch.object(ui,"ancestor",return_value=10), \
             patch.object(ui,"visible",return_value=True),patch.object(ui,"linked_to",return_value=True), \
             patch.object(ui,"tree_message",side_effect=message),patch.object(ui.time,"sleep"):
            ui._select_archive_file(tree,["Assets","Marine.m3"],1,10,"map",lambda:False)
        self.assertEqual(counts,[1,2])

    def test_only_one_source_check_in_flight(self):
        from model_picker import Picker
        p=Picker.__new__(Picker)
        p.document=Path("sample.SC2Map")
        p.version=22
        p.signature=("sample",("old",),False)
        p.source_job=None
        p.watched={}
        p.indexer=Mock()
        p.indexer.submit.return_value.done.return_value=False
        p.events=queue.SimpleQueue()
        p.check_sources()
        p.check_sources()
        p.indexer.submit.assert_called_once()
        with patch("model_picker.source_stamp",return_value=("new",)):
            p.indexer.submit.call_args.args[0]()
        self.assertEqual(p.events.get_nowait(),("outdated",22,None))

    def test_scene_return_is_new_generation(self):
        from model_picker import Picker
        p=Picker.__new__(Picker)
        p.search=Mock()
        p.context=(10,None)
        p.open_id=2
        p.scene_title=None
        p.scene_version=0
        p.pid=91
        p.window=True
        p.scenes=Mock()
        p.events=queue.SimpleQueue()
        with patch("model_picker.ui.caption",side_effect=["Cutscenes - [A]","Cutscenes - [B]","Cutscenes - [A]"]), \
             patch("model_picker.ui.scene_items",return_value=[]) as inspect:
            p.refresh_scene()
            stale=p.scenes.submit.call_args.args[0]
            p.refresh_scene()
            p.refresh_scene()
            stale()
            inspect.assert_not_called()
            p.scenes.submit.call_args.args[0]()
            self.assertEqual(p.events.get_nowait()[1],(2,"Cutscenes - [A]",3))

    def test_explicit_cyrillic_path_and_optional_import_failure(self):
        import sys
        import editor_start
        import contextlib
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"Моя карта.SC2Map"
            path.touch()
            import direct_open
            (Path(temp)/"Support64").mkdir()
            (Path(temp)/"Support64/SC2Editor_x64.exe").touch()
            calls=[]
            def launch(command):
                calls.append("launch")
                return contextlib.nullcontext(123)
            with patch.object(direct_open,"GAME",Path(temp)), \
                 patch("launch_cache.prime",side_effect=lambda *a,**kw:calls.append("prime")), \
                 patch.object(sys,"argv",["editor_start.py","--module","Data",str(path)]), \
                 patch.object(editor_start,"start_editor",side_effect=launch) as start, \
                 patch("win32process.SetPriorityClass"),patch("win32event.WaitForSingleObject") as wait, \
                 patch("win32api.OpenProcess",return_value=Mock()),patch("opening_burst.snapshot",return_value=None), \
                 patch.dict(sys.modules,model_picker=None):
                editor_start.main()
            self.assertEqual(calls,["prime","launch"])
            start.assert_called_once()
            command,=start.call_args.args
            self.assertEqual(command[-2:],[str(path),"-moddata"])
            wait.assert_called_once()

    def test_ui_does_not_read_unneeded_siblings(self):
        import bench_controls as controls
        def nodes(parent=0):
            if parent==0:
                yield 21
                yield 22
            if parent==21:
                yield 31
                raise AssertionError("Read past the target")
            if parent==22:
                yield 32
        tree=Mock(tree=99)
        tree.children.side_effect=nodes
        tree.label.side_effect={31:"ShowAnimation [Animation]"}.__getitem__
        with ExitStack() as stack:
            for name,value in dict(pid_of=2,caption="UI",children=[99],cls="SysTreeView32",
                    visible=True,enabled=True,control_id=18,NativeTree=tree,native_branch=("ShowAnimation [Animation]",)).items():
                stack.enter_context(patch.object(ui,name,return_value=value))
            stack.enter_context(patch.object(controls.modules,"map_caption",return_value="test.sc2map"))
            stack.enter_context(patch.object(ui,"tree_message",side_effect=[0,1,31]))
            value=controls.select_named_leaf(10,2,None)
            self.assertEqual(value["nodesVisited"],2)
            self.assertEqual(tree.label.call_count,2)
