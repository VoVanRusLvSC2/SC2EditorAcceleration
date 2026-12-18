import copy
import sys
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import acceleration17 as app
import bench17 as bench


def example():
    a=dict(variant="original",editor=bench.SUPPORTED,desktop="isolated-vulkan",digest="fixture",actions=False,
           modules=["Data"],cache="lab",valid=True,complete=True,load=[10,20,20],
           samples=[dict(name=n,seconds=1.,evidence=[1,"hash"],check="ready",process={"pid":1})
                    for n in ("Text","Data")])
    b=copy.deepcopy(a)
    b.update(variant="v17+grid",library="candidate")
    return a,b


class Guard(unittest.TestCase):
    def test_strict_comparison(self):
        a,b=example()
        bench.validate(a,b)
        for key,value in (("editor","other"),("digest","other"),("modules",[]),("complete",False),
                          ("cache","other"),("library",None),("valid",False),("load",[5,26,4]),
                          ("desktop","primary"),("samples",[]),("actions",True)):
            with self.subTest(key=key),self.assertRaises(ValueError):
                bench.validate(a,dict(b,**{key:value}))
        for key,value in (("evidence",[2,"wrong"]),("seconds",float("nan")),("process",None)):
            c=copy.deepcopy(b)
            c["samples"][-1][key]=value
            with self.assertRaises(ValueError):bench.validate(a,c)

    def test_archive_requires_attachment(self):
        a,b=example()
        b["variant"]="v17+archive"
        with self.assertRaises(ValueError):bench.validate(a,b)
        b["archive_verified"]=True
        bench.validate(a,b)
        b["instrumented"]=True
        with self.assertRaises(ValueError):bench.validate(a,b)

    def test_pass_through_launch(self):
        for mode in ("Original","Auto"):
            with patch.object(sys,"argv",["launcher","--mode",mode]), \
                 patch.object(app.subprocess,"Popen") as run, \
                 patch.object(app.catalog_launch,"start_editor") as registered:
                with tempfile.TemporaryDirectory() as tmp:
                    doc=Path(tmp)/"test map.SC2Map"
                    doc.touch()
                    sys.argv.extend([str(doc),"--module","Data"])
                    app.main()
                    command=app.command(doc,"Data")
                    run.assert_called_once_with(command,cwd=Path(command[0]).parent)
                    registered.assert_not_called()

    def test_map_only_launch(self):
        with tempfile.TemporaryDirectory() as tmp:
            doc=Path(tmp)/"test map.SC2Map"
            doc.touch()
            args=["launcher",str(doc),"--module","Cutscenes","--mode","Experimental","--enable","map-open"]
            cmd=app.command(doc,"Cutscenes")
            with patch.object(sys,"argv",args),patch("opening_io.prepare") as prepare, \
                 patch.object(app.subprocess,"Popen") as run,patch.object(app,"OpeningIdentity") as identity, \
                 patch.object(app.catalog_launch,"start_editor") as registered:
                run.return_value.wait.side_effect=app.subprocess.TimeoutExpired(cmd,2)
                app.main()
                run.assert_called_once_with(cmd,cwd=Path(cmd[0]).parent)
                prepare.assert_called_once_with(doc,app.catalog_launch.record)
                prepare.return_value.set.assert_called_once()
                registered.assert_not_called()
                identity.assert_not_called()

    def test_personal_report(self):
        import json
        import primary17
        from session13 import Observations
        with tempfile.TemporaryDirectory() as tmp:
            home=Path(tmp)
            self.assertIn("Включите запись",primary17.render(home).read_text(encoding="utf8"))
            events=[]
            def log(tag,**items):events.append(json.dumps(dict(event=tag,**items)))
            log("launch17",mode="Experimental",features=["archive","<script>"])
            state=Observations(1,log,app.window_label)
            with patch("session13.time.perf_counter",return_value=3):
                for title in ("not a module","Console - StarCraft II Editor","Archive Browser"):
                    state.visit(1,title,2,lambda h,t:True)
            path=home/"primary"/"20261218-154813-98.jsonl"
            path.parent.mkdir()
            path.write_text("\n".join(events)+"\n{",encoding="utf8")
            page=primary17.render(home).read_text(encoding="utf8")
            self.assertIn("Browse",page)
            self.assertIn("Console",page)
            self.assertIn("подключение не подтверждено",page)
            self.assertNotIn("<script>",page)
            self.assertNotIn("not a module",page)

    def test_partial_data_never_scores(self):
        a,b=example()
        a["actions"]=b["actions"]=True
        with self.assertRaises(ValueError):bench.validate(a,b)

    def test_reopening_requires_same_content(self):
        a,b=example()
        for r in (a,b):
            r.update(reopen=True)
            r["samples"].append(dict(r["samples"][-1],name="Reopen Data"))
            r["load"].append(10)
        bench.validate(a,b)
        for r in (a,b):
            r["samples"][-1]["evidence"]=[1,"changed"]
        with self.assertRaisesRegex(ValueError,"changed on reopen"):bench.validate(a,b)
        for r in (a,b):
            r["samples"].pop()
            r["load"].pop()
        with self.assertRaisesRegex(ValueError,"reopen sequence"):bench.validate(a,b)

    def test_no_recounting_processes(self):
        import json
        with tempfile.TemporaryDirectory() as tmp:
            left,right=Path(tmp)/"1",Path(tmp)/"2"
            for pid,(path,r) in enumerate(zip((left,right),example()),1):
                path.mkdir()
                for s in r["samples"]:
                    s["process"].update(pid=pid,created=123)
                (path/"run.json").write_text(json.dumps(r),encoding="utf8")
            with self.assertRaisesRegex(ValueError,"repeated Editor process"):
                bench.compare([left,right,right,left],Path(tmp)/"out")

    def test_browse_required(self):
        a,b=example()
        with self.assertRaisesRegex(ValueError,"missing Browse"):
            bench.validate(a,dict(b,browse_requested=True))

    def test_second_archive(self):
        a,b=example()
        for r in (a,b):
            r["modules"]=["Triggers"]
            r["samples"][-1]["name"]="Triggers"
            r["samples"].append(dict(name="File/Open",command=25,cycles=55,process={"pid":1},
                                     check="active-map",evidence=["f"*64,4263],seconds=2.))
            r["load"].append(1.)
        bench.validate(a,b)
        b["samples"][-1]["evidence"][0]="e"*64
        with self.assertRaisesRegex(ValueError,"evidence"):bench.validate(a,b)
        b["samples"][-1]["command"]=0
        with self.assertRaisesRegex(ValueError,"second document"):bench.validate(a,b)

    def test_measured_activation(self):
        for feature,action,events in (
            ("scene-reuse","Cutscenes","1,scene-topology,12182,0\n2,scene17-final-label,10142,9"),
            ("map-open","File/Open","1,map17-dialog,19,0\n2,map17-confirm,0,5000")):
            run={"variant":"v17+"+feature,"samples":[{"name":action}]}
            bench.activation17(run,events)
            for broken in ("",events.splitlines()[0],events.replace("10142","0").replace("5000","0")):
                with self.assertRaises(ValueError):bench.activation17(run,broken)

    def test_p95(self):
        self.assertEqual(bench.percentile(list(range(20,0,-1))),19)

    def test_flags(self):
        self.assertFalse(app.PROMOTED)
        for flag in app.FEATURES:
            cfg=app.settings([flag])
            self.assertEqual(cfg["SC2_V17_ASSETS"],str(int(flag=="assets")))
            self.assertEqual(cfg["SC2_V17_JUMP"],str(int(flag in ("jump","data-index","data-parallel"))))
            self.assertEqual(cfg["SC2_V16_LINKS"],str(int(flag=="links")))
            self.assertEqual(cfg["SC2_V17_MAP_OPEN"],str(int(flag=="map-open")))
            self.assertEqual(cfg["SC2_SCENE15"],str(int(flag in ("scene","scene-reuse"))))
            self.assertEqual(cfg["SC2_V17_DATA_VISIBLE"],str(int(flag=="data-visible")))
            self.assertEqual(cfg["SC2_V16_CELLS"],str(int(flag=="data-labels")))
            self.assertEqual(cfg["SC2_V16_FIRST_GRID"],str(int(flag in ("grid","data-visible","data-labels"))))
        for bad in (["links","layout-tree"],["trigger-index","trigger-tree"]):
            with self.assertRaises(ValueError):app.settings(bad)
        for invalid in (0,-1,3,16):
            with self.assertRaises(ValueError):app.settings(["assets"],invalid)
        with self.assertRaises(ValueError):app.settings(["bogus"])

    def test_cache(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(app,"HOME",Path(tmp)):
            p=Path(tmp)/"Fixture.SC2Map"
            p.write_bytes(b"one")
            first=app.asset_cache(p,["assets"])
            self.assertNotEqual(first,app.asset_cache(p,["scene","assets"]))
            p.write_bytes(b"two")
            self.assertNotEqual(first,app.asset_cache(p,["assets"]))
            other=first.with_name("assets-other.dat")
            other.touch()
            first.touch()
            app.prune(first.parent,0)
            self.assertFalse(first.exists())
            self.assertTrue(other.is_file() and p.is_file())
