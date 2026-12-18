"""Reproducible CPU-only tests for phase evidence. No editor or real documents."""

import hashlib
import json
import os
import tempfile
import threading
import unittest
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
from pathlib import Path
from unittest.mock import patch

import catalog_launch as launch
import launch_cache as cache
import opening_burst as priority
import v11_timeline as timeline
from v11_readiness import InvalidRun


class Markers(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.temp = Path(temp.name)
        self.log = self.temp / "phases.jsonl"
        env = patch.dict(
            os.environ,
            SC2_ACCEL_LAUNCH_LOG=str(self.log),
            SC2_ACCEL_CATALOG="1",
            SC2_ACCEL_PREFETCH="1",
            SC2_ACCEL_SHARE_ARCHIVES="1",
            SC2_ACCEL_INDEX="auto",
        )
        env.start()
        self.addCleanup(env.stop)

    def read(self):
        return [json.loads(line) for line in self.log.read_text("utf8").splitlines()]

    def test_hash_order(self):
        ref = Path(__file__)
        with (
            patch.object(launch, "LIBRARY", ref),
            patch.object(Path, "samefile", return_value=True),
        ):
            self.assertEqual(launch.compatibility(ref), "unsupported-version")
        log = self.read()
        self.assertEqual([x["event"] for x in log], ["hash-begin", "hash-end", "editor-identity"])
        self.assertEqual(log[-1]["sha256"], hashlib.sha256(ref.read_bytes()).hexdigest())
        self.assertTrue(log[0]["qpc"] <= log[1]["qpc"] <= log[2]["qpc"])

    def test_prime(self):
        data = self.temp / "Пример.SC2Map"
        data.write_bytes(b"synthetic " * 250)
        complete = threading.Event()

        def record(event, **fields):
            launch.record(event, **fields)
            if event == "archive-primed":
                complete.set()

        with patch.object(cache, "_warm", None):
            future = cache.prime(data, log=record)
            self.assertIsNotNone(future.result(timeout=5)[1])
            self.assertTrue(complete.wait(2))
        log = self.read()
        self.assertEqual(
            [v["event"] for v in log], ["file-read-begin", "file-read-end", "archive-primed"]
        )
        self.assertEqual([v["bytes"] for v in log], [2500] * 3)
        self.assertNotIn(str(data), str(log))

    def test_parallel_lines(self):
        with ThreadPoolExecutor(max_workers=4) as pool:
            list(pool.map(lambda i: launch.record("index-start", code=i), range(100)))
        self.assertEqual(sorted(r["code"] for r in self.read()), list(range(100)))

    def test_default_no_log(self):
        with patch.dict(os.environ, SC2_ACCEL_LAUNCH_LOG=""):
            launch.record("index-start")
        self.assertFalse(self.log.exists())

    def test_priority_disabled(self):
        with (
            patch.dict(os.environ, SC2_V11_PRIORITY="0"),
            patch.object(priority, "snapshot") as probe,
            priority.temporary_priority(123, "UI") as token,
        ):
            self.assertIsNone(token)
            probe.assert_not_called()

    def test_records_only_true_restore(self):
        entered = threading.Event()

        @contextmanager
        def fake(pid, created, boost, schedule):
            schedule.update(original=32, during=32768)
            entered.set()
            try:
                yield
            finally:
                schedule["after"] = 32768

        with patch.object(priority, "opening_cpu", fake):
            task = priority.FirstOpen(44, 55, timeout=2)
            try:
                task.begin("UI")
                self.assertTrue(entered.wait(2))
                task.end("UI")
            finally:
                task.close()
        events = [r["event"] for r in self.read()]
        self.assertIn("priority-request", events)
        self.assertIn("priority-end", events)
        self.assertNotIn("priority-restored", events)

    def test_qpc_or_approx_never_both(self):
        sample = dict(
            index=3,
            variant="V11",
            clean=True,
            excluded=False,
            anchor=dict(relative_ns=110, tick_ms=1, bracket_ns=100),
            catalog_time=[dict(tick_ms=3, id=18, event="label-start", n=1)],
            steps=[],
            counters={"samples": []},
        )
        old = timeline.combine(sample)
        self.assertEqual(old[-1]["relative_ns"], 2000110)
        self.assertEqual(old[-1]["clock"], "approx-tick")
        sample.update(
            profile=dict(
                events=[dict(at_ns=3670000, tag="label-start", control_id=18, count=1)], records=1
            )
        )
        new = timeline.combine(sample)
        self.assertEqual(len(new), 2)
        self.assertEqual(new[-1]["relative_ns"], 3670000)
        self.assertEqual(new[-1]["clock"], "QPC")
        sample["profile"]["records"] = 2
        with self.assertRaises(InvalidRun):
            timeline.combine(sample)

    def test_partial_and_secrets(self):
        sample = dict(
            index=1, variant="stock", clean=False, excluded=True, steps=[], counters={"samples": []}
        )
        self.assertTrue(timeline.combine(sample)[0]["excluded"])
        for key in ["pid", "filename", "caption_text"]:
            with self.assertRaises(InvalidRun):
                timeline.combine({**sample, key: "not recorded"})
