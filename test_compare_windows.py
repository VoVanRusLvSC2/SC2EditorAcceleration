"""Drive the whole sequence with simulated frames, clocks and menu responses."""
from unittest.mock import patch,Mock
import unittest
import ctypes
import compare_windows as c
from session13 import ALIASES
from catalog_launch import control_defaults

class Windows(unittest.TestCase):
    def simulate(self,first,russian=False,interrupt=False,missing=None):
        names=[n for n in c.WINDOWS if n!=missing]
        labels={v:k for k,v in ALIASES.items()} if russian else {}
        opened=[first]
        clock=[2.]
        def wait(handle,ms):
            clock[0]+=.05
            self.assertLess(clock[0],8)
            return c.win32event.WAIT_TIMEOUT
        def owner(hwnd,p):
            ctypes.cast(p,ctypes.POINTER(c.win.w.DWORD))[0]=81
            return 7
        def post(hwnd,msg,item,value):
            self.assertEqual(hwnd,len(opened))
            self.assertEqual(msg,273)
            opened.append(names[item-10])
            return True
        def frames(desk,pid):
            return [(i,f"{labels.get(n,n)} - StarCraft II Editor" if n in ("Terrain","AI") else f"{labels.get(n,n)} - [Test.SC2Map] - StarCraft II Editor")
                    for i,n in enumerate(opened,1)]
        run=c.Series("Test.SC2Map",Mock())
        with patch.object(c,"sample",return_value=(5,())),patch.object(c.win32api,"OpenProcess"),patch.object(c.win32event,"WaitForSingleObject",wait), \
             patch.object(c.time,"perf_counter",lambda:clock[0]),patch.object(c,"editor_activity",lambda p:interrupt), \
             patch.multiple(c.ui,foreground=lambda:len(opened),pid_of=lambda h:81), \
             patch.multiple(c.win,frames=frames,active_frame=lambda h:h==len(opened),
                responsive_document=lambda h,t:True,enabled=lambda h:True,visible=lambda h:True,
                post=post,get_pid=owner,get_menu=lambda h:1,count=lambda m:1 if m==1 else len(names),
                submenu=lambda m,i:2 if m==1 else 0,flags=lambda *a:0,command=lambda m,i:10+i,
                caption=lambda m,i:"Modules" if m==1 else labels.get(names[i],names[i])):
            run.observe(81,0,Mock(),"test.sc2map",first)
        return run,opened

    def test_all(self):
        runs=[]
        for i,first in enumerate(c.FIRST):
            run,opened=self.simulate(first,i%2)
            self.assertEqual(opened,[first]+[n for n in c.WINDOWS if n!=first])
            self.assertEqual(run.values["status"],"complete")
            self.assertEqual(run.values["Cutscenes"],50)
            runs.append(run)
        text=c.render(runs)
        self.assertNotIn("нет сопоставимой",text)
        self.assertIn("Data | 50.0 | 50.0 | 1.00 | 2",text)
        self.assertIn("Text | 50.0 | 50.0 | 1.00 | 1",text)
        runs[3].values["Data"]=100
        self.assertIn("Data | 75.0 | 50.0 | 1.50 | 2",c.render(runs))

    def test_gap(self):
        a,_=self.simulate("Text")
        b,opened=self.simulate("Text",missing="UI")
        self.assertIn("Cutscenes",opened)
        self.assertEqual(b.values["UI"],"unavailable")
        self.assertIn("Cutscenes | нет сопоставимой",c.render([a,b]))

    def test_stop(self):
        run,opened=self.simulate("Text",interrupt=True)
        self.assertEqual(opened,["Text"])
        self.assertEqual(run.values["status"],"interrupted")

    def test_rollback(self):
        env={"SC2_V131_EARLY":"0"}
        control_defaults(env)
        self.assertEqual(env["SC2_V11_TREE_SHAPE"],"6")

    def test_population_mismatch(self):
        a,_=self.simulate("Text")
        b,_=self.simulate("Text")
        b.counts["Triggers"]=(13,((18,1234),))
        self.assertIn("Triggers | нет сопоставимой",c.render([a,b]))

    def test_count_check(self):
        def read(h,msg,wp,lp,flags,ms,out):
            ctypes.cast(out,ctypes.POINTER(ctypes.c_size_t))[0]=4263
            return 1
        with patch.multiple(c.ui,children=lambda f:[42],control_id=lambda h:18,
                            cls=lambda h:"SysTreeView32"),patch.object(c.win,"send_timeout",read):
            self.assertEqual(c.sample(5,"Triggers"),(1,((18,4263),)))
            self.assertIsNone(c.sample(5,"Data"))
            self.assertIsNone(c.sample(5,"Cutscenes"))

    def test_wait_for_nonempty_primary(self):
        for name,control,kind in (("Data",1025,"SysListView32"),("UI",18,"SysTreeView32"),("Triggers",18,"SysTreeView32")):
            with patch.multiple(c.ui,children=lambda f:[control],control_id=lambda h:h,
                                cls=lambda h:kind),patch.object(c.win,"send_timeout",return_value=1):
                self.assertIsNone(c.sample(5,name))

    def test_data_signature_excludes_wrong_rows(self):
        with patch.object(c,"DATA_ACTIONS",("Actors",)):
            a,b=c.Series("a",Mock()),c.Series("b",Mock())
            for run in (a,b):
                run.values["Actors"]=1500
                run.counts["Actors"]=(6720,"rows")
            self.assertIn("Actors | 1500",c.render([a,b]))
            b.counts["Actors"]=(6720,"other")
            self.assertIn("Actors | нет сопоставимой",c.render([a,b]))

    def test_only_cutscenes(self):
        with patch.object(c,"WINDOWS",("Text","Cutscenes")), patch.object(c,"FIRST",("Text",)*4):
            runs=[]
            for n in range(4):
                result,opened=self.simulate("Text",russian=bool(n%2))
                self.assertEqual(opened,["Text","Cutscenes"])
                runs.append(result)
            report=c.render(runs)
            self.assertIn("Cutscenes | 50.0 | 50.0 | 1.00 | 2",report)
            self.assertNotIn("Start Triggers",report)

    def test_empty_tree_is_pending(self):
        with patch.multiple(c.ui,children=lambda f:[25,26],control_id=lambda h:h,
                            cls=lambda h:"SysTreeView32" if h==25 else "SysListView32"),patch.object(c.win,"send_timeout",return_value=1):
            self.assertIsNone(c.sample(5,"Cutscenes"))

    def test_require_two_native_counts(self):
        marks=["1,asset-tree,25,0","2,scene-count,12182,30","3,scene-count,12182,30"]
        self.assertEqual(c.scene_proof(marks,12182),30)
        for incomplete in (marks[1:],marks[:2],marks+["4,scene-failure,10,0"],marks+["bad"]):
            self.assertIsNone(c.scene_proof(incomplete,12182))
        self.assertIsNone(c.scene_proof(marks,100))
        a,_=self.simulate("Text")
        b,_=self.simulate("Text")
        b.scene_verified=False
        self.assertIn("Cutscenes | нет сопоставимой",c.render([a,b]))
        self.assertIn("Triggers | 50.0",c.render([a,b]))
