from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from evidence_jump16 import validate, digest


class JumpTrials(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.dll = root/"test.dll"
        self.dll.write_bytes(b"preview")
        self.runs = []
        for i in range(4):
            path = root/str(i)
            path.mkdir()
            self.runs.append(path)
            (path/"copy.SC2Map").write_bytes(b"fixture")
            lines=["Text 11 12", "schedule 16384 32","Data 2 3 [1097, 'sample']"]
            if i in (1,2):
                lines+=["dll "+digest(self.dll),"jump 0.1 0.2 1"]
                (path/"events.csv").write_text("1,jump16-snapshot,1097,0\n2,jump16-close,1,0\n")
            else:
                lines+=["filter 0 0.7 2"]
            lines[-1]+=" 6 "+"a"*64+" 199 "+"b"*64
            lines+=["verified True","restored True","closed True"]
            (path/"trace.txt").write_text("\n".join(lines))

    def test_paired(self):
        self.assertEqual([r[2] for r in validate(self.runs,self.dll)],["filter","jump","jump","filter"])
        with self.assertRaises(ValueError):
            validate(self.runs[:3]+[self.runs[0]],self.dll)

    def test_different_selection(self):
        trace = self.runs[1]/"trace.txt"
        trace.write_text(trace.read_text().replace("a"*64,"c"*64))
        with self.assertRaises(ValueError):
            validate(self.runs,self.dll)

    def test_changed_binary(self):
        self.dll.write_bytes(b"changed")
        with self.assertRaises(ValueError):
            validate(self.runs,self.dll)

    def test_cancelled(self):
        (self.runs[1]/"events.csv").write_text("1,jump16-snapshot,1097,0\n2,jump16-close,0,0\n")
        with self.assertRaises(ValueError):
            validate(self.runs,self.dll)

    def test_copy_changed(self):
        (self.runs[2]/"copy.SC2Map").write_bytes(b"changed")
        with self.assertRaises(ValueError):
            validate(self.runs,self.dll)
