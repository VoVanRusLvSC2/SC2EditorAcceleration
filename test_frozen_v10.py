from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from frozen_components import FrozenComponents,freeze
import core

class Snapshots(unittest.TestCase):
    def data(self):
        return [
            [["UI","X","Frame","x","X","","<Frame/>",["a","b"],"0.1.2"],
             ["Unit","U","CUnit","u","U","","<CUnit/>",["a","b"],["Life"]],
             ["Trigger","T","T","t","T","","<Trigger/>",["a"],["B","C"]]],
            {"U":"Unit","T":"Trigger"},["mod"],["warning"]]
    def test_strong_ownership(self):
        data=self.data()
        cache=FrozenComponents()
        self.assertTrue(cache.put("a",data))
        data[0][1][8].append("Changed")
        rows,labels,deps,warnings=cache.get("a")
        self.assertEqual(rows[1][8],["Life"])
        self.assertEqual(rows[0][8],"0.1.2")
        rows[0][7].clear()
        rows[1][8].append("Changed")
        rows[2][8].reverse()
        labels["U"]="bad"
        deps.clear()
        warnings.clear()
        self.assertEqual(list(cache.get("a")),self.data())
    def test_readonly_path(self):
        cache=FrozenComponents()
        cache.put("x",self.data())
        rows,labels,deps,warnings=cache.get("x",True)
        labels.clear()
        for value in (rows,rows[0],rows[0][7],rows[1][8],deps,warnings):
            self.assertIsInstance(value,tuple)
        self.assertEqual(list(cache.get("x")),self.data())
    def test_eviction(self):
        cache=FrozenComponents(count=2)
        cache.put("u",self.data())
        size=cache.size
        cache.put("v",self.data())
        cache.get("u")
        cache.put("w",self.data())
        self.assertIsNone(cache.get("v"))
        self.assertEqual(cache.size,size*2)
        self.assertFalse(FrozenComponents(limit=size-1).put("x",self.data()))
        self.assertFalse(cache.put("bad",([["short"]],{},[],[])))
    def test_concurrent_lifetime(self):
        cache=FrozenComponents(count=3)
        def run(i):
            for j in range(100):
                cache.put(i,self.data())
                entry=cache.get(i)
                if entry is not None:
                    self.assertEqual(list(entry),self.data())
                    entry[0][0][7].clear()
        with ThreadPoolExecutor(4) as pool:
            list(pool.map(run,range(8)))
        self.assertLessEqual(len(cache.items),3)
    def test_end_to_end_invalidates_dependencies(self):
        with tempfile.TemporaryDirectory() as d,patch.dict(os.environ,SC2_ACCEL_FREEZE="ro"):
            root=Path(d)
            doc=root/"temp.SC2Map"
            mod=root/"dep.SC2Mod"
            data=mod/"Base.SC2Data/GameData/UnitData.xml"
            data.parent.mkdir(parents=True)
            data.write_text('<Catalog><CUnit id="Foo"><Health value="1"/></CUnit></Catalog>',"utf8")
            doc.mkdir()
            (doc/"DocumentInfo").write_text("<DocInfo><Dependencies><Value>file:dep.SC2Mod</Value></Dependencies></DocInfo>","utf8")
            def build():
                return core.Library(doc,cache=root/"cache",game_cache=root/"cache")
            first=build()
            self.assertEqual(len(first.search("Health","Data")),1)
            data.write_text('<Catalog><CUnit id="Foo"><Energy value="2"/></CUnit></Catalog>',"utf8")
            second=build()
            self.assertEqual(len(second.search("Energy","Data")),1)
            self.assertFalse(second.search("Health","Data"))
            self.assertEqual(len(first.search("Health","Data")),1)

    def test_library_data_isolation(self):
        with tempfile.TemporaryDirectory() as d:
            base=Path(d)
            doc=base/"Demo.SC2Map"
            file=doc/"Base.SC2Data/GameData/UnitData.xml"
            file.parent.mkdir(parents=True)
            file.write_text('<Catalog><CUnit id="UnitA"><Type value="Phase"/></CUnit></Catalog>',"utf8")
            def lib():
                return core.Library(doc,cache=base/"cache",game_cache=base/"cache")
            one=lib()
            self.assertEqual(len(one.rows),1)
            one.rows.clear()
            one.properties.clear()
            one.paths.clear()
            one.terms.clear()
            public,_=core.build(doc,"ruRU",base/"cache")
            public["rows"][0][7].append("Changed")
            public["rows"].clear()
            two=lib()
            self.assertEqual(two.rows[0][1],"UnitA")
            self.assertEqual(two.properties["Unit","UnitA"],("Type",))
            self.assertFalse(two.search("Changed"))
    def test_private_rollover(self):
        from frozen_components import LibraryComponents
        from core import LastDocument
        cache=LibraryComponents(count=2,limit=50000)
        self.assertTrue(cache.put("a",self.data(),500))
        self.assertFalse(cache.put("b",self.data(),100000))
        self.assertTrue(cache.put("c",self.data(),500))
        cache.get("a")
        self.assertTrue(cache.put("d",self.data(),500))
        self.assertIsNone(cache.get("c"))
        self.assertLessEqual(cache.size,cache.limit)
        last=LastDocument()
        last.put("a",{"rows":[],"assets":{},"labels":{}},4)
        self.assertIsNotNone(last.get("a"))
        self.assertIsNone(last.get("b"))
        last.put("b",{"rows":[],"assets":{},"labels":{}},25*1024*1024)
        self.assertIsNone(last.get("b"))
    def test_dependency_changes_with_default_implementation(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d)
            doc=root/"Map.SC2Map"
            dep=root/"other.SC2Mod"
            data=dep/"Base.SC2Data/GameData/UnitData.xml"
            doc.mkdir()
            (doc/"DocumentInfo").write_text("<DocInfo><Dependencies><Value>file:other.SC2Mod</Value></Dependencies></DocInfo>","utf8")
            def load():
                return core.Library(doc,cache=root/"cache",game_cache=root/"cache")
            self.assertFalse(load().search("First"))
            data.parent.mkdir(parents=True)
            data.write_text('<Catalog><CUnit id="First"/></Catalog>',"utf8")
            one=load()
            self.assertTrue(one.search("First"))
            stamp=data.stat()
            data.write_text('<Catalog><CUnit id="Other"/></Catalog>',"utf8")
            os.utime(data,ns=(stamp.st_atime_ns,stamp.st_mtime_ns))
            self.assertTrue(load().search("Other"))
            self.assertFalse(load().search("First"))
            self.assertTrue(one.search("First"))



