import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import acceleration018 as app
import bench018 as b
from snapshot018 import Cache, key, parse


class Experiments(unittest.TestCase):
    def test_features(self):
        for mode in ("Original", "Auto"):
            self.assertEqual(app.select(mode), ((), 0))
        self.assertEqual(app.select("Performance")[1], 8)
        self.assertEqual(app.select("Maximum")[1], 12)
        with patch.dict(app.os.environ, {"SC2_V18_STABLE_HOST": "0"}):
            with self.assertRaises(RuntimeError):
                app.settings(*app.select("Maximum"))
            with patch.object(b.subprocess, "run") as run:
                with self.assertRaises(RuntimeError):
                    b.launch(Path("missing"), [], {})
                with self.assertRaises(RuntimeError):
                    b.replay(Path("missing"), [1, 12], 1)
                run.assert_not_called()
        flags = app.settings(*app.select("Performance"))
        self.assertEqual(flags["SC2_V17_WORKERS"], "8")
        self.assertEqual(flags["SC2_V18_SNAPSHOT"], "1")
        self.assertEqual(flags["SC2_V18_METRICS"], "0")
        for features in (["captions"], ["data-snapshot"], ["unknown"], ["grid", "grid"]):
            with self.assertRaises(ValueError):
                app.settings(features, 2)

    def test_asset_grouping_requires_scheduled_paths(self):
        with self.assertRaises(ValueError):
            app.settings(["scene", "asset-groups"], 2)
        for features in (["assets"], app.select("Performance")[0]):
            self.assertEqual(app.settings(features, 2)["SC2_V18_ASSET_GROUPS"], "0")
        flags = app.settings(["assets","asset-groups","scene-reuse"], 2)
        self.assertEqual((flags["SC2_V18_ASSET_GROUPS"],flags["SC2_V17_ASSETS"]),("1","1"))

    def test_pages_only_for_explicit_module_and_action(self):
        self.assertEqual(app.settings(*app.select("Performance"))["SC2_V18_TREE_PAGES"], "0")
        with self.assertRaises(ValueError):
            app.settings(["tree-pages"], 2)
        for scenario, module in (("UI", "layout"), ("Triggers", "trigger")):
            features = [module+"-tree", "tree-pages"]
            self.assertEqual(app.settings(features, 2)["SC2_V18_TREE_PAGES"], "1")
            log = f"10,{module}17-built,5,1\n11,{module}18-read,1,1\n"
            self.assertFalse(b.activated(scenario, log, features))
            log += f"12,{module}18-pages,3,0\n"
            self.assertFalse(b.activated(scenario, log, features, (10,11)))
            self.assertTrue(b.activated(scenario, log, features, (10,12)))
            self.assertFalse(b.activated(scenario, log+"12,pages18-fallback,1,0", features))

    def test_virtual_parameters(self):
        with self.assertRaises(ValueError):
            app.settings(["tree-params"], 2)
        flags=app.settings(*app.select("Performance"))
        self.assertEqual(flags["SC2_V18_TREE_PARAMS"],"0")
        features=["layout-tree","tree-params"]
        self.assertEqual(app.settings(features,2)["SC2_V18_TREE_PARAMS"],"1")
        log="10,layout17-built,5,1\n11,layout18-read,1,1\n"
        self.assertFalse(b.activated("UI",log,features))
        self.assertTrue(b.activated("UI",log+"11,layout18-param,0,1",features))

    def test_load_and_p95(self):
        # One outlier in 20 doesn't move the nearest-rank p95.
        self.assertFalse(b.distribution([(3, 1)]*19 + [(3, 7)])["slower"])
        self.assertTrue(b.distribution([(3, 1)]*18 + [(3, 3.01)]*2)["slower"])
        self.assertTrue(b.distribution([(3, 3.01)]*19 + [(4, 3)])["slower"])
        with self.assertRaises(ValueError):
            b.distribution([(3, float("nan"))])

    def test_map_window_and_workflow(self):
        groups = {}
        for name in b.suite17.SCENARIOS:
            for fixture, t in zip(b.suite17.MAPS, [1, 2, 4]):
                groups[fixture, name] = [{name:(4, t), "Text":(19, 19), "workflow":(23, 19+t)}
                                         for _ in range(20)]
        result = b.score(groups)
        self.assertFalse(result["failed"] or result["missing"])
        self.assertEqual(result["ratios"], dict.fromkeys(b.suite17.SCENARIOS, 2))
        m = b.suite17.MAPS[2]
        for pair in groups[m,"UI"][:2]:
            pair["UI"] = (4, 4.001)
        for pair in groups[m,"Actors"]:
            pair["workflow"] = (23, 23.001)
        groups[m,"Models"].pop()
        result = b.score(groups)
        self.assertIn([m, "UI", "UI"], result["failed"])
        self.assertIn([m, "Actors", "workflow"], result["failed"])
        self.assertIn([m, "Models", 19], result["missing"])

    def test_reject_inactive(self):
        log = "1,layout17-built,1000,20\n2,layout18-read,100,2\n"
        self.assertTrue(b.activated("UI", log, ()))
        self.assertFalse(b.activated("UI", log, ("captions",)))
        self.assertTrue(b.activated("UI", log+"3,layout18-captions,1,1\n", ("captions",)))
        self.assertFalse(b.activated("UI", log+"3,phase18-wall-ms,1,20\n", ()))

    def test_data_cannot_supply_actor_hits(self):
        log = "8,grid16-attached,1025,1\n10,data18-font,500,700\n11,visible17-hits,40,0\n"
        self.assertTrue(b.activated("Data", log, (), [8, 12]))
        self.assertFalse(b.activated("Actors", log, (), [20, 40]))
        self.assertTrue(b.activated("Models", log+"21,visible17-hits,1,1\n", (), [20,40]))
        self.assertFalse(b.activated("Models", log+"60,visible17-hits,2,2\n", (), [20,40]))

    def test_secondary_p95(self):
        maps = {m:{name:[(2, 1)]*20 for name in b.OTHER} for m in b.suite17.MAPS}
        self.assertTrue(b.extra_windows(maps))
        maps[b.suite17.MAPS[1]]["Browse"][-2:] = [(2, 2.01)]*2
        self.assertFalse(b.extra_windows(maps))
        self.assertFalse(b.extra_windows({}))

    def test_no_proof_no_release(self):
        with tempfile.TemporaryDirectory() as d, patch.object(b.bench17, "digest", return_value="x"):
            f = Path(d)
            (f/"suite.json").write_text(json.dumps(dict(build="x", workers=2, pairs=20, primary=True,
                                                        variant=b.VARIANT)))
            self.assertEqual(b.gate(f), 1)
            report = json.loads((f/"gate.json").read_text())
            self.assertEqual(report["status"], "Preview")
            self.assertEqual(len(report["missing"]), 15)
            self.assertFalse(report["automatic"])


