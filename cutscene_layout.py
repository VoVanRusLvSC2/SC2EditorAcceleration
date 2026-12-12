"""Temporarily suspend horizontal scrolling in the Cutscenes asset tree during construction."""

import time

import picker_windows as ui

GWL_STYLE = -16
TVS_NOHSCROLL = 0x8000
SWP_REFRESH_FRAME = 0x37


class CutsceneLayout:
    def __init__(self, pid):
        self.pid = pid
        self.tree = self.frame = None
        self.completed = None
        self.started = None

    def observe(self, windows):
        if self.tree:
            return
        scenes = [h for h, title in windows if title.startswith("Cutscenes - [")]
        if not scenes:
            if self.completed and ui.pid_of(self.completed[1]) != self.pid:
                self.completed = None
            return
        if len(scenes) != 1 or ui.pid_of(scenes[0]) != self.pid:
            return
        frame = scenes[0]
        trees = [
            h
            for h in ui.children(frame)
            if ui.control_id(h) == 25 and ui.cls(h) == "SysTreeView32"
        ]
        if len(trees) != 1 or ui.pid_of(trees[0]) != self.pid:
            return
        tree = trees[0]
        if self.completed == (frame,tree):
            return
        style = ui.get_long(tree, GWL_STYLE)
        if style & TVS_NOHSCROLL:
            self.completed = (frame,tree)
            return
        if style and ui.set_long(tree, GWL_STYLE, style | TVS_NOHSCROLL):
            self.tree, self.frame = tree, frame
            self.started = time.monotonic()

    def restore(self):
        tree = self.tree
        if (
            tree
            and ui.pid_of(tree) == self.pid
            and ui.ancestor(tree, 2) == self.frame
            and ui.control_id(tree) == 25
            and ui.cls(tree) == "SysTreeView32"
        ):
            style = ui.get_long(tree, GWL_STYLE)
            if style & TVS_NOHSCROLL:
                ui.set_long(tree, GWL_STYLE, style & ~TVS_NOHSCROLL)
                ui.position(tree, 0, 0, 0, 0, 0, SWP_REFRESH_FRAME)
        if tree:
            self.completed = (self.frame,tree)
        self.tree = self.frame = None
