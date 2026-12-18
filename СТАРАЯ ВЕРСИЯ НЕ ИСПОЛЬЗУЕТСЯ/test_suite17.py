import unittest
from unittest.mock import patch
import foreground17 as fg

import bench17
import suite17
from foreground17 import activation
from test_v17 import example


class Suite(unittest.TestCase):
    def test_map_median_and_regressions(self):
        pairs={(s,m):[[(6.,30.),(t,30.)]]*20 for s in suite17.SCENARIOS
               for m,t in zip(suite17.MAPS,(1.,3.,5.))}
        r=suite17.score(pairs)
        self.assertEqual(list(r["medians"].values()),[2.]*5)
        self.assertFalse(r["failed"] or r["missing"])
        pairs["UI",suite17.MAPS[1]]=[[(6.,30.),(3.1,30.)]]*20
        pairs["Data",suite17.MAPS[2]]=[[(6.,30.),(6.31,30.)]]*20
        pairs["Models",suite17.MAPS[2]]=[[(6.,30.),(2.,31.51)]]*20
        pairs["Triggers",suite17.MAPS[0]]=pairs["Triggers",suite17.MAPS[0]][:19]
        r=suite17.score(pairs)
        self.assertEqual(r["missing"],[("Triggers",suite17.MAPS[0],19)])
        self.assertIn(["UI","<2x"],r["failed"])
        self.assertIn(["Data",suite17.MAPS[2],"regression"],r["failed"])
        self.assertIn(["Models",suite17.MAPS[2],"regression"],r["failed"])

    def test_trial(self):
        a,b=example()
        for pid,r in enumerate((a,b),1):
            r.update(scenario="Data",desktop="primary",activated=True,endToEnd=3.,orderedContent={"1025":[1,"a"]},
                     cache="empty V17 / OS unmanaged")
            for s in r["samples"]:s["process"].update(pid=pid,created=123)
            r["samples"][-1].update(check="priority-action",xml_before=False,
                                    presentation=dict(focused=True,visible=True))
        def pair(seen):
            return suite17.check_pair(b,a,bench17.validate,seen,"fixture","Data","candidate",b["variant"],True)
        seen=set()
        self.assertEqual(pair(seen),[(1.,3.),(1.,3.)])
        with self.assertRaisesRegex(ValueError,"reused"):pair(seen)
        b["samples"][-1]["xml_before"]=True
        with self.assertRaisesRegex(ValueError,"starting view"):pair(set())
        b["samples"][-1]["xml_before"]=False
        b["orderedContent"]["1025"][1]="changed"
        with self.assertRaisesRegex(ValueError,"full content"):pair(set())
        b["orderedContent"]["1025"][1]="a"
        b["endToEnd"]=1
        with self.assertRaisesRegex(ValueError,"elapsed"):pair(set())
        b["endToEnd"]=4
        b["activated"]=False
        with self.assertRaisesRegex(ValueError,"primary"):pair(set())

    def test_tree_digest(self):
        class Tree:
            branches={0:[10,20],10:[30,40]}
            def children(self,parent=0):return iter(self.branches.get(parent,()))
            def label(self,item):return "same" if item in (20,40) else str(item)
        tree=Tree()
        with patch.object(fg.ui,"NativeTree",return_value=tree), \
             patch.object(fg.ui,"children",return_value=[11]), \
             patch.object(fg.ui,"cls",return_value="SysTreeView32"), \
             patch.object(fg.ui,"control_id",return_value=18), \
             patch.object(fg.ui,"pid_of",return_value=99), \
             patch.object(fg.ui,"tree_message",return_value=4), \
             patch.object(fg.gui,"GetForegroundWindow",return_value=5):
            def read():return fg.content_digest(5,"UI",lambda:None)
            before=read()
            tree.branches={0:[10,20],10:[30],20:[40]}
            self.assertNotEqual(before,read())
            tree.branches={0:[10],10:[10]}
            with self.assertRaisesRegex(ValueError,"duplicate"):read()
            tree.branches={0:[10,20]}
            with self.assertRaisesRegex(ValueError,"length"):read()

    def test_timing(self):
        import json,tempfile
        from audit_grid17 import inspect
        from pathlib import Path
        with tempfile.TemporaryDirectory() as d:
            root=Path(d)
            (root/"run.json").write_text(json.dumps(dict(scenario="Actors",library="test",
                complete=True,valid=True,instrumented=True)),encoding="utf8")
            events=root/"events.csv"
            events.write_text("0,grid17-confirm-us,10,12\n1,grid17-repeat-us,10,18\n")
            self.assertEqual(inspect(root)["difference_us"],6)
            events.write_text("0,grid17-confirm-us,11,12\n1,grid17-repeat-us,10,18\n")
            with self.assertRaisesRegex(ValueError,"unmatched"):inspect(root)
            lines=("0,grid17-confirm-us,10,12\n1,grid17-repeat-us,10,18\n"
                   "2,grid17-observed,1,7\n3,grid17-equal-primary-us,4,43\n4,grid17-notices,4,4\n")
            events.write_text(lines)
            self.assertEqual(inspect(root)["primary_repeats"],4)
            events.write_text(lines.replace("notices,4,4","notices,4,3"))
            with self.assertRaisesRegex(ValueError,"notifications"):inspect(root)

    def test_interleaved(self):
        import json,tempfile
        from audit_grid17 import inspect
        from pathlib import Path
        with tempfile.TemporaryDirectory() as d:
            root=Path(d)
            (root/"run.json").write_text(json.dumps(dict(scenario="Models",library="test",
                complete=True,valid=True,instrumented=True)),encoding="utf8")
            events=root/"events.csv"
            rows=("0,grid17-confirm-us,10,12\n1,grid17-repeat-us,10,18\n"
                  "2,grid17-observed,1,0\n3,grid17-equal-primary-us,66,100\n4,grid17-notices,66,66\n"
                  "5,grid17-primary-us,132,180\n6,grid17-primary-trial,1,65\n7,grid17-shape,0,65\n"
                  "8,grid17-nested,4289,0\n9,grid17-nested-us,65,21\n10,grid17-control-us,1,42\n"
                  "11,grid17-reused-us,1,31\n12,grid17-probe-us,66,5\n")
            events.write_text(rows)
            self.assertEqual(inspect(root)["interleaved"],1)
            for before,after in [("shape,0","shape,1"),("4289,0","4289,1"),("4289","7"),
                                 ("control-us,1","control-us,2"),("probe-us,66","probe-us,65")]:
                events.write_text(rows.replace(before,after))
                with self.assertRaises(ValueError):inspect(root)

    def test_fallback(self):
        self.assertFalse(activation("Triggers","scene-eager,3344,0\ntrigger17-built,3344,3344"))
        self.assertTrue(activation("UI","layout17-built,21896,355"))
        self.assertFalse(activation("Data","grid16-attached,1025,1\nvisible17-mismatch,1,0"))
