"""Regression checks for the catalog extension's launch and benchmark rules."""
import os
from pathlib import Path
import unittest
from unittest.mock import patch

from bench_paired_open import metrics
import catalog_launch


class CatalogTests(unittest.TestCase):
    def test_opt_out_does_not_read_executable(self):
        with patch.dict(os.environ, SC2_ACCEL_CATALOG="0"), patch.object(Path, "samefile") as same:
            self.assertFalse(catalog_launch.compatible(Path("editor.exe")))
            same.assert_not_called()

    def test_other_executable_not_eligible(self):
        self.assertFalse(catalog_launch.compatible(Path(__file__)))

    def test_hash_mismatch(self):
        with patch.dict(os.environ, SC2_ACCEL_CATALOG="1"), patch.object(
            catalog_launch, "LIBRARY", Path(__file__)
        ), patch.object(Path, "samefile", return_value=True):
            self.assertFalse(catalog_launch.compatible(Path(__file__)))

    def test_frame_pairs_exclude_missing_or_failed_capture(self):
        good = {"marks": {"responsive": 4}, "verifiedPngBytes": 500}
        faster = {"marks": {"responsive": 3}, "verifiedPngBytes": 500}
        pairs = [
            {"standardLayout": good, "acceleratedLayout": sample}
            for sample in [faster, {**faster, "error": "failed"}, {"marks": {"responsive": 1}}]
        ]
        comparison = metrics(pairs, "Terrain")
        self.assertEqual(comparison["completeFramePairs"], 1)
        self.assertAlmostEqual(comparison["responsive"]["reductionPercent"], 25)
        self.assertEqual(metrics(pairs)["completeActionPairs"], 0)