class Snapshots(unittest.TestCase):
    def test_isolation(self):
        args = ["input", "enUS", ["a","b"], {"sort":"id"}, "98745"]
        initial = key(*args)
        for i, change in enumerate(("modified", "ruRU", ["b","a"], {"sort":"label"}, "97563")):
            other = args.copy()
            other[i] = change
            self.assertNotEqual(initial, key(*other))

    def test_disk(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d)/"cache.db"
            c = Cache(path, ram=3, disk=6)
            c.put("a", b"one")
            c.put("b", b"two")
            self.assertEqual(list(c.memory), ["b"])
            self.assertEqual(c.get("a"), b"one")
            c.put("c", b"ccc")
            self.assertIsNone(c.get("b"))
            c.put("tmp", b"tmp", persistent=False)
            with c.db:
                c.db.execute("UPDATE derived SET v=? WHERE k='a'", (b"bad",))
            c.close()
            c = Cache(path)
            self.assertIsNone(c.get("a"))
            self.assertIsNone(c.get("tmp"))
            self.assertEqual(c.get("c"), b"ccc")
            c.close()

    def test_local_references(self):
        files = [("Triggers", b'<TriggerData><Element Type="Trigger" Id="A"><Item Type="Trigger" Id="B"/>'
                  b'<Item Library="Ntve" Type="Trigger" Id="B"/></Element>'
                  b'<Element Type="Trigger" Id="B"/></TriggerData>'),
                 ("enUS.SC2Data\\LocalizedData\\TriggerStrings.txt", b"Trigger/Name/A=Localized"),
                 ("ActorData.xml", b'<Catalog><CActor id="a"/><CActor id="b" parent="a"/></Catalog>'),
                 ("ui.SC2Layout", b'<Desc name="a"><Frame name="b" template="a"/></Desc>')]
        result = parse(files, "enUS")
        self.assertFalse(result["complete"])
        self.assertEqual(result["rows"][0][2:], ["Localized","",1])
        self.assertEqual(result["rows"][3][3], 2)
        self.assertEqual(result["rows"][5][3], 4)
        self.assertEqual(result["unresolved"], 2)
        self.assertEqual(parse(files, "ruRU")["rows"][0][2], "A")
