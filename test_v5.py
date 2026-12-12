from concurrent.futures import ThreadPoolExecutor
import ctypes
import hashlib
import os
from pathlib import Path
import tempfile
import threading
import unittest
from unittest.mock import patch, Mock

from core import Library, build
import native
import picker_windows as ui
from toolkit import WarmEditor
from workload import WorkBudget, worker_count


class TerrainStroke(unittest.TestCase):
    @staticmethod
    def grid(changes=()):
        import struct
        value=bytearray(struct.pack("<4sIII16x",b"HMAP",101,3,2)+bytes(36))
        for i in changes:
            value[32+6*i]=8
        return bytes(value)

    def test_patch_and_history(self):
        from bench_brush import verify
        a=self.grid()
        b=self.grid([1,4])
        area=(1,0,2,2)
        good=verify(a,b,a,b,area)
        self.assertTrue(good["verified"])
        self.assertEqual(good["heightChangesInside"],2)
        for stroke,undo,redo in [(a,a,a),(b,b,b),(b,a,a),(self.grid([1,2]),a,self.grid([1,2]))]:
            self.assertFalse(verify(a,stroke,undo,redo,area)["verified"])

    def test_invalid_inputs_and_flags(self):
        from bench_brush import verify
        a=self.grid()
        with self.assertRaises(ValueError):
            verify(a,a[:-1],a,a,(0,0,1,1))
        with self.assertRaises(ValueError):
            verify(a,a,a,a,(-1,0,1,1))
        flags=a[:37]+b"1"+a[38:]
        self.assertFalse(verify(a,flags,a,flags,(0,0,1,1))["verified"])


class Scheduling(unittest.TestCase):
    def test_limit_and_exceptions(self):
        queue=WorkBudget()
        with queue.slots(4,3):
            with queue.slots(4,3,foreground=True) as actual:
                self.assertEqual(actual,1)
        with self.assertRaises(RuntimeError):
            with queue.slots(8,4):
                raise RuntimeError("interrupted")
        self.assertEqual(queue.used,0)
        self.assertEqual([worker_count(16,n*512,512) for n in (1,3,4,9,20)], [1,2,4,8,16])

    def test_interaction_defers_background_allows_search_and_cancellation(self):
        with patch.dict(os.environ,SC2_ACCEL_ADAPTIVE="1"):
            queue=WorkBudget()
            stop=threading.Event()
            queue.interact(10)
            with ThreadPoolExecutor(1) as pool:
                waiting=pool.submit(queue.checkpoint,stop.is_set)
                with queue.slots(16,16,foreground=True) as n:
                    self.assertEqual(n,2)
                    self.assertFalse(waiting.done())
                stop.set()
                with self.assertRaises(InterruptedError):
                    waiting.result(2)

    def test_budget_resume(self):
        queue=WorkBudget()
        queue.interact(.03)
        with ThreadPoolExecutor(1) as pool:
            pool.submit(queue.checkpoint).result(2)
        self.assertEqual(queue.used,0)


