"""The counters refuse unknown writers, damaged records and incomplete final observations."""

import unittest

from v11_profile import CAPACITY, HEADER, HEADER_FIELDS, OFFSET, SAMPLE, TOTAL, Page
from v11_readiness import InvalidRun


class Diagnostics(unittest.TestCase):
    def setUp(self):
        self.p = Page()
        self.addCleanup(self.p.close)
        self.header()
        TOTAL.pack_into(self.p.buffer, HEADER.size, 1, 7, 5, 7, 900, 900, 907, 0)
        self.entry()

    def header(self, *, count=1, calls=1):
        HEADER.pack_into(
            self.p.buffer, 0, *HEADER_FIELDS, 23, 99, count, 0, 10_000_000, 860, calls, 1
        )

    def entry(self, *, tag=b"tree-before", own=5):
        SAMPLE.pack_into(self.p.buffer, OFFSET, 900, 7, own, 0xDEADBEEF, 1, 8, 9265, 18, 1, tag)

    def test_writer(self):
        for pid, tid in [(10, 99), (23, 98), (0, 0)]:
            with self.assertRaises(InvalidRun):
                self.p.snapshot(pid, tid, 0)

    def test_capacity(self):
        self.header(count=CAPACITY + 1)
        with self.assertRaises(InvalidRun):
            self.p.snapshot(23, 99, 0)

    def test_clocks(self):
        s = self.p.snapshot(23, 99, 84000, {0xDEADBEEF: "UI"})
        self.assertEqual(s["events"][0]["at_ns"], 6000)
        self.assertEqual(s["events"][0]["target"], "UI")
        self.assertEqual(s["events"][0]["instance"], 1)
        self.assertNotIn(str(0xDEADBEEF), str(s))
        self.assertEqual(s["buckets"]["other"]["own_ns"], 500)

    def test_partial(self):
        self.header(calls=2)
        with self.assertRaises(InvalidRun):
            self.p.snapshot(23, 99, 0)
        s = self.p.snapshot(23, 99, 0, finished=False)
        self.assertFalse(s["finished"])

    def test_corrupt_rows(self):
        self.entry(tag=b"invalid tag")
        with self.assertRaises(InvalidRun):
            self.p.snapshot(23, 99, 0)
        self.entry(own=10)
        with self.assertRaises(InvalidRun):
            self.p.snapshot(23, 99, 0)


if __name__ == "__main__":
    unittest.main()
