"""Offline checks for primary desktop timings. No game/editor processes are started."""

import json
import unittest
from datetime import datetime, timezone
from pathlib import Path
from unittest.mock import patch

from compare_primary_v10 import MODULES, ROUTE, compare


def synthetic(variant):
    steps = []
    t = 0
    seconds = 0.125 if variant == "V10" else 0.25
    for name in ROUTE:
        t += seconds
        steps.append(dict(module=name, at=t, seconds=seconds, confirmedAt=t + 0.25, caption=0.1))
        t += 0.5
    return dict(
        variant=variant,
        desktop="Default",
        desktopVerified=True,
        launcherSHA="launcher",
        catalogSHA="catalog",
        helperSHA="helper",
        identityVerified=True,
        expectedDLLs=True,
        normalExit=True,
        clean=True,
        originalsOK=True,
        copyOK=True,
        duration=t + 1,
        busy=[],
        steps=steps,
        catalog={},
        overlap=[],
        map="Map",
        editor="version",
        mapSHA="map",
        editorSHA="editor",
        harnessSHA="bench",
        endUnix=100,
        startUTC=datetime.fromtimestamp(700, timezone.utc).isoformat(),
        evidence={m: dict(launchVerified=True, observerVerified=variant == "V10") for m in MODULES},
    )


class PrimaryPair(unittest.TestCase):
    def setUp(self):
        self.a = synthetic("stock")
        self.b = synthetic("V10")

    def test_only_confirmed_responses_from_published_attempt(self):
        path = Path(__file__).parent / "evidence-v10" / "primary"
        a, b = [
            json.loads((path / (name + ".json")).read_text("utf8"))
            for name in ("stock", "interrupted")
        ]
        with self.assertRaises(ValueError):
            compare(a, b)
        diag = compare(a, b, partial=True)
        self.assertTrue(diag["partial"])
        self.assertEqual(len(diag["rows"]), 3)
        self.assertAlmostEqual(diag["rows"][2]["delta_ms"], 1198.8961, places=3)
        with self.assertRaises(ValueError):
            compare(a, b, partial=True, desktops=True)
        b["steps"][1]["confirmedAt"] = b["duration"] + 1
        with self.assertRaises(ValueError):
            compare(a, b, partial=True)

    def test_hidden_requires_same_v10(self):
        hidden = dict(self.b, desktop="Private")
        rows = compare(self.b, hidden, desktops=True)["rows"]
        self.assertEqual(len(rows), 9)
        self.assertTrue(all(x["delta_ms"] == 0 for x in rows))
        with self.assertRaises(ValueError):
            compare(self.a, hidden, desktops=True)
        for key in ("launcherSHA", "catalogSHA", "helperSHA", "desktop"):
            with self.subTest(key=key), self.assertRaises(ValueError):
                compare(self.b, dict(hidden, **{key: "other"}), desktops=True)
        with self.assertRaises(ValueError):
            compare(self.b, dict(hidden, desktopVerified=False), desktops=True)

    def test_return_samples_within_process(self):
        rows = compare(self.a, self.b)["rows"]
        self.assertEqual([x["n"] for x in rows], [1] * 5 + [6, 5, 5, 5])
        self.assertEqual(rows[4]["delta_ms"], -500)
        self.assertEqual(rows[4]["saved_pct"], 50)

    def test_flags_concurrent_game(self):
        self.a["overlap"].append(dict(at=0.8, work=["game"]))
        self.assertTrue(compare(self.a, self.b)["overlap"])

    def test_never_average_incomplete_switches(self):
        self.a["steps"] = self.a["steps"][:4]
        self.a["switchIncomplete"] = "Text"
        self.assertEqual(len(compare(self.a, self.b)["rows"]), 5)

    def test_wrong_inputs(self):
        for key in ("map", "mapSHA", "editor", "editorSHA", "harnessSHA", "desktop"):
            with self.subTest(key=key), self.assertRaises(ValueError):
                compare(self.a, dict(self.b, **{key: "other"}))

    def test_unverified_run(self):
        for key in (
            "identityVerified",
            "expectedDLLs",
            "normalExit",
            "clean",
            "originalsOK",
            "copyOK",
        ):
            with self.subTest(key=key), self.assertRaises(ValueError):
                compare(self.a, dict(self.b, **{key: False}))

    def test_timing(self):
        with self.assertRaises(ValueError):
            compare(dict(self.a, endUnix=101), self.b)
        with self.assertRaises(ValueError):
            compare(dict(self.a, duration=181), self.b)
        self.b["steps"][1]["at"] = 0.1
        with self.assertRaises(ValueError):
            compare(self.a, self.b)

    def test_extension(self):
        self.b["evidence"]["Text"]["observerVerified"] = False
        with self.assertRaises(ValueError):
            compare(self.a, self.b)

    def test_window_destroyed_after_enumeration(self):
        import bench_primary_v10 as b

        err = b.gui.error(1400, "GetClassName", "Invalid window handle.")
        with (
            patch.object(b.gui, "GetClassName", side_effect=err),
            patch.object(b.gui, "IsWindow", return_value=False),
        ):
            self.assertIsNone(b.verified_window_class(1, 2))
        with (
            patch.object(b.gui, "GetClassName", side_effect=err),
            patch.object(b.gui, "IsWindow", return_value=True),
        ):
            with self.assertRaises(b.gui.error):
                b.verified_window_class(1, 2)

    def test_other_window_errors_are_not_ignored(self):
        import bench_primary_v10 as b

        with patch.object(
            b.gui, "GetClassName", side_effect=b.gui.error(5, "GetClassName", "Access denied")
        ):
            with self.assertRaises(b.gui.error):
                b.verified_window_class(1, 2)

    def test_recycled_window_from_foreign_pid(self):
        import bench_primary_v10 as b

        def new_owner(h, out):
            out._obj.value = 999
            return 100

        with (
            patch.object(b.gui, "GetClassName", return_value="test"),
            patch.object(b.win, "get_pid", side_effect=new_owner),
        ):
            self.assertIsNone(b.verified_window_class(7, 1))
            self.assertEqual(b.verified_window_class(7, 999), "test")

    def test_messages_cannot_steal_result(self):
        import bench_primary_v10 as bench

        frames = [
            (1, "Messages - StarCraft II Editor"),
            (2, "UI - [K:/.../test.SC2Map] - StarCraft II Editor"),
            (3, "Data - [K:/.../test.SC2Map] - StarCraft II Editor"),
        ]
        with (
            patch.object(bench.win, "get_menu", return_value=1),
            patch.object(bench.gui, "IsIconic", return_value=False),
        ):
            self.assertEqual(bench.target_window(frames, "test.sc2map", "UI"), frames[1])
            self.assertIsNone(bench.target_window(frames, "test.sc2map", "Data"))
            self.assertIsNone(bench.target_window(frames, "other.sc2map", "UI"))

    def test_monitor_ignores_external_focus(self):
        import bench_primary_v10 as b

        with (
            patch.object(b.win, "send_timeout", return_value=1),
            patch.object(b.gui, "GetWindowText", return_value="Text"),
            patch.object(b.gui, "IsWindowVisible", return_value=True),
            patch.object(b.gui, "IsIconic", return_value=False),
        ):
            self.assertTrue(b.responsive(2, "Text"))
            self.assertFalse(b.responsive(2, "UI"))


if __name__ == "__main__":
    unittest.main()
