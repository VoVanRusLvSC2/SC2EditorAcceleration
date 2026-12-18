"""Check owner turnover, duplicate signals, clock boundaries and timer attribution."""

import unittest

from bench_v11_overlay import ABOVE, BELOW, NORMAL, summarize
from test_v11_overlap import sample
from v11_readiness import InvalidRun


def live():
    basis = sample()
    tick = 10**6
    timeline = dict(start=4, open=5, seen=90, shown=7, stop=96)
    events = [
        ("locate", 5, 6),
        ("bounds", 6, 7),
        ("all", 5, 7),
        ("locate", 80, 81),
        ("bounds", 81, 82),
        ("owner", 82, 83),
        ("geometry", 83, 84),
        ("deiconify", 84, 87),
        ("position", 87, 89),
        ("all", 80, 89),
    ]
    return dict(
        control=basis["control"],
        hz=basis["hz"],
        arm="live",
        start=basis["start"],
        points={k: t * tick for k, t in timeline.items()},
        beats=[m * tick for m in [2, 18, 38, 53, 68, 92]],
        log=[[k, a * tick, b * tick] for k, a, b in events],
        host=basis["costs"]["overlap"]["host"],
        helper=basis["costs"]["overlap"]["helper"],
        priority=[ABOVE, BELOW],
        status=[ABOVE, BELOW],
        restored=True,
        attached=True,
    )


def evaluate(row):
    return summarize(row, "auto", 5000, 10, "boost")


class Overlay(unittest.TestCase):
    def test_owner_change_allowed(self):
        result = evaluate(live())
        self.assertEqual(result["remap"], 1)
        self.assertEqual(result["ownerMax"], 1)
        self.assertEqual(result["worstBeat"], 24)
        self.assertEqual(result["allMax"], 9)
        self.assertEqual(result["allTotal"], 11)
        self.assertEqual(result["command"], 75)
        self.assertEqual(result["lag"], 10)

    def test_existing_without_remap(self):
        row = live()
        row["log"] = row["log"][:3]
        self.assertEqual(evaluate(row)["remap"], 0)
        row["arm"] = "show"
        with self.assertRaises(InvalidRun):
            evaluate(row)

    def test_status(self):
        for key, bad in (
            ("attached", False),
            ("restored", False),
            ("priority", [NORMAL, BELOW]),
            ("status", [NORMAL, BELOW]),
            ("beats", []),
            ("arm", "skip"),
        ):
            row = live()
            row[key] = bad
            with self.subTest(key=key), self.assertRaises(InvalidRun):
                evaluate(row)

    def test_wrong_order(self):
        row = live()
        row["beats"].reverse()
        with self.assertRaises(InvalidRun):
            evaluate(row)
        row = live()
        row["points"]["stop"] = 4
        with self.assertRaises(InvalidRun):
            evaluate(row)

    def test_incomplete_mapping(self):
        row = live()
        del row["log"][5]
        with self.assertRaises(InvalidRun):
            evaluate(row)

    def test_bad_probe(self):
        row = live()
        row["log"].append(["probe", 81_000_000, 87_000_000])
        with self.assertRaises(InvalidRun):
            evaluate(row)


if __name__ == "__main__":
    unittest.main()
