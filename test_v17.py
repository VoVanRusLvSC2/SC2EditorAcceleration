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

    def test_partial_data_never_scores(self):
        a,b=example()
        a["actions"]=b["actions"]=True
        with self.assertRaises(ValueError):bench.validate(a,b)

    def test_p95(self):
        self.assertEqual(bench.percentile(list(range(20,0,-1))),19)

    def test_flags(self):
        self.assertFalse(app.PROMOTED)
        for flag in app.FEATURES:
            cfg=app.settings([flag])
            self.assertEqual(cfg["SC2_V17_ASSETS"],str(int(flag=="assets")))
            self.assertEqual(cfg["SC2_V17_JUMP"],str(int(flag=="jump")))
            self.assertEqual(cfg["SC2_V16_LINKS"],str(int(flag=="links")))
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
