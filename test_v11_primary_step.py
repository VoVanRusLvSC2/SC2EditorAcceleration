"""Rehearse the same step runner on the isolated Win32 fixture only."""

import unittest
from uuid import uuid4

from bench_v11_events import LAB, isolated, launch
from v11_clock import Anchor, legacy
from v11_primary_step import Controls, PrimaryStep, inventory, known_tree
from v11_readiness import Frame, InvalidRun, Route, Window
from v11_watch import Control, EventStream, WindowView


class ControlRules(unittest.TestCase):
    def setUp(self):
        self.f = Frame(Window(1, 2, 3, 4, 5), "UI", "X")
        self.tree = Control(Window(1, 2, 6, 4, 7), "tree", 18, True, True)

    def test_reject_ambiguous(self):
        self.assertIsNone(known_tree(self.f, [self.tree] * 2))
        self.assertEqual(self.tree, known_tree(self.f, [self.tree]))

    def test_inactive_hidden_wrong_owner(self):
        for other in [
            Control(self.tree.key, "tree", 18, False, True),
            Control(self.tree.key, "tree", 18, True, False),
            Control(Window(2, 2, 6, 4, 7), "tree", 18, True, True),
            Control(Window(1, 2, 6, 3, 7), "tree", 18, True, True),
            Control(self.tree.key, "tree", 28, True, True),
            Control(self.tree.key, "list", 18, True, True),
        ]:
            self.assertIsNone(known_tree(self.f, [other]))

    def test_privacy(self):
        rows = inventory([self.tree] * 2)
        self.assertEqual(rows, [dict(kind="tree", number=18, visible=True, enabled=True, count=2)])

    def test_prohibited_count_and_messages(self):
        t = Controls(None, self.f, self.tree)
        for args in [
            (0x1105, 0, 0),
            (0x1004, 0, 0),
            (0x110B, 9, 0),
            (0x110A, 9, 1),
            (0x111, 0, 0),
            (0x10, 0, 0),
        ]:
            with self.assertRaises(InvalidRun):
                t._query(*args)

    def test_time_alignment(self):
        self.assertEqual(Anchor(20, 505, 4).approximate(503), -1999980)
        old = legacy()
        self.assertEqual([old["command_to_label_ms"], old["label_to_reply_ms"]], [512, 4722])

    def test_invalid_module(self):
        with self.assertRaises(InvalidRun):
            PrimaryStep(None, "X", "Terrain", 0, Route.OPEN, None, None, None)


def rehearsal():
    results = []
    with isolated() as (desk, name), launch(name, LAB / uuid4().hex) as app:
        with EventStream(app.pid, app.created, mode="poll") as stream:
            view = WindowView(stream, desk)
            for i, (scenario, n, proof) in enumerate(
                [
                    (0, 50, True),
                    (1, 50, True),
                    (3, 50, False),
                    (4, 50, True),
                    (5, 50, False),
                    (6, 1000, True),
                    (0, 0, False),
                ]
            ):
                samples = []
                origin = app.post("open", scenario, n)
                stage = PrimaryStep(
                    view,
                    "Synthetic.SC2Map",
                    "UI",
                    origin,
                    Route.OPEN,
                    None,
                    lambda snap: app.check(),
                    lambda name, frame: samples.append(name),
                    fixture=proof,
                )
                stage.execute(select=True)
                row = stage.report()
                if not row["confirmed"] or row["verified"] != proof:
                    raise InvalidRun("Incorrect proof classification")
                if bool(row["proof"].get("caret_verified")) != bool(n):
                    raise InvalidRun("Caret check failed")
                if not proof and row["useful_ns"] is not None:
                    raise InvalidRun("False readiness of dependent data")
                if stage.child_key and n:
                    control = known_tree(stage.last_frame, view.children(stage.last_frame))
                    if control is None:
                        raise InvalidRun("Missing control")
                    stream.windows.invalidate(control.key.hwnd)
                    try:
                        Controls(view, stage.last_frame, control).root()
                    except InvalidRun:
                        pass
                    else:
                        raise InvalidRun("Stale control accepted")
                app.post("dismiss")
                app.wait()
                stream.windows.invalidate(stage.last_frame.window.hwnd)
                results.append(
                    dict(scenario=scenario, n=n, fixture_proof=proof, markers=samples, row=row)
                )
    truth = app.markers()
    if any(k == "count-external" for _, k, _, _ in truth):
        raise InvalidRun("External count disturbed the measurement")
    if sum(k == "dependent-ready" for _, k, _, _ in truth) < 6:
        raise InvalidRun("Dependent field missing")
    return results


if __name__ == "__main__":
    import argparse
    import json
    from pathlib import Path

    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--save", type=Path)
    opt = p.parse_args()
    if opt.save:
        results = rehearsal()
        with opt.save.open("x", encoding="utf8", newline="\n") as out:
            json.dump(results, out, indent=2)
            out.write("\n")
        print("Verified", len(results), "private windows without count probes")
    else:
        unittest.main(argv=["step"])
