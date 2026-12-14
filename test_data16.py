"""No Editor or desktop interaction. Test the guard and label matching with mock controls."""
from unittest.mock import patch, Mock
import unittest
import data16 as d


class DataCommands(unittest.TestCase):
    def test_select_by_caption_and_current_id(self):
        for label in ("Actors","Акторы"):
            for command in (352,607):
                with patch.multiple(d.g,GetMenu=lambda h:10,GetMenuItemCount=lambda menu:1,
                                    GetSubMenu=lambda menu,i:0,GetMenuItemID=lambda menu,i:command), \
                     patch.multiple(d.m,caption=lambda menu,i:label,flags=lambda *args:0):
                    self.assertEqual(d.find_command(1,"Actors"),command)

    def test_missing_disabled_or_ambiguous(self):
        for size,flags in ((0,0),(1,3),(2,0)):
            with patch.multiple(d.g,GetMenu=lambda h:10,GetMenuItemCount=lambda menu:size,
                                GetSubMenu=lambda menu,i:0,GetMenuItemID=lambda menu,i:i+1), \
                 patch.multiple(d.m,caption=lambda menu,i:"Units",flags=lambda *args:flags):
                with self.assertRaises(RuntimeError):
                    d.find_command(1,"Units")

    def test_no_action_if_editor_changed(self):
        for pid,title,ok in ((15,"Data - Other",True),(16,"Text - Other",True),(16,"Data - Other",False)):
            with patch.multiple(d.ui,pid_of=lambda h:pid,caption=lambda h:title), \
                 patch.object(d.m,"post") as post, patch.object(d.m,"send_timeout") as send:
                with self.assertRaises(ValueError):
                    d.data_actions(1,16,Mock(),lambda h:ok)
                post.assert_not_called()
                send.assert_not_called()

    def test_empty_list_is_not_readiness(self):
        with patch.object(d.ui,"tree_message",return_value=0):
            with self.assertRaises(ValueError):
                d.verify_list(1)

    def test_nonempty_and_order(self):
        with patch.object(d.ui,"tree_message",return_value=6),patch.object(d.ui,"NativeTree") as reader:
            reader.return_value.access.accName={1:"a",4:"b",6:"c"}
            self.assertEqual(d.verify_list(7),[6,d.digest(["a","b","c"])])
            reader.return_value.access.accName[4]=""
            with self.assertRaises(ValueError):
                d.verify_list(7)
