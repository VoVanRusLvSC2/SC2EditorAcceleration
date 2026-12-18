"""Replay startup evidence without creating a process, a hook or a window."""
from pathlib import Path
import unittest
from unittest.mock import patch
from launch_evidence import classify
import bench_visible as visible

def trace(event,hwnd=12,pid=25,tid=77,n=1):
    return f"6000 {hwnd:016X} 18 {event} {n} 0 pid={pid} tid={tid}"

class StartupEvidence(unittest.TestCase):
    def setUp(self):
        self.events=[dict(event="editor-identity",sha256="known",qpc=5.1),
                     dict(event="compatibility",reason="compatible",qpc=5.2),
                     dict(event="editor-created",pid=25,tid=77,qpc=5.3),
                     dict(event="hook-registered",attempt=1,code=0,qpc=5.4)]
        self.lines=[trace("extension-ready",0),trace("attached-ui"),trace("module-deferred")]
    def check(self,mod="UI",variant="V10",digest="known"):
        result=classify(variant,mod,25,self.events,self.lines,5.,15.,digest,"known")
        self.assertFalse(result["pairsEligible"])
        return result
    def test_complete(self):
        for v in ("V9","V10"):
            info=self.check(variant=v)
            self.assertTrue(info["targetWork"])
            self.assertFalse(info["diagnosticOnly"])
            self.assertEqual(info["phaseSeconds"]["editor-created"],.3)
    def test_eager_lookup_needs_correct_control(self):
        for mod,attach in (("UI","attached-ui"),("Triggers","attached-triggers")):
            self.lines[1:]=[trace(attach),trace("path-hit")]
            self.assertTrue(self.check(mod)["targetWork"])
            self.lines[1:]=[trace(attach),trace("tree-end"),trace("path-hit")]
            self.assertFalse(self.check(mod)["targetWork"])
            self.lines[1:]=[trace(attach),trace("path-hit",hwnd=13)]
            self.assertFalse(self.check(mod)["targetWork"])

    def test_no_dll_work_in_text(self):
        info=self.check("Text")
        self.assertTrue(info["observerVerified"])
        self.assertTrue(info["diagnosticOnly"])
    def test_wrong_window_and_content(self):
        for other in (trace("module-deferred",99),trace("module-deferred",n=0),
                      trace("module-deferred",pid=251),trace("module-deferred",tid=78),
                      "bad",trace("width-hits"),trace("module-deferred-x")):
            self.lines[-1]=other
            self.assertTrue(self.check()["diagnosticOnly"])
    def test_registration_is_not_work(self):
        self.lines=[]
        self.assertFalse(self.check()["observerVerified"])
    def test_data_and_triggers(self):
        for mod,attach,work in (("Data","attached-widths","width-hits"),
                                ("Triggers","attached-triggers","branch")):
            self.lines[1:]=[trace(attach),trace(work)]
            self.assertTrue(self.check(mod)["targetWork"])
            self.lines.reverse()
            self.assertFalse(self.check(mod)["targetWork"])
            self.lines.reverse()
    def test_creation_and_identity(self):
        self.assertFalse(self.check(digest="wrong")["launchVerified"])
        self.events.append(dict(self.events[2]))
        self.assertFalse(self.check()["launchVerified"])
        self.events.pop()
        self.events[2]["pid"]=22
        self.assertFalse(self.check()["launchVerified"])
    def test_retry(self):
        self.events[-1]["attempt"]=2
        self.assertFalse(self.check()["observerVerified"])
        self.events.insert(3,dict(event="catalog-wait",code=87,qpc=5.35))
        self.assertTrue(self.check()["observerVerified"])
        self.events[3]["code"]=5
        self.assertFalse(self.check()["observerVerified"])
    def test_controls(self):
        self.lines=[]
        self.events=[]
        self.assertTrue(self.check(variant="stock")["launchVerified"])
        self.events=[dict(event="compatibility",reason="disabled",qpc=5.2),
                     dict(event="editor-created",pid=25,hook=False,qpc=5.3)]
        self.assertTrue(self.check(variant="V9-off")["launchVerified"])
        self.lines=[trace("attached-ui")]
        self.assertFalse(self.check(variant="V10-off")["launchVerified"])
    def test_applied_rows(self):
        for n in (0,10):
            self.events.append(dict(event="rows-applied",count=n,qpc=6+n/10))
        self.assertEqual(self.check()["phaseSeconds"]["rows-applied"],2)
    def test_config(self):
        with patch.object(visible,"command",return_value=["stock"]), \
             patch.dict(visible.os.environ,SC2_CATALOG_LOG="stale",SC2_ACCEL_CATALOG="1"):
            for name in ("stock","V9","V9-off","V10","V10-off"):
                cmd,env=visible.configuration(name,Path("."),Path("copy.SC2Map"),"Text",Path(".work"))
                if name=="stock":
                    self.assertEqual(cmd,["stock"])
                    self.assertNotIn("SC2_CATALOG_LOG",env)
                else:
                    self.assertEqual(env["SC2_ACCEL_CATALOG"],"0" if name.endswith("-off") else "1")
                    self.assertIn("Text",cmd)

if __name__=="__main__":
    unittest.main()
