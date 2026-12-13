"""Clock arithmetic and isolation checks. Never starts an ETW session."""

import unittest
from collections import Counter

from bench_v11_slices import HOSTS, descheduled, examine, order, phase
from v11_readiness import InvalidRun


class Slices(unittest.TestCase):
    def test_orders(self):
        for label in HOSTS:
            orders = []
            positions = []
            for group in range(8):
                trials = list(order(group))
                self.assertEqual(len(set(trials)), 8)
                self.assertEqual(len(trials), 8)
                for pos, (arm, observed) in enumerate(trials[::2]):
                    if arm == label:
                        orders.append(observed)
                        positions.append(pos)
            self.assertEqual(Counter(orders), {False: 4, True: 4})
            self.assertEqual(Counter(positions), {k: 2 for k in range(4)})

    def test_intervals(self):
        events = [
            [3, 1, 255, 255, 4],
            [12, 0, 1, 2, 4],
            [18, 1, 255, 255, 4],
            [19, 0, 5, 4, 4],
            [23, 1, 255, 255, 4],
            [31, 0, 5, 0, 4],
        ]
        periods = descheduled(events, 10, 30)
        self.assertEqual(periods, [(12, 18, 1, 2), (19, 23, 5, 4)])
        self.assertEqual(
            phase(periods, 10, 30, 1000),
            dict(
                duration=20, off=10, running=10, maxGap=6, switches=2, ready=6, waiting=4, other=0
            ),
        )
        self.assertEqual(phase(periods, 13, 22, 1000)["off"], 8)
        self.assertEqual(phase(periods, 11, 12, 1000)["running"], 1)

    def test_bad_trace(self):
        for values in ((1,), (0,), (0, 0, 1), (0, 1, 1)):
            with self.assertRaises(InvalidRun):
                descheduled([[x, v, 1, 0, 2] for x, v in enumerate(values, 1)], 0, 20)
        with self.assertRaises(InvalidRun):
            phase([(3, 7, 5, 0), (4, 6, 5, 0)], 3, 7, 1000)

    def test_absence(self):
        r = dict(
            hz=1000,
            cal=[0, 32, 42],
            events=None,
            samples=[
                dict(
                    start=43,
                    before=44,
                    after=45,
                    visible=46,
                    choice=47,
                    end=48,
                    index=0,
                    cpu100ns=0,
                    cycles=100,
                )
            ],
        )
        self.assertEqual(examine(r)["cycles"][0]["total"], dict(duration=5))
        r["events"] = []
        with self.assertRaises(InvalidRun):
            examine(r)
        r["events"] = [[1, 0, 5, 0, 4], [31, 1, 255, 255, 4]]
        self.assertEqual(examine(r)["pause"]["off"], 30)
