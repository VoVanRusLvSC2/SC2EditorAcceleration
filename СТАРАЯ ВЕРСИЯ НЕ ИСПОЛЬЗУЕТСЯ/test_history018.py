import unittest

from history018 import SETS, intervals, summarize


class History(unittest.TestCase):
    def test_historical_cutoffs_and_controls(self):
        rows={r["action"]:r for spec in SETS for r in summarize(*spec)}
        self.assertEqual(len(rows),25)
        self.assertEqual([k for k,r in rows.items() if not r["same_control"]],["Terrain"])
        self.assertEqual(rows["Models"]["original_read"],0)
        self.assertEqual(rows["File/Open"]["original_cpu"],8.0937)
        self.assertEqual(rows["Browse"]["pairs"],3)

    def test_reject_invalid_interval(self):
        r=dict(valid_run="True",complete="True",cpu_ok="True",instrumented="False",
               max_background="25",cpu_cumulative_s="1",bytes_read="50",checked_s="15")
        for change in (dict(bytes_read="40"),dict(cpu_cumulative_s="0.5"),dict(instrumented="True"),
                       dict(max_background="26"),dict(complete="False"),dict(checked_s="0")):
            with self.assertRaises(ValueError):
                list(intervals([r,dict(r,**change)]))
