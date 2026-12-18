from contextlib import redirect_stdout
import io
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from evidence16 import ACTIONS, WINDOWS, compare


class PairedWindows(unittest.TestCase):
    def setUp(self):
        work = TemporaryDirectory()
        self.addCleanup(work.cleanup)
        root = Path(work.name)
        self.output = root / "pairs.csv"
        self.plain, self.fast = (root / label for label in ("plain", "fast"))
        for directory in (self.plain, self.fast):
            directory.mkdir()
            (directory / "sample.SC2Map").write_bytes(b"fixture")
            rows = []
            if directory == self.fast:
                rows.append("dll " + "c"*64)
            for name in WINDOWS:
                rows.append(f"{name} 0.1 0.2 [10, '{'a'*64}'] (1, []) cycles 1000")
            for name in ACTIONS:
                count = 2 if name=="search" else 10
                suffix = ""
                if name in ("fields","Table View"):
                    suffix = " 6 " + "b"*64
                if name == "XML View":
                    suffix = " 2048"
                rows.append(f"{name} 0.2 {count} {'a'*64}{suffix} cycles 200")
            rows.append("closed True")
            (directory/"trace.txt").write_text("\n".join(rows))
        (self.fast/"events.csv").write_text("1,grid16-attached,1025,0\n2,grid16-rect,100,0\n"+"3,command16,71,100\n"*9)
        self.pair=(self.plain,self.fast)

    def test_require_first(self):
        for folder in (self.plain,self.fast):
            trace=folder/"trace.txt"
            line="background ok"+" 20"*14+"\n"
            trace.write_text(line+trace.read_text())
        events=self.fast/"events.csv"
        header=("1,links16-attached,2,0\n2,links16-reads,42,84\n"
                "3,links16-attached,1,0\n4,links16-reads,1,132\n")
        marks=header+"1,grid16-first,100,0\n"+events.read_text().replace("attached,1025,0","attached,1025,1")
        for bad in (marks.replace("links16-reads,1,","links16-reads,0,"),
                    marks.replace("attached,1025,1","attached,1025,0"),
                    marks.replace("grid16-first,100,0","grid16-first,0,0")+"4,grid16-first,44,0\n",
                    marks.replace("links16-attached,1","links16-attached,2")):
            events.write_text(bad)
            with self.assertRaises(ValueError):
                compare([self.pair],self.output,require_first=True)
        events.write_text(marks)
        trace=self.fast/"trace.txt"
        good=trace.read_text()
        for bad in (good.replace("ok","excluded"),good.replace("20 ","26 ",1),
                    good.replace("20 ","nan ",1),good.replace("20 ","",1)):
            trace.write_text(bad)
            with self.assertRaises(ValueError):
                compare([self.pair],self.output,require_first=True)
        trace.write_text(good)
        with redirect_stdout(io.StringIO()):
            compare([self.pair],self.output,require_first=True)
        self.assertTrue(self.output.is_file())

    def test_complete_run(self):
        with redirect_stdout(io.StringIO()):
            compare([self.pair], self.output)
        self.assertEqual(len(self.output.read_text().splitlines()), 13)

    def test_reused_run(self):
        with self.assertRaises(ValueError):
            compare([self.pair, self.pair], self.output)
        self.assertFalse(self.output.exists())

    def test_changed_fixture(self):
        (self.fast/"sample.SC2Map").write_bytes(b"different")
        with self.assertRaises(ValueError):
            compare([self.pair], self.output)

    def test_missing_attachment(self):
        (self.fast/"events.csv").write_text("")
        with self.assertRaises(ValueError):
            compare([self.pair], self.output)

    def test_priority_mismatch_and_restore(self):
        for folder in (self.plain,self.fast):
            path=folder/"trace.txt"
            path.write_text("schedule 16384 32\n"+path.read_text())
            with self.assertRaises(ValueError):
                compare([self.pair],self.output)
            path.write_text(path.read_text().replace("closed True","restored True\nclosed True"))
            if folder == self.plain:
                with self.assertRaises(ValueError):
                    compare([self.pair],self.output)
        with redirect_stdout(io.StringIO()):
            compare([self.pair], self.output)

    def test_require_complete_native_proof(self):
        path = self.fast/"events.csv"
        original=path.read_text()
        for bad in (original.replace("grid16-rect","missing"),original+"4,opening16-attached,1,0\n",
                    original.replace("command16,","ignored,",1),original+"truncated"):
            path.write_text(bad)
            with self.assertRaises(ValueError):
                compare([self.pair], self.output)

    def test_mismatch_and_partial_output(self):
        f = self.fast/"trace.txt"
        original = f.read_text()
        for old, new in (("closed True", "closed False"), ("Table View 0.2 10", "Table View 0.2 7"),
                         ("Actors 0.2 10", "Actors 0.2 99"), (" 2048 cycles", " 3000 cycles"),
                         ("search 0.2 2", "search 0.2 10"), ("cycles 200", "cycles 0")):
            with self.subTest(old=old):
                f.write_text(original.replace(old,new))
                with self.assertRaises(ValueError):
                    compare([self.pair], self.output)
                self.assertFalse(self.output.exists())