class JsonSlices(unittest.TestCase):
    def test_adjacent_mixed_and_gaps(self):
        from component_json import RowSlices,row_bytes
        import zlib
        from itertools import product
        def encode(data):
            return json.dumps(data,ensure_ascii=False).encode()
        with patch.dict(os.environ,SC2_ACCEL_JSON_MIN_KIB="0"):
            for mask in product((False,True),repeat=5):
                pieces=RowSlices()
                rows=[]
                for i,known in enumerate(mask):
                    block=[[f"Компонент {i}😀",i,'", [{}]',['A','B']]]*(i+1)
                    part=(block,{},[],[])
                    if known:
                        view=row_bytes(part,encode(part))
                        self.assertTrue(view)
                        pieces.add(len(rows),len(block),view)
                    rows.extend(block)
                result=dict(rows=rows,labels={"x":"😀\n"},deps=["dep"],assets={"a":"b"},warnings=[])
                expected=encode(result)
                for mode in ("stream","join"):
                    data,length=pieces.compress(result,encode,mode)
                    self.assertEqual(zlib.decompress(data),expected)
                    self.assertEqual(length,len(expected))

    def test_bounded_text(self):
        from frozen_components import LibraryComponents
        data=([["UI","X","Frame","x","X","","<Frame/>",["a","b"],"0.1.2"]],{},[],[])
        cache=LibraryComponents(count=2,text_limit=100)
        view=memoryview(b"x"*70)[2:5]
        for key in ("a","b","a","c","d","d","e"):
            self.assertTrue(cache.put(key,data,12,view))
            self.assertLessEqual(cache.text_size,100)
            self.assertIs(cache.get(key),data)
            self.assertEqual(cache.text_size,sum(value[3] for value in cache.items.values()))
        self.assertIsNone(cache.get("a"))
        self.assertTrue(cache.put("z",data,12,memoryview(b"y"*101)))
        self.assertIsNone(cache.get("z",True)[4])

    def test_artifacts(self):
        import zlib
        from component_json import RowSlices
        with tempfile.TemporaryDirectory() as d:
            base=Path(d)
            doc=base/"Demo.SC2Map"
            data=doc/"Base.SC2Data/GameData"
            data.mkdir(parents=True)
            file=data/"UnitData.xml"
            file.write_text("<Catalog>"+"".join(
                f'<CUnit id="Unit{i}"><Name value="U/{i}"/><File value="Данные/Юнит{i}.m3"/></CUnit>'
                for i in range(1000))+"</Catalog>","utf8")
            (data/"ActorData.xml").write_text('<Catalog><CActor id="t"/></Catalog>',"utf8")
            (doc/"Triggers").write_text('<TriggerData><Element Type="Trigger" Id="te"/></TriggerData>')
            (doc/"bad.SC2Layout").write_text("<bad>")
            (doc/"DocumentInfo").write_text("<DocInfo/>")
            text=doc/"ruRU.SC2Data/LocalizedData/GameStrings.txt"
            text.parent.mkdir(parents=True)
            for i in range(2):
                text.write_text(f"U/37=Юнит {i}","utf8")
                outputs=[]
                for mode in ("off","stream","join"):
                    cache=base/mode
                    with patch.dict(os.environ,SC2_ACCEL_JSON_PARTS=mode):
                        result,key=core.build(doc,"ruRU",cache,_readonly=True)
                    packed=(cache/"index"/(key+".z")).read_bytes()
                    raw=zlib.decompress(packed)
                    self.assertEqual(raw,core.serialize_index(result))
                    outputs.append(raw)
                self.assertEqual(outputs[0],outputs[1])
                self.assertEqual(outputs[1],outputs[2])

if __name__=="__main__":
    unittest.main()
