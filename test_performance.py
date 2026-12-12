from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from bench_playback import summarize
import model_catalog as catalog


class PerformanceChecks(unittest.TestCase):
    def test_opening_cpu_restores_verified_worker_after_error(self):
        import subprocess
        import sys
        import win32process
        from counters import snapshot
        from open_cpu import opening_cpu

        flags = subprocess.CREATE_NO_WINDOW | subprocess.NORMAL_PRIORITY_CLASS
        child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(20)"], creationflags=flags)
        try:
            created = snapshot(child.pid)["created"]
            with self.assertRaisesRegex(RuntimeError, "PID was reused"):
                with opening_cpu(child.pid, created + 1, True, {}):
                    self.fail("A mismatched process must never be boosted")
            data = {}
            with self.assertRaisesRegex(ValueError, "interrupted"):
                with opening_cpu(child.pid, created, True, data):
                    self.assertEqual(win32process.GetPriorityClass(int(child._handle)),
                                     win32process.ABOVE_NORMAL_PRIORITY_CLASS)
                    raise ValueError("interrupted")
            self.assertEqual(data["after"], win32process.NORMAL_PRIORITY_CLASS)
            with opening_cpu(child.pid, created, False, data):
                self.assertEqual(data["during"], win32process.NORMAL_PRIORITY_CLASS)
            self.assertGreaterEqual(data["allowedCPUs"], 1)
        finally:
            child.terminate()
            child.wait(timeout=5)

    def test_tail_and_threshold_count_per_frame(self):
        ticks = [0, 5, 10, 75, 125]
        data = summarize(ticks, 1000)
        self.assertEqual(data["frames"], 5)
        self.assertEqual(data["over50ms"], 1)
        self.assertEqual(data["slowestOnePercentMeanMs"], 65)
        self.assertEqual(data["p99FrameMs"], 65)
        self.assertEqual(data["averageFps"], 32)
        with self.assertRaises(ValueError):
            summarize([9, 9], 1000)

    def test_inspector_reuses_only_verified_current_copy(self):
        import hashlib
        import json
        from toolkit import WarmEditor
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent / ".work/temp") as temp:
            editor = WarmEditor()
            editor.session = Path(temp)
            source = editor.session / "Seed.SC2Map"
            source.write_bytes(b"map")
            editor.key = (source, hashlib.sha256(b"map").digest(), "vulkan")
            editor.receipt = {"pid": 42, "instanceId": "worker"}
            state = {**editor.receipt, "currentDocument": source.name, "documentPath": str(source)}
            receipt = editor.session / "worker.json"
            receipt.write_text(json.dumps(state), "utf8")
            self.assertTrue(editor.current_copy_matches())
            source.write_bytes(b"mod")
            self.assertFalse(editor.current_copy_matches())
            source.write_bytes(b"map")
            receipt.write_text(json.dumps({**state, "currentDocument": "Different.SC2Map"}), "utf8")
            self.assertFalse(editor.current_copy_matches())

    def test_catalog_candidate_checks_the_live_leaf_before_accepting_it(self):
        import ctypes
        from unittest.mock import Mock
        import picker_windows as ui

        tree = Mock()
        tree.tree = 25
        tree.label.return_value = "Marine "
        tree.children.return_value = []
        branch = ("Terran", "Unit", "Marine")
        names = {"marine"}

        def reply(hwnd, message, sender, payload, flags, timeout, result):
            request = ctypes.cast(payload, ctypes.POINTER(ui.CatalogRequest)).contents
            fields = ctypes.string_at(request.data, request.size).decode("utf-16-le").split(chr(0))
            self.assertEqual((hwnd, message, request.tag), (25, 0x004A, 0x5343324D))
            self.assertEqual(fields, ["P", *branch, ""])
            ctypes.cast(result, ctypes.POINTER(ctypes.c_size_t))[0] = 7
            return 1

        with (patch.object(ui, "_catalog_prop", return_value=1),
              patch.object(ui, "send", side_effect=reply) as send,
              patch.object(ui, "native_branch", return_value=branch) as read_path):
            self.assertEqual(ui.catalog_candidate(tree, names, branch), (7, "Marine "))
            read_path.return_value = ("Other", "Marine")
            self.assertIsNone(ui.catalog_candidate(tree, names, branch))
            read_path.return_value = branch
            tree.children.return_value = [12]
            self.assertIsNone(ui.catalog_candidate(tree, names, branch))
            tree.children.return_value = []
            tree.label.return_value = "Marauder"
            self.assertIsNone(ui.catalog_candidate(tree, names, branch))
            send.reset_mock()
            self.assertIsNone(ui.catalog_candidate(tree, {"морпех"}, None))
            self.assertIsNone(ui.catalog_candidate(tree, names, ("X" * 2048,)))
            send.assert_not_called()

    def test_duplicate_model_names_require_a_native_branch(self):
        from contextlib import ExitStack
        import picker_windows as ui

        class Tree:
            def __init__(self, tree):
                self.tree = tree

            def label(self, item):
                return labels[item]

            def children(self, item=0):
                return iter(nodes[self.tree].get(item, []))

        nodes = {25: {0: [1, 4], 1: [2], 2: [3], 4: [5]}, 44: {0: []}}
        labels = {1: "Terran", 2: "Unit", 3: "Marine ", 4: "Other", 5: "Marine", 6: "Marine "}
        parents = {1: 0, 2: 1, 3: 2, 4: 0, 5: 4}
        selected = {}

        def message(handle, msg, flag=0, item=0):
            if msg == 0x1105:
                return sum(map(len, nodes[handle].values()))
            if msg == 0x110A and flag == 3:
                return parents[item]
            if msg == 0x110A and flag == 9:
                return selected.get(handle, 0)
            if msg == 0x110B:
                selected[handle] = item
                return 1
            raise AssertionError((handle, msg, flag, item))

        def add(*_):
            nodes[44][0].append(6)
            return True

        mocks = {
            "NativeTree": Tree, "tree_message": message,
            "caption": lambda h: "Add" if h == 38 else "Cutscenes - [Test.SC2Map]",
            "pid_of": lambda _: 10, "linked_to": lambda *args: True,
            "children": lambda _: [25, 38, 44], "visible": lambda _: True,
            "enabled": lambda _: True, "control_id": lambda h: h,
            "cls": lambda h: "Button" if h == 38 else "SysTreeView32",
            "cutscene_filter": lambda *args: None, "post": add,
        }
        args = (10, 9, "Test.SC2Map", "Marine", "", lambda: False)
        with ExitStack() as stack:
            for name, value in mocks.items():
                stack.enter_context(patch.object(ui, name, value))
            with self.assertRaises(ui.ModelBranches) as exc:
                ui.add_catalog_model(*args)
            self.assertEqual(exc.exception.branches, [("Other", "Marine"), ("Terran", "Unit", "Marine")])
            self.assertEqual(nodes[44][0], [])
            self.assertEqual(ui.add_catalog_model(*args, branch=("Terran", "Unit", "Marine")), "Marine ")
            self.assertEqual(selected[25], 3)
            self.assertEqual(nodes[44][0], [6])
            labels[7] = "Marine "
            def add_two(*_):
                nodes[44][0].extend([6, 7])
                return True
            with patch.object(ui, "post", side_effect=add_two) as command:
                with self.assertRaisesRegex(ValueError, "несколько объектов"):
                    ui.add_catalog_model(*args, branch=("Terran", "Unit", "Marine"))
                command.assert_called_once()

    def test_model_only_build_matches_full_model_rows(self):
        from core import build
        with tempfile.TemporaryDirectory(dir=Path(__file__).parent / ".work/temp") as temp:
            top = Path(temp)
            source = top / "Small.SC2Map"
            catalog_dir = source / "Base.SC2Data/GameData"
            catalog_dir.mkdir(parents=True)
            (catalog_dir / "ModelData.xml").write_text('<Catalog><CModel id="A" Model="Assets/A.m3"/></Catalog>')
            (catalog_dir / "UnitData.xml").write_text('<Catalog><CUnit id="B"/></Catalog>')
            (source / "A.m3").write_bytes(b"asset")
            (source / "B.dds").write_bytes(b"texture")
            (source / "DocumentInfo").write_text("<Doc><Dependencies><Value>ModA</Value></Dependencies></Doc>")
            full, key = build(source, "ruRU", top / "cache")
            subset, light_key = build(source, "ruRU", top / "cache", models_only=True)
            self.assertEqual(key, light_key)
            self.assertEqual(subset["rows"], [row for row in full["rows"] if row[0] == "Model"])
            self.assertEqual(subset["assets"], {"a.m3": "A.m3"})
            self.assertEqual(subset["deps"], full["deps"])
            self.assertEqual(build(source, "ruRU", top / "cache")[0], full)

    def test_model_projection_invalidates_for_content_and_reuses_verified_source(self):
        with tempfile.TemporaryDirectory(
            dir=Path(__file__).parent / ".work/temp"
        ) as tmp:
            directory = Path(tmp)
            source = directory / "A.SC2Map"
            source.write_bytes(b"first")
            data = {
                "rows": [],
                "deps": [],
                "labels": {},
                "assets": {"a": "Assets/A.m3"},
            }
            with (
                patch.object(catalog, "CACHE", directory / "cache"),
                patch.object(catalog, "catalog_root", return_value=None),
                patch.object(catalog, "build", return_value=(data, "key")) as build,
            ):
                first = list(catalog.batches(source))
                second = list(catalog.batches(source))
                self.assertEqual(first[0][0][2], second[0][0][2])
                self.assertEqual(build.call_count, 1)
                source.write_bytes(b"other")
                list(catalog.batches(source))
                self.assertEqual(build.call_count, 2)
