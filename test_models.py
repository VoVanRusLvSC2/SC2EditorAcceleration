import json
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

import model_catalog as catalog
from cutscene_layout import CutsceneLayout, TVS_NOHSCROLL
from model_picker import Picker, searchable
from native import SearchIndex


class ModelSearchTests(unittest.TestCase):
    def test_priority_asset_lookup_retains_sources_and_local_availability(self):
        found = {"items": [
            {"local": True, "path": "mods/alpha.sc2mod/base.sc2assets/assets/units/marine.m3"},
            {"local": True, "path": "mods/beta.sc2mod/base.sc2assets/assets/units/marine.m3"},
            {"local": False, "path": "mods/other.sc2mod/base.sc2assets/assets/units/marine.m3"},
            {"local": True, "path": "mods/beta.sc2mod/base.sc2assets/assets/units/marine.m3a"},
        ]}
        from unittest.mock import Mock
        request = Mock(return_value=found)
        rows = catalog.find_asset_files(request, "mods/", "assets/units/marine.m3")
        request.assert_called_once_with("list", "mods/", "assets/units/marine.m3", 0, 100)
        self.assertEqual([r[3] for r in rows], ["mods/alpha.sc2mod", "mods/beta.sc2mod"])
        self.assertEqual(catalog.find_asset_files(request, "mods/", "../test"), [])
        self.assertEqual(request.call_count, 1)

    def test_only_concrete_model_file_is_selectable(self):
        for value, expected in [
            ("Assets/A.m3", r"Assets\A.m3"),
            ("##id##.m3", ""),
            ("Sound.ogg", ""),
        ]:
            model = ET.fromstring(
                f'<CModel id="Test"><Model value="{value}"/></CModel>'
            )
            row = catalog.catalog_model(model, "map")
            self.assertEqual(row[1:4], ("Test", expected, "map"))
        self.assertIsNone(
            catalog.catalog_model(ET.fromstring('<CActor id="Test"/>'), "map")
        )

    def test_parallel_search_preserves_source_and_ids(self):
        rows = [
            ("Model", "Marine", r"Assets\Marine.m3", f"source{i}", "")
            for i in range(1200)
        ]
        index = SearchIndex(list(map(searchable, rows)))
        terms = ["marine", "assets/marine", "source1199"]
        self.assertEqual(index.find(terms, 1), index.find(terms, 16))
        self.assertEqual(sum(index.find(terms)), 1)

    def test_dependency_cycle_and_distinct_sources(self):
        with TemporaryDirectory(dir=Path(__file__).parent / ".work/temp") as tmp:
            root = Path(tmp)
            document = root / "Test.SC2Map"
            document.touch()
            dep = root / "mods/dep.sc2mod"
            dep.parent.mkdir()
            dep.touch()
            data = dict(
                rows=[],
                labels={},
                assets={"x": "Base.SC2Assets/Assets/Imported.m3"},
                deps=["file:mods/dep.sc2mod"],
            )
            with (
                patch.object(catalog, "CACHE", root/"cache"),
                patch.object(catalog, "build", return_value=(data, "key")),
                patch.object(catalog, "catalog_root", return_value=None),
            ):
                rows = [r for batch in catalog.batches(document) for r in batch]
            self.assertEqual([r[2] for r in rows], [r"Assets\Imported.m3"] * 2)
            self.assertEqual(
                {r[3] for r in rows}, {str(document.resolve()), str(dep.resolve())}
            )

    def test_private_copy_must_belong_to_indexed_document(self):
        with TemporaryDirectory(dir=Path(__file__).parent / ".work/temp") as tmp:
            session = Path(tmp)
            picker = Picker.__new__(Picker)
            picker.session = session
            picker.pid = 123
            picker.instance = "test-worker"
            picker.document = session / "source.SC2Map"
            picker.seed = picker.filename = "Seed.SC2Map"
            name = "NativeOpen-123456abcdef.SC2Map"
            (session / "worker.json").write_text(
                json.dumps(
                    {"pid": 123, "instanceId": "test-worker", "currentDocument": name}
                )
            )
            receipt = session / "opens" / "123456abcdef1234" / "open-result.json"
            receipt.parent.mkdir(parents=True)
            data = {
                "sourceUnchanged": True,
                "status": "HIDDEN_NATIVE_DOCUMENT_OPENED",
                "openedCopy": str(receipt.parent / name),
            }
            with patch("model_picker.ui.linked_to", return_value=True):
                for source, expected in [
                    (session / "other.SC2Map", False),
                    (picker.document, True),
                ]:
                    picker.next_state_check = 0
                    receipt.write_text(json.dumps({**data, "source": str(source)}))
                    self.assertEqual(picker.valid_doc(1), expected)

    def test_asset_tree_restores_only_the_temporary_style(self):
        styles = {2: 0x100}

        def set_style(hwnd, index, value):
            old = styles[hwnd]
            styles[hwnd] = value
            return old

        with patch("cutscene_layout.ui") as ui:
            ui.pid_of.return_value = 17
            ui.children.return_value = [2]
            ui.ancestor.return_value = 1
            ui.control_id.return_value = 25
            ui.cls.return_value = "SysTreeView32"
            ui.get_long.side_effect = lambda hwnd, index: styles[hwnd]
            ui.set_long.side_effect = set_style
            layout = CutsceneLayout(17)
            layout.observe([(1, "Cutscenes - [Untitled Scene]")])
            self.assertTrue(styles[2] & TVS_NOHSCROLL)
            styles[2] |= 0x200
            layout.restore()
            self.assertEqual(styles[2], 0x300)
            styles[2] |= TVS_NOHSCROLL
            layout = CutsceneLayout(17)
            layout.observe([(1, "Cutscenes - [Untitled Scene]")])
            layout.restore()
            self.assertTrue(styles[2] & TVS_NOHSCROLL)
