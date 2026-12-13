"""Independent, deterministic counterexamples for the helper timing report."""

import unittest

from bench_v11_overlap import summarize
from bench_v11_shapes import FIELDS, STAMPS
from v11_readiness import InvalidRun


def sample(arm="full"):
    raw = dict.fromkeys(FIELDS, 0)
    raw.update(
        stride=10,
        depth=2,
        batch=1,
        fast=1,
        startBatch=64,
        setupCycles=700,
        cycles=1000,
        private=70,
        peak=80,
    )
    for i, k in enumerate(STAMPS):
        raw[k] = (1010 + 10 * i) * 1000
    when = dict(
        open=[5],
        seen=[90],
        end=[130],
        work=[6],
        scheduled=[55],
        **{
            "file-read-begin": [7],
            "file-read-end": [10],
            "index-start": [8],
            "index-complete": [119],
            "saved-start": [10],
            "saved-end": [55],
            "poll-start": [12, 105],
            "poll-end": [54, 115],
        },
    )
    windows = {
        k: dict(
            kernel_ns=3_000_000,
            user_ns=5_000_000,
            read_bytes=8000,
            write_bytes=500,
            elapsed_ns=95_000_000,
        )
        for k in ("host", "helper")
    }
    return dict(
        control=raw,
        hz=1000000,
        arm=arm,
        start=1_000_000_000,
        locates=2,
        primed=True,
        times={k: [a * 1_000_000 for a in v] for k, v in when.items()},
        savedRows=13,
        modelRows=9,
        costs=dict(overlap=windows, overall=windows, peak={"host": 80, "helper": 70}),
    )


def summary(s):
    return summarize(s, "auto", 5000, 10)


class TimingTests(unittest.TestCase):
    def test_only_intersection(self):
        actual = summary(sample())
        self.assertEqual(actual["command"], 75)
        self.assertEqual(actual["beginLag"], 5)
        self.assertEqual(actual["observeLag"], 10)
        self.assertEqual(actual["helperCpu"], 8)
        self.assertEqual(actual["modelOverlap"], 72)
        self.assertEqual(actual["pollCost"], 52)
        self.assertEqual(actual["pollOverlap"], 42)
        self.assertEqual(actual["documentOverlap"], 45)
        self.assertEqual(actual["primeOverlap"], 3)
        self.assertEqual(actual["combined"], 130)

    def test_order(self):
        for arm in ("prepared", "rested", "after", "prime", "no_poll", "none", "no_models"):
            with self.subTest(arm=arm), self.assertRaises(InvalidRun):
                summary(sample(arm))

    def test_delayed(self):
        s = sample("after")
        for key, seq in s["times"].items():
            if key not in ("open", "seen"):
                s["times"][key] = [v + 120_000_000 for v in seq]
        actual = summary(s)
        self.assertEqual(actual["modelOverlap"], 0)
        self.assertEqual(actual["combined"], 250)

    def test_prepared(self):
        s = sample("prepared")
        s["times"]["open"] = [205_000_000]
        s["times"]["seen"] = [290_000_000]
        for k in STAMPS:
            s["control"][k] += 200_000
        actual = summary(s)
        self.assertEqual(actual["command"], 75)
        self.assertEqual(actual["modelOverlap"], 0)
        self.assertEqual(actual["modelEnd"], -86)
        self.assertEqual(actual["combined"], 280)

    def test_wrong_owner_shape(self):
        s = sample()
        s["control"]["depth"] = 3
        with self.assertRaises(InvalidRun):
            summary(s)

    def test_missing_and_duplicate(self):
        for key in ("file-read-end", "saved-start", "index-start", "poll-end", "seen", "open"):
            for count in (0, 2):
                s = sample()
                s["times"][key] *= count
                with self.subTest(key=key, count=count), self.assertRaises(InvalidRun):
                    summary(s)

    def test_unobserved(self):
        s = sample()
        s["times"]["seen"] = [62_000_000]
        with self.assertRaises(InvalidRun):
            summary(s)


if __name__ == "__main__":
    unittest.main()