class SavedMap(unittest.TestCase):
    def setUp(self):
        t=tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.cache=Path(t.name)/"cache"
        self.path=Path(t.name)/"Map.SC2Map"
        self.path.mkdir()

    def add(self,name,text):
        p=self.path/name
        p.parent.mkdir(parents=True,exist_ok=True)
        p.write_text(text,"utf8")
        return p

    def library(self):
        return Library(self.path,cache=self.cache,game_cache=self.cache)

    def test_trigger_reference_uses_type_and_library_and_survives_cycle(self):
        self.add("Triggers",'''<TriggerData>
        <Element Type="Category" Id="C"><Item Type="Trigger" Id="T"/></Element>
        <Element Type="Trigger" Id="T"><Item Type="FunctionCall" Id="F"/></Element>
        <Element Type="FunctionCall" Id="F"><Item Type="Param" Id="P"/></Element>
        <Element Type="Param" Id="P"><Item Type="FunctionCall" Id="F"/>
          <Variable Type="Variable" Library="B" Id="V"/></Element>
        <Element Type="Variable" Id="V"/>
        <Library Id="B"><Element Type="Variable" Id="V"/></Library>
        </TriggerData>''')
        self.add("ruRU.SC2Data/LocalizedData/TriggerStrings.txt","Category/Name/C=Папка\nTrigger/Name/T=Таймер")
        lib=self.library()
        ids={row[1]:i for i,row in enumerate(lib.rows)}
        self.assertEqual(lib.paths[ids["T"]],("Папка","Таймер"))
        self.assertEqual(lib.usages(lib.rows[ids["lib_B_V"]]),[ids["T"]])
        self.assertFalse(lib.usages(lib.rows[ids["V"]]))
        self.assertFalse(lib.search("","Data"))
        self.assertEqual(lib.search("таймер папка","Триггеры"),[ids["T"]])

    def test_layout_paths_and_edit_invalidation(self):
        doc=self.add("Base.SC2Data/UI/Layout/Frame.SC2Layout",'''<Desc>
            <Frame name="Left" type="Pane"><Animation name="Play"/></Frame>
            <Frame name="Right" type="Pane"><Animation name="Play"/></Frame></Desc>''')
        lib=self.library()
        self.assertEqual(len(lib.search("Play","UI")),2)
        index,=lib.search("right play","UI")
        self.assertEqual(lib.paths[index],("Frame","Right [Pane]","Play [Animation]"))
        doc.write_text("<Desc><Frame name='Changed'/></Desc>","utf8")
        self.assertFalse(self.library().search("Play","UI"))
        self.assertEqual(len(self.library().search("Changed","UI")),1)

    def test_saved_index_watches_mod_and_missing_override(self):
        from model_catalog import source_stamp,current_sources
        mod=self.path.parent/"V5Fixture.SC2Mod"
        mod.mkdir()
        self.add("DocumentInfo","<DocInfo><Dependencies><Value>file:Mods/V5Fixture.SC2Mod</Value>"
                 "</Dependencies></DocInfo>")
        watched={}
        Library(self.path,cache=self.cache,game_cache=self.cache,
                watch=lambda p:watched.update({p:source_stamp(p)}))
        self.assertIn(mod,watched)
        self.assertIn(mod.parent/"Mods"/mod.name,watched)
        self.assertTrue(current_sources(watched))
        (mod/"Triggers").write_text("<TriggerData/>","utf8")
        self.assertFalse(current_sources(watched))

    def test_data_properties_and_component_refresh(self):
        file=self.add("Base.SC2Data/GameData/UnitData.xml",
            '<Catalog><CUnit id="Foo"><LifeMax value="1"/></CUnit></Catalog>')
        lib=self.library()
        idx,=lib.search("lifemax","Data")
        self.assertEqual(lib.rows[idx][:2],("Unit","Foo"))
        self.assertEqual(lib.properties["Unit","Foo"],("LifeMax",))
        file.write_text('<Catalog><CUnit id="Foo"><LifeStart value="1"/></CUnit></Catalog>')
        self.assertFalse(self.library().search("lifemax","Data"))

    def test_native_model_projection_preserves_siblings_and_escapes(self):
        xml=('<Catalog><CModel id="Русский"><Model value="A&amp;B.m3"/><Name value="Yh"/></CModel>'
             '<CModel id="b"/><CModel id="c" Model="C.m3"></CModel>'
             '<CActor id="skip"/><CModel id="d"><Model value="D.m3"/></CModel></Catalog>')
        if not hasattr(native.lib,"ProjectModelXml"):
            self.skipTest("Rebuild accelerator DLL")
        self.assertEqual(native.model_fields(xml.encode()),
            [("Русский","Yh","A&B.m3"),("b","",""),("c","","C.m3"),("d","","D.m3")])
        self.assertIsNone(native.model_fields(b"<Catalog><CModel>"))
        self.assertIsNone(native.model_fields(b"<Catalog xmlns='other'><CModel/></Catalog>"))

    def test_model_projection_handles_extra_metadata(self):
        from model_catalog import model_row
        self.add("Base.SC2Data/GameData/ModelData.xml",
            '<Catalog><CModel id="Marine"><Model value="Marine.m3"/></CModel></Catalog>')
        data,_=build(self.path,"ruRU",self.cache,models_only=True)
        self.assertEqual(model_row(data["rows"][0],{},str(self.path))[1:3],("Marine","Marine.m3"))

    def test_multicore_decode_matches_single_worker(self):
        data="<Catalog>"+"".join(f'<CUnit id="Foo{i}"><LifeMax value="2"/></CUnit>' for i in range(50))+"</Catalog>"
        self.add("Base.SC2Data/GameData/UnitData.xml",data)
        self.add("Base.SC2Data/GameData/ActorData.xml",data)
        with patch.object(native,"WORKERS",1):
            first=build(self.path,"ruRU",self.cache)[0]
        with patch.object(native,"WORKERS",2),patch.dict(os.environ,SC2_ACCEL_XML_KIB="1"):
            second=build(self.path,"ruRU",self.cache/"new")[0]
        self.assertEqual(first,second)

    def test_memory_cache_ownership_and_eviction(self):
        from core import ComponentCache
        cache=ComponentCache(limit=10,count=2)
        cache.put("x",b"[1]")
        cache.put("y",b"[2]")
        cache.get("x").append(3)
        cache.put("z",b"[3]")
        self.assertIsNone(cache.get("y"))
        self.assertEqual(cache.get("x"),[1])
        cache.put("z",b"[123456]")
        self.assertIsNone(cache.get("x"))
        self.assertEqual(cache.size,8)

    def test_cancelled_work_not_published(self):
        self.add("Triggers","<TriggerData/>")
        with self.assertRaises(InterruptedError):
            build(self.path,"ruRU",self.cache,cancelled=lambda:True)
        self.assertFalse(list(self.cache.rglob("*.z")))


