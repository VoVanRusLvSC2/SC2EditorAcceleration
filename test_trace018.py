import unittest

import trace018 as traces


class Attribution(unittest.TestCase):
    action = dict(tid=11, qpc_start=100, qpc_end=110)
    markers = (1, 2, 3, 4, 5)

    def test_equal_qpc_separate_threads_and_partial_stack(self):
        counts = traces.count([
            "11,99,1f39ee1,1",
            "11,100,1f39ee0,2deaeb,2df575,6a23c7,6a23c7",
            "12,100,0,1",
            "13,100,0",
            "11,106,1f39ef6,2,3,4",
            "11,108,0,5,4,3,2",
            "11,110,0",
            "11,111,0,1",
        ], self.action, self.markers)
        self.assertEqual((counts["ui"],counts["ui_image"],counts["other_image"]),(4,3,1))
        self.assertEqual((counts["index"],counts["dirty"],counts["worker"]),(2,1,1))
        for key in ("data_advance", "advance_open", "slot_scan_ip"):
            self.assertEqual(counts[key],1)

    def test_no_inference_from_unrelated_stacks(self):
        counts = traces.count(["11,102,0,2deaeb", "11,103,0,6a23c7,2df575",
                               "90,104,0,2deaeb,2df575,6a23c7"], self.action,self.markers)
        self.assertEqual(counts["advance_open"],0)
        with self.assertRaises(ValueError):
            traces.count(["11,100,0", "12,100,0,6a23c7"],self.action,self.markers)
