import unittest

from startup_trace018 import ACTIVATE, TID, attribute


class Traces(unittest.TestCase):
    def test_phase_and_self_exclusion(self):
        samples = {(1,TID):1, (2,TID):0x21d5a15, (3,14):2, (4,TID):3, (5,TID):3}
        stack = [ACTIVATE,0x21d5a15,0xbe08e9,0x21d518f]
        stacks = {(2,TID):stack,(4,TID):stack,(3,14):stack}
        bins = attribute(samples,stacks,{"test":{2,3}})
        active = bins["activation"]
        self.assertEqual((active["samples"],active["main"],active["walk"],active["find"]),(3,2,2,1))
        self.assertEqual([bins[k]["test"] for k in ("before","activation","after")],[0,2,1])

    def test_dirty_needs_complete_path(self):
        samples = {(1,TID):3,(2,TID):2,(3,TID):3}
        stacks = {(1,TID):[0x31b0628,0x2e2b325,0x2d642aa],
                  (2,TID):[0x31b0628,0x2e2b325,0x2d642aa,0x2d69e8d], (3,TID):[ACTIVATE]}
        before = attribute(samples,stacks,{})["before"]
        self.assertEqual((before["output"],before["dirty"]),(2,1))