class IntegrationGuards(unittest.TestCase):
    def test_path_revalidated(self):
        tree=Mock(tree=20)
        def send(hwnd,message,wp,lp,flags,ms,reply):
            req=ctypes.cast(lp,ctypes.POINTER(ui.CatalogRequest)).contents
            self.assertEqual(req.tag,0x53433550)
            self.assertEqual(ctypes.string_at(req.data,req.size).decode("utf-16-le"),"A\0B\0")
            ctypes.cast(reply,ctypes.POINTER(ctypes.c_size_t))[0]=7
            return 1
        with patch.object(ui,"_catalog_prop",return_value=1),patch.object(ui,"send",side_effect=send), \
                patch.object(ui,"native_branch",side_effect=[("A","B"),("C","B")]):
            self.assertEqual(ui.module_candidate(tree,("A","B")),7)
            self.assertIsNone(ui.module_candidate(tree,("A","B")))
            self.assertIsNone(ui.module_candidate(tree,("A","\0B")))

    def test_compilation_is_always_explicit_and_needs_compiler_proof(self):
        with tempfile.TemporaryDirectory() as d:
            f=Path(d)/"a.SC2Map"
            f.write_bytes(b"map")
            ed=WarmEditor()
            ed.key=(f,hashlib.sha256(b"map").digest(),"vulkan")
            ed.prepare=Mock(return_value=True)
            ed.current_copy_matches=Mock(return_value=True)
            passed={"status":"NATIVE_XML_TO_GALAXY_BACKGROUND_PASSED",
                    "nativeGenerationVerified":True,"nativeCompilePassed":True,"compilerErrors":0,
                    "steps":{"compile":{"nativeCompilePassed":True,"compilerErrors":0}}}
            failed=[{"nativeGenerationVerified":True},dict(passed,compilerErrors=1),
                    dict(passed,steps={"compile":{"nativeCompilePassed":True,"compilerErrors":1}}),
                    dict(passed,steps={"compile":None}),dict(passed,status="STARTED_NOT_CONFIRMED")]
            ed.job=Mock(side_effect=failed+[passed])
            for _ in failed:
                self.assertFalse(ed.execute(f,"vulkan","triggers")["verifiedCompilation"])
            self.assertTrue(ed.execute(f,"vulkan","triggers")["verifiedCompilation"])
            self.assertEqual(ed.job.call_count,len(failed)+1)

    def test_compiler_locale_tracks_content(self):
        from toolkit import compile_locale
        source=Path("locale-test.SC2Map")
        compile_locale.cache_clear()
        with patch("archive.read_entry",side_effect=[b"Category/Name/A=x",OSError()]) as read:
            self.assertEqual(compile_locale(source,b"1"),"ruRU")
            self.assertEqual(compile_locale(source,b"1"),"ruRU")
            self.assertEqual(compile_locale(source,b"2"),"enUS")
            self.assertEqual(read.call_count,2)

    def test_http_422_checks_job_identity_and_operation(self):
        from toolkit import failure_response
        from urllib.error import HTTPError
        import io,json
        def call(identifier="test",op="compile_current",code=422):
            payload=dict(jobId=identifier,operation=op,status="FAILED",
                         result=dict(status="FAILED",compilerErrors=18))
            err=HTTPError("http://localhost/jobs/wait",code,"failed",{},
                          io.BytesIO(json.dumps(payload).encode()))
            return failure_response(err,"/jobs/wait",{"job_id":"test"})
        self.assertEqual(call()["result"]["compilerErrors"],18)
        for override in [{"identifier":"different"},{"op":"read_data"},{"code":500}]:
            with self.assertRaises(RuntimeError):
                call(**override)

    def test_failed_compiler_diagnostics_reach_panel(self):
        failed={"status":"FAILED","failureKind":"NATIVE_COMPILE_ERRORS",
                "compilerErrors":3,"nativeCompilePassed":False}
        ed=WarmEditor()
        ed.post=Mock(side_effect=[{"jobId":"1"},{"job":{"status":"FAILED","result":failed}}])
        self.assertEqual(ed.job("compile_current",{},180),failed)
        self.assertIsNone(ed.current_job)

    def test_stale_compile_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            f=Path(d)/"a.SC2Map"
            f.write_bytes(b"map")
            ed=WarmEditor()
            ed.key=(f,hashlib.sha256(b"map").digest(),"vulkan")
            ed.prepare=Mock(return_value=True)
            ed.current_copy_matches=Mock(return_value=True)
            ed.job=lambda *args: f.write_bytes(b"changed") and {}
            with self.assertRaisesRegex(RuntimeError,"устарел"):
                ed.execute(f,"vulkan","triggers")


if __name__=="__main__":
    unittest.main()
