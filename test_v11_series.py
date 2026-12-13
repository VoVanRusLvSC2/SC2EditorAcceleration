"""Run safety tests without accessing a real test directory or starting applications."""

import hashlib
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from v11_readiness import InvalidRun
from v11_series import COOL_S, ROUTE, Series, read, stamp, update


class SeriesRules(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.s = Series(self.root / "isolated")
        self.s.initialize(session_utc=stamp(), stable=True)
        self.build = dict(
            fixture="fixture",
            mapSHA="map",
            editorSHA="editor",
            protocolSHA="protocol",
            originMode="direct",
            launcherSHA="launcher",
            catalogSHA="catalog",
            helperSHA="helper",
            sourcesSHA="sources",
        )

    def complete(self, name="stock", **changes):
        path, r = self.s.reserve(name, self.build)
        r.update(
            clean=True,
            normalExit=True,
            sourceOK=True,
            copyOK=True,
            pidVerified=True,
            defaultDesktop=True,
            librariesVerified=True,
            driverOK=True,
            duration=34,
            concurrent=[],
            closedUnix=1,
            closedClock=1,
            steps=[dict(module=m, confirmed=True) for m in ROUTE],
        )
        r.update(changes)
        update(path / "result.json", r)

    def test_requires_confirmation(self):
        with self.assertRaises(InvalidRun):
            Series(self.root / "unconfirmed").initialize(session_utc=stamp(), stable=False)
        self.assertFalse((self.root / "unconfirmed").exists())

    def test_changed_protocol(self):
        h = read(self.s.header)
        h.update(route=["Terrain"])
        update(self.s.header, h)
        with self.assertRaises(InvalidRun):
            self.s.prior()

    def test_stock_first(self):
        with self.assertRaises(InvalidRun):
            self.s.reserve("V10", self.build)
        self.assertEqual(self.s.next("stock", self.build), 1)

    def test_incomplete_run(self):
        self.s.reserve("stock", self.build)
        for variant in ["stock", "V10", "V11"]:
            with self.assertRaises(InvalidRun):
                self.s.reserve(variant, self.build)

    def test_pending_reservation(self):
        (self.s.base / "1").mkdir()
        with self.assertRaises(InvalidRun):
            self.s.prior()

    def test_no_gaps(self):
        (self.s.base / "2").mkdir()
        with self.assertRaises(InvalidRun):
            self.s.prior()

    def test_cooldown_checks_both_clocks(self):
        self.complete()
        for wall, mono in [(0, 900), (900, 0), (600.99, 3000), (5000, 600.99)]:
            with self.assertRaises(InvalidRun):
                self.s.next("V10", self.build, now=wall, clock=mono)
        self.assertEqual(self.s.next("V10", self.build, now=COOL_S + 1, clock=COOL_S + 1), 2)

    def test_stop_permanent(self):
        self.s.stop("driver")
        self.s.stop("secondary")
        self.assertEqual(read(self.s.stop_file)["reason"], "driver")
        with self.assertRaises(InvalidRun):
            self.s.next("stock", self.build)

    def reviewed(self):
        self.complete(
            clean=False,
            normalExit=False,
            inputsOK=True,
            error="Confirmation timeout",
            busy=[],
            steps=[
                dict(module="Text", confirmed=True),
                dict(
                    module="UI",
                    probes=1,
                    blocked=1,
                    proof={"reply_failures": 0},
                    offset_ns={"reply": 1},
                    confirmed=False,
                    read_only=True,
                ),
            ],
        )
        self.s.stop("Interrupted supervised measurement")
        with self.assertRaises(InvalidRun):
            self.s.prior()
        review = dict(
            markerSHA=hashlib.sha256(self.s.stop_file.read_bytes()).hexdigest(),
            attemptSHA=hashlib.sha256((self.s.base / "1/result.json").read_bytes()).hexdigest(),
            stable=True,
            displayChecked=True,
            applicationChecked=True,
            observerStoppedJob=True,
            dialogRegressionPassed=True,
            excludedFromComparison=True,
            plannedRestart=True,
            reviewClock=17,
            reviewUnix=800,
            revisedProtocolSHA=self.build["protocolSHA"],
        )
        update(self.s.review_file, review)

    def test_review_retains_first_slot_and_requires_new_cooldown(self):
        self.reviewed()
        self.assertFalse(self.s.prior()[0]["clean"])
        for utc, mono in [(1400, 616), (1399, 617), (9999, 1)]:
            with self.assertRaises(InvalidRun):
                self.s.next("V10", self.build, now=utc, clock=mono)
        self.assertEqual(self.s.next("V10", self.build, now=1400, clock=617), 2)
        with self.assertRaises(InvalidRun):
            self.s.next("V10", {**self.build, "protocolSHA": "invalid"}, now=1400, clock=617)
        self.s.stop("driver")
        with self.assertRaises(InvalidRun):
            self.s.prior()

    def test_review_rejects_modified_first_attempt(self):
        self.reviewed()
        f = self.s.base / "1/result.json"
        r = read(f)
        r["error"] = "Other"
        update(f, r)
        with self.assertRaises(InvalidRun):
            self.s.prior()

    def test_review_rejects_fatal_conditions(self):
        self.reviewed()
        f = self.s.base / "1/result.json"
        initial = read(f)
        for k, bad in (
            ("driverOK", False),
            ("copyOK", False),
            ("sourceOK", False),
            ("busy", [dict(at=0, cleared=6)]),
            ("concurrent", ["game"]),
        ):
            update(f, {**initial, k: bad})
            review = read(self.s.review_file)
            review["attemptSHA"] = hashlib.sha256(f.read_bytes()).hexdigest()
            update(self.s.review_file, review)
            with self.assertRaises(InvalidRun):
                self.s.prior()

    def test_quarantine_any_bad_record(self):
        self.complete()
        base = self.s.base / "1" / "result.json"
        r = read(base)
        for field in (
            "clean",
            "normalExit",
            "sourceOK",
            "copyOK",
            "pidVerified",
            "defaultDesktop",
            "librariesVerified",
            "driverOK",
            "duration",
            "steps",
        ):
            with self.subTest(field=field), self.assertRaises(InvalidRun):
                update(base, {**r, field: False})
                self.s.prior()
        for extra in [
            dict(duration=180),
            dict(concurrent=["game"]),
            dict(error="interrupt"),
            dict(steps=r["steps"][::-1]),
            dict(steps=[dict(module=m, confirmed=False) for m in ROUTE]),
        ]:
            with self.subTest(extra=extra), self.assertRaises(InvalidRun):
                update(base, {**r, **extra})
                self.s.prior()

    def test_reject_changed_inputs(self):
        self.complete()
        for field in ("fixture", "mapSHA", "editorSHA", "protocolSHA", "originMode"):
            with self.subTest(field=field), self.assertRaises(InvalidRun):
                self.s.next("V10", {**self.build, field: "different"})

    @patch("v11_series.time.monotonic", return_value=809)
    def test_fixed_four_slots(self, _clock):
        self.complete()
        self.complete("V10")
        self.complete("V11")
        for field in ("launcherSHA", "catalogSHA", "helperSHA", "sourcesSHA"):
            with self.subTest(field=field), self.assertRaises(InvalidRun):
                self.s.next("V11-control", {**self.build, field: "different"})
        self.complete("V11-control")
        self.assertEqual(len(self.s.prior()), 4)
        with self.assertRaises(InvalidRun):
            self.s.next("stock", self.build)


if __name__ == "__main__":
    unittest.main()
