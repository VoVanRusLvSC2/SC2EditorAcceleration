import unittest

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

    def test_fallback(self):
        self.assertFalse(activation("Triggers","scene-eager,3344,0\ntrigger17-built,3344,3344"))
        self.assertTrue(activation("UI","layout17-built,21896,355"))
        self.assertFalse(activation("Data","grid16-attached,1025,1\nvisible17-mismatch,1,0"))
